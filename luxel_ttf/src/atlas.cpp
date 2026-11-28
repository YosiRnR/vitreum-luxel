#include <luxel/ttf/atlas.h>
#include <luxel/ttf/raster.h>
#include "shelf_pack.h"
#include <algorithm>
#include <stdexcept>

namespace luxel::ttf
{
	const AtlasGlyph* FontAtlas::find(char32_t codepoint) const
	{
		const auto it = std::lower_bound(glyphs.begin(), glyphs.end(), codepoint,
			[](const AtlasGlyph& g, char32_t cp) { return g.codepoint < cp; });
		return it != glyphs.end() && it->codepoint == codepoint ? &*it : nullptr;
	}

	FontAtlas build_atlas(const Font& font, const AtlasDescriptor& desc)
	{
		if (!(desc.pixels_per_em > 0.0f) || desc.width == 0) {
			throw std::invalid_argument("build_atlas: pixels_per_em y width deben ser > 0");
		}

		// Los caracteres pedidos, ordenados y sin repetir; fuera los que no tiene.
		std::vector<char32_t> wanted(desc.codepoints.begin(), desc.codepoints.end());
		std::sort(wanted.begin(), wanted.end());
		wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());

		FontAtlas atlas;
		const float scale = desc.pixels_per_em / static_cast<float>(font.units_per_em());
		std::vector<GlyphBitmap> bitmaps;
		std::vector<detail::PackSize> sizes;
		for (const char32_t cp : wanted) {
			const uint16_t glyph = font.glyph_index(cp);
			if (glyph == 0) {
				continue;
			}
			GlyphBitmap bitmap = rasterize(font.outline(glyph, desc.pixels_per_em));
			atlas.glyphs.push_back({
				.codepoint = cp,
				.glyph     = glyph,
				.width     = bitmap.empty() ? 0 : bitmap.width,
				.height    = bitmap.empty() ? 0 : bitmap.height,
				.left      = bitmap.left,
				.top       = bitmap.top,
				.advance   = static_cast<float>(font.metrics(glyph).advance) * scale,
			});
			sizes.push_back({ atlas.glyphs.back().width, atlas.glyphs.back().height });
			bitmaps.push_back(std::move(bitmap));
		}

		const detail::PackResult packed = detail::pack_shelves(sizes, desc.width, desc.padding);
		atlas.width = desc.width;
		atlas.height = std::max<uint32_t>(packed.height, 1);   // una textura de alto 0 no existe
		atlas.coverage.assign(static_cast<std::size_t>(atlas.width) * atlas.height, 0);

		// Copiar cada letra a su sitio, fila a fila.
		for (std::size_t i = 0; i < atlas.glyphs.size(); ++i) {
			AtlasGlyph& g = atlas.glyphs[i];
			g.x = packed.positions[i].x;
			g.y = packed.positions[i].y;
			// Barato y evita escribir fuera de la imagen si el empaquetado se equivoca.
			if (static_cast<uint64_t>(g.x) + g.width > atlas.width || static_cast<uint64_t>(g.y) + g.height > atlas.height) {
				throw std::logic_error("build_atlas: pack_shelves colocó una letra fuera del atlas");
			}
			for (uint32_t row = 0; row < g.height; ++row) {
				const uint8_t* from = bitmaps[i].coverage.data() + static_cast<std::size_t>(row) * g.width;
				uint8_t* to = atlas.coverage.data() + static_cast<std::size_t>(g.y + row) * atlas.width + g.x;
				std::copy(from, from + g.width, to);
			}
		}

		atlas.ascent = static_cast<float>(font.ascent()) * scale;
		atlas.descent = static_cast<float>(font.descent()) * scale;
		atlas.line_gap = static_cast<float>(font.line_gap()) * scale;
		atlas.line_height = atlas.ascent - atlas.descent + atlas.line_gap;
		return atlas;
	}

} // namespace luxel::ttf
