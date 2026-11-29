#include "ttf_font.h"

#include <luxel/ttf/font.h>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <vector>

// ----------------------------------------------------------------------------
// Del FontAtlas (luxel_ttf) a una BitmapFont por glifo (escrito por el usuario en T5c).
//
//   1. Píxeles: un byte de cobertura -> RGBA8 (blanco, alfa = cobertura), escrito
//      byte a byte para no depender del orden de bytes de la máquina (un uint32_t
//      0xFFFFFF00 | c en little-endian deja la cobertura en R y el alfa a 255:
//      cajas blancas).
//   2. Letras: una BitmapFontGlyph por AtlasGlyph (left/top pasan de int a float).
//   3. Medidas: ascent y line_height.
//
// Los span del descriptor apuntan a vectores locales: vale porque el constructor de
// BitmapFont copia los glifos y sube los píxeles antes de volver.
// ----------------------------------------------------------------------------

std::unique_ptr<luxel::BitmapFont> make_ttf_bitmap_font(luxel::Device& device, const luxel::ttf::FontAtlas& atlas)
{
	std::vector<luxel::BitmapFontGlyph> bitmap_glyphs;
	bitmap_glyphs.reserve(atlas.glyphs.size());
	for (const auto& glyph : atlas.glyphs)
	{
		luxel::BitmapFontGlyph bitmap_glyph{
			.codepoint = glyph.codepoint,
			.x         = glyph.x,
			.y         = glyph.y,
			.width     = glyph.width,
			.height    = glyph.height,
			.left      = static_cast<float>(glyph.left),
			.top       = static_cast<float>(glyph.top),
			.advance   = glyph.advance
		};
		bitmap_glyphs.push_back(bitmap_glyph);
	}

	std::vector<std::byte> pixels;
	pixels.reserve(atlas.coverage.size() * 4); // R, G, B, A
	for (const auto& coverage : atlas.coverage)
	{
		pixels.push_back(std::byte{ 0xFF });
		pixels.push_back(std::byte{ 0xFF });
		pixels.push_back(std::byte{ 0xFF });
		pixels.push_back(static_cast<std::byte>(coverage));
	}

	luxel::BitmapFontPackedDescriptor bitmap_font_desc{
		.atlas_width  = atlas.width,
		.atlas_height = atlas.height,
		.atlas_pixels = pixels,
		.glyphs       = bitmap_glyphs,
		.ascent       = atlas.ascent,
		.line_height  = atlas.line_height
	};

	// Lo creamos localmente para que los glifos se copien en el constructor de BitmapFont y la textura se cree con los pixels
	auto bitmap_font = std::make_unique<luxel::BitmapFont>(device, bitmap_font_desc);
	// Una vez creado todo, los recursos se pueden destruir al salir del ámbito pues bitmap_font ya ha construido lo que necesita con ellos
	// El compilador moverá el unique_ptr al ser una variable local
	return bitmap_font;
}

std::unique_ptr<luxel::BitmapFont> load_ttf_font(luxel::Device& device, const std::filesystem::path& path,
                                                 float pixels_per_em)
{
	// La aplicación lee el fichero; luxel_ttf solo ve bytes.
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		return nullptr;
	}
	const std::vector<char> raw{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
	const luxel::ttf::Font font(std::as_bytes(std::span(raw)));

	// Latin-1 imprimible, lo mismo que pide el atlas de GDI.
	std::vector<char32_t> codepoints(255 - 32 + 1);
	std::iota(codepoints.begin(), codepoints.end(), U' ');

	const luxel::ttf::FontAtlas atlas = luxel::ttf::build_atlas(font, {
		.pixels_per_em = pixels_per_em,
		.codepoints    = codepoints
	});
	return make_ttf_bitmap_font(device, atlas);
}
