#pragma once

// El atlas de una fuente a un tamaño (T5): todas las letras pedidas, rasterizadas y
// colocadas en UNA imagen de cobertura, con lo que hace falta para escribir con
// ellas (dónde está cada una, cómo se coloca respecto al lápiz y cuánto avanza).
//
// Escenario, Segoe UI negrita a 48 px por em, de U+0020 a U+00FF:
//
//   +----------------------------------------------+   ancho fijo (512)
//   | ¶ Ø W M @ Q ...    <- estante 1 (las más altas) |
//   | A B C D ...        <- estante 2                 |   alto: lo que ocupen
//   | a c e ...                                       |
//   +----------------------------------------------+
//
// Cada letra lleva "padding" píxeles vacíos alrededor (que el filtrado lineal no
// mezcle una con su vecina). Solo std: la imagen es de un byte por píxel; pasarla a
// RGBA para la textura es cosa de quien la use.

#include <luxel/ttf/font.h>
#include <cstdint>
#include <span>
#include <vector>

namespace luxel::ttf
{
	struct AtlasDescriptor
	{
		float pixels_per_em{};                 // tamaño de la letra (el "48 px")
		std::span<const char32_t> codepoints;  // los que se quieren; los que la fuente no
		                                       // tiene se saltan, y los repetidos van una vez
		uint32_t width{ 512 };                 // ancho fijo; el alto sale de lo que ocupe
		uint32_t padding{ 1 };                 // píxeles vacíos entre letras y con el borde
	};

	struct AtlasGlyph
	{
		char32_t codepoint{};
		uint16_t glyph{};          // número de glifo en la fuente
		uint32_t x{};              // su rectángulo en el atlas (sin el padding)
		uint32_t y{};
		uint32_t width{};          // 0 x 0 si no tiene dibujo (el espacio)
		uint32_t height{};
		int32_t left{};            // dónde cae su esquina de arriba a la izquierda
		int32_t top{};             // respecto al lápiz en la línea de base (+Y abajo)
		float advance{};           // píxeles que avanza el lápiz tras ella
	};

	struct FontAtlas
	{
		uint32_t width{};
		uint32_t height{};
		std::vector<uint8_t> coverage;      // width * height, filas desde arriba
		std::vector<AtlasGlyph> glyphs;     // ordenados por codepoint

		// Medidas de la línea, en píxeles: ascent arriba de la base (positivo),
		// descent debajo (negativo) y line_height = ascent - descent + line_gap.
		float ascent{};
		float descent{};
		float line_gap{};
		float line_height{};

		// nullptr si el carácter no está en el atlas.
		const AtlasGlyph* find(char32_t codepoint) const;
	};

	// Lanza std::invalid_argument si el descriptor no cuadra (tamaño <= 0, ancho 0, o
	// una letra más ancha que el atlas).
	FontAtlas build_atlas(const Font& font, const AtlasDescriptor& desc);

} // namespace luxel::ttf
