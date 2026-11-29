#pragma once

// BitmapFont: una fuente hecha de una imagen (atlas) con los caracteres, más lo que
// avanza cada uno. Renderer2D::draw_text la usa para convertir texto en quads (uno
// por letra) dentro del mismo lote.
//
// Igual que el núcleo de luxel no lee ficheros, BitmapFont tampoco: recibe los
// píxeles y las medidas ya preparados. Quién los genere (una imagen de disco, GDI
// de Windows o el rasterizador de TrueType propio, luxel_ttf) no es asunto suyo.
//
// Dos formas de describir el atlas (T5b):
//
//  1. REJILLA (BitmapFontDescriptor): celdas iguales y seguidas desde
//     first_codepoint. Es lo que da GDI, que no dice la caja de cada letra.
//     Escenario, con 16 columnas desde el 32:
//       'A' = 65 -> celda 65 - 32 = 33 -> columna 33 % 16 = 1, fila 33 / 16 = 2.
//     Se dibuja la celda entera (lo vacío es transparente) y el lápiz avanza
//     advance('A') píxeles. No hay línea de base: el lápiz es la esquina de arriba a
//     la izquierda de la letra y la celda empieza "padding" más arriba y más a la
//     izquierda.
//
//  2. POR GLIFO (BitmapFontPackedDescriptor): cada letra con su rectángulo justo en
//     el atlas (empaquetado por estantes, como el de luxel_ttf) y su sitio respecto
//     al lápiz SOBRE LA LÍNEA DE BASE:
//
//          arriba de la línea de texto ──────────────────────────
//             │ ascent                  left
//             │                       ├──┤┌────┐ ─┬─ top (negativo: encima)
//             │                           │ g  │  │
//          línea de base ───── lápiz ●────┼────┼──┴──────────────
//                                         │    │  la cola de la g baja
//                                         └────┘
//
// Las dos acaban en lo mismo (Glyph): una caja con "bearing" (dónde empieza respecto
// al lápiz sobre la línea de base) y "size", y baseline() dice a cuántos píxeles de
// la parte de arriba de la línea está la línea de base. En la rejilla, baseline() = 0
// y bearing = (-padding, -padding): "la línea de base está arriba del todo".

#include <luxel/device.h>
#include <luxel/math/vectors.h>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace luxel
{
	// Forma 1: rejilla de celdas iguales.
	struct BitmapFontDescriptor
	{
		// Atlas RGBA8, filas de arriba abajo. Lo normal: RGB blanco y alfa = cuánto
		// cubre la letra ese píxel (así el color del texto se elige al dibujar).
		uint32_t atlas_width{};
		uint32_t atlas_height{};
		std::span<const std::byte> atlas_pixels;

		uint32_t cell_width{};      // tamaño de cada celda, en píxeles
		uint32_t cell_height{};
		uint32_t columns{};         // celdas por fila
		uint32_t padding{};         // margen dentro de cada celda (ver arriba)

		char32_t first_codepoint{ U' ' };   // carácter de la celda 0 (las siguientes van seguidas)
		std::span<const float> advances;    // avance de cada glifo, en píxeles (uno por celda usada)
		float line_height{};                // distancia entre líneas, en píxeles

		char32_t fallback{ U'?' };          // lo que se dibuja si falta un carácter
	};

	// Una letra de un atlas por glifo, en píxeles del atlas.
	struct BitmapFontGlyph
	{
		char32_t codepoint{};
		uint32_t x{};              // rectángulo dentro del atlas
		uint32_t y{};
		uint32_t width{};          // 0 x 0 = sin dibujo (el espacio): solo avanza
		uint32_t height{};
		float left{};              // desde el lápiz sobre la línea de base hasta la
		float top{};               // esquina de arriba a la izquierda, +Y ABAJO
		float advance{};
	};

	// Forma 2: un rectángulo por letra (por ejemplo, el FontAtlas de luxel_ttf
	// pasado a RGBA8).
	struct BitmapFontPackedDescriptor
	{
		uint32_t atlas_width{};
		uint32_t atlas_height{};
		std::span<const std::byte> atlas_pixels;   // RGBA8, como en la rejilla

		std::span<const BitmapFontGlyph> glyphs;   // ordenadas por codepoint, sin repetir
		float ascent{};        // de la parte de arriba de la línea a la línea de base, px
		float line_height{};   // distancia entre líneas, px

		char32_t fallback{ U'?' };
	};

	class BitmapFont
	{
	public:
		struct Glyph
		{
			math::Vector2f uv_min;    // rectángulo en la textura
			math::Vector2f uv_max;
			math::Vector2f bearing;   // de lápiz-en-la-línea-de-base a la esquina de arriba
			                          // a la izquierda, en px de la fuente, +Y ABAJO
			math::Vector2f size;      // px de la fuente; (0, 0) = no se dibuja
			float advance{};          // píxeles que avanza el lápiz tras esta letra
		};

		// Crean la textura del atlas y la tabla de glifos. Lanzan
		// std::invalid_argument si el descriptor no cuadra (tamaños, número de
		// avances, rectángulos fuera del atlas, glifos desordenados, fallback que
		// la fuente no tiene...).
		BitmapFont(Device& device, const BitmapFontDescriptor& desc);
		BitmapFont(Device& device, const BitmapFontPackedDescriptor& desc);

		// Glifo de un carácter, o el de fallback si la fuente no lo tiene.
		const Glyph& glyph(char32_t codepoint) const;
		bool has_glyph(char32_t codepoint) const;

		Texture& texture() const { return *m_texture; }
		float line_height() const { return m_line_height; }   // píxeles
		float baseline() const { return m_baseline; }         // píxeles bajo la parte de arriba de la línea

		// Ancho en píxeles de la línea más larga de un texto (sin escalar). Para
		// centrar o alinear a la derecha: ancho_en_mundo = measure(texto) * escala.
		float measure(std::u8string_view text) const;

	private:
		void create_texture(Device& device, uint32_t width, uint32_t height, std::span<const std::byte> pixels);
		void set_fallback(char32_t fallback);
		const Glyph* find(char32_t codepoint) const;

		Ref<Texture> m_texture;
		std::vector<char32_t> m_codepoints;   // ordenados; m_glyphs[i] es el de m_codepoints[i]
		std::vector<Glyph> m_glyphs;
		uint32_t m_fallback_index{};
		float m_line_height{};
		float m_baseline{};
	};

} // namespace luxel
