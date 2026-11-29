#include <luxel/bitmap_font.h>
#include "utf8.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace luxel
{
	namespace
	{
		void check_atlas(uint32_t width, uint32_t height, std::span<const std::byte> pixels)
		{
			if (width == 0 || height == 0) {
				throw std::invalid_argument("BitmapFont: atlas de tamaño 0");
			}
			if (pixels.size() != static_cast<size_t>(width) * height * 4) {
				throw std::invalid_argument("BitmapFont: atlas_pixels no mide ancho * alto * 4 (RGBA8)");
			}
		}

		void check_line_height(float line_height)
		{
			// !(x > 0) también rechaza NaN.
			if (!(line_height > 0.0f) || !std::isfinite(line_height)) {
				throw std::invalid_argument("BitmapFont: line_height debe ser > 0");
			}
		}
	}

	// --- Forma 1: rejilla ---
	BitmapFont::BitmapFont(Device& device, const BitmapFontDescriptor& desc)
		: m_line_height(desc.line_height)
		, m_baseline(0.0f)   // sin línea de base: el lápiz va arriba (ver bitmap_font.h)
	{
		// --- Validación: mejor un error claro aquí que letras raras en pantalla ---
		check_atlas(desc.atlas_width, desc.atlas_height, desc.atlas_pixels);
		if (desc.cell_width == 0 || desc.cell_height == 0 || desc.columns == 0) {
			throw std::invalid_argument("BitmapFont: tamaños de celda a 0");
		}
		if (static_cast<uint64_t>(desc.columns) * desc.cell_width > desc.atlas_width) {
			throw std::invalid_argument("BitmapFont: las columnas no caben en el ancho del atlas");
		}
		const auto glyph_count = static_cast<uint32_t>(desc.advances.size());
		const uint32_t rows = (glyph_count + desc.columns - 1) / desc.columns;
		if (glyph_count == 0 || static_cast<uint64_t>(rows) * desc.cell_height > desc.atlas_height) {
			throw std::invalid_argument("BitmapFont: hay más avances que celdas en el atlas (o ninguno)");
		}
		check_line_height(desc.line_height);

		create_texture(device, desc.atlas_width, desc.atlas_height, desc.atlas_pixels);

		// --- Tabla de glifos: la UV de cada celda, calculada una sola vez ---
		const float atlas_w = static_cast<float>(desc.atlas_width);
		const float atlas_h = static_cast<float>(desc.atlas_height);
		const float cell_w = static_cast<float>(desc.cell_width);
		const float cell_h = static_cast<float>(desc.cell_height);
		const float pad = static_cast<float>(desc.padding);
		m_codepoints.resize(glyph_count);
		m_glyphs.resize(glyph_count);
		for (uint32_t g = 0; g < glyph_count; ++g)
		{
			const char32_t cp = desc.first_codepoint + g;
			const float x = static_cast<float>((g % desc.columns) * desc.cell_width);
			const float y = static_cast<float>((g / desc.columns) * desc.cell_height);
			m_codepoints[g] = cp;
			m_glyphs[g] = Glyph{
				.uv_min  = { x / atlas_w, y / atlas_h },
				.uv_max  = { (x + cell_w) / atlas_w, (y + cell_h) / atlas_h },
				.bearing = { -pad, -pad },
				// El espacio sería una celda transparente: mejor no dibujarlo.
				.size    = cp == U' ' ? math::Vector2f{ 0.0f, 0.0f } : math::Vector2f{ cell_w, cell_h },
				.advance = desc.advances[g]
			};
		}
		set_fallback(desc.fallback);
	}

	// --- Forma 2: por glifo ---
	BitmapFont::BitmapFont(Device& device, const BitmapFontPackedDescriptor& desc)
		: m_line_height(desc.line_height)
		, m_baseline(desc.ascent)
	{
		check_atlas(desc.atlas_width, desc.atlas_height, desc.atlas_pixels);
		check_line_height(desc.line_height);
		if (!std::isfinite(desc.ascent)) {
			throw std::invalid_argument("BitmapFont: ascent no es un número");
		}
		if (desc.glyphs.empty()) {
			throw std::invalid_argument("BitmapFont: ningún glifo");
		}

		const float atlas_w = static_cast<float>(desc.atlas_width);
		const float atlas_h = static_cast<float>(desc.atlas_height);
		m_codepoints.reserve(desc.glyphs.size());
		m_glyphs.reserve(desc.glyphs.size());
		for (const BitmapFontGlyph& g : desc.glyphs)
		{
			// Ordenados y sin repetir: así find() puede buscar con lower_bound.
			if (!m_codepoints.empty() && g.codepoint <= m_codepoints.back()) {
				throw std::invalid_argument("BitmapFont: glifos desordenados o repetidos");
			}
			if (static_cast<uint64_t>(g.x) + g.width > desc.atlas_width ||
			    static_cast<uint64_t>(g.y) + g.height > desc.atlas_height) {
				throw std::invalid_argument("BitmapFont: un glifo se sale del atlas");
			}
			const bool drawn = g.width > 0 && g.height > 0;
			const float x = static_cast<float>(g.x);
			const float y = static_cast<float>(g.y);
			const float w = drawn ? static_cast<float>(g.width) : 0.0f;
			const float h = drawn ? static_cast<float>(g.height) : 0.0f;
			m_codepoints.push_back(g.codepoint);
			m_glyphs.push_back(Glyph{
				.uv_min  = { x / atlas_w, y / atlas_h },
				.uv_max  = { (x + w) / atlas_w, (y + h) / atlas_h },
				.bearing = { g.left, g.top },
				.size    = { w, h },
				.advance = g.advance
			});
		}
		set_fallback(desc.fallback);   // antes de crear la textura: si lanza, no se sube nada

		create_texture(device, desc.atlas_width, desc.atlas_height, desc.atlas_pixels);
	}

	void BitmapFont::create_texture(Device& device, uint32_t width, uint32_t height,
	                                std::span<const std::byte> pixels)
	{
		// UNorm y no SRGB: RGB es blanco (igual en las dos) y el alfa (la
		// cobertura) siempre es lineal.
		m_texture = device.create_texture({
			.width        = width,
			.height       = height,
			.format       = Format::R8G8B8A8_UNorm,
			.usage        = TextureUsage::Sampled,
			.mip_levels   = 1,
			.initial_data = pixels
		});
	}

	void BitmapFont::set_fallback(char32_t fallback)
	{
		const Glyph* g = find(fallback);
		if (g == nullptr) {
			throw std::invalid_argument("BitmapFont: el carácter de fallback no está en la fuente");
		}
		m_fallback_index = static_cast<uint32_t>(g - m_glyphs.data());
	}

	const BitmapFont::Glyph* BitmapFont::find(char32_t codepoint) const
	{
		const auto it = std::lower_bound(m_codepoints.begin(), m_codepoints.end(), codepoint);
		if (it == m_codepoints.end() || *it != codepoint) {
			return nullptr;
		}
		return &m_glyphs[static_cast<size_t>(it - m_codepoints.begin())];
	}

	bool BitmapFont::has_glyph(char32_t codepoint) const
	{
		return find(codepoint) != nullptr;
	}

	const BitmapFont::Glyph& BitmapFont::glyph(char32_t codepoint) const
	{
		const Glyph* g = find(codepoint);
		return g != nullptr ? *g : m_glyphs[m_fallback_index];
	}

	float BitmapFont::measure(std::u8string_view text) const
	{
		float widest = 0.0f;
		float line = 0.0f;
		for (std::size_t i = 0; i < text.size();)
		{
			const char32_t cp = detail::next_codepoint(text, i);
			if (cp == U'\n') {
				widest = std::max(widest, line);
				line = 0.0f;
				continue;
			}
			line += glyph(cp).advance;
		}
		return std::max(widest, line);
	}

} // namespace luxel
