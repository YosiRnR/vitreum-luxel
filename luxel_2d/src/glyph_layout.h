#pragma once

// Dónde va el quad de cada letra (hito T5b). Aparte y sin GPU para probarlo en
// tests/test_renderer2d. Solo std y las matemáticas de luxel.

#include <luxel/math/vectors.h>

namespace luxel::detail
{
	struct GlyphQuad
	{
		math::Vector2f center;   // en unidades del lote (lo que pide draw_quad)
		math::Vector2f size;
	};

	// Escrita por el usuario (src/glyph_layout.cpp). Coloca una letra respecto a la línea de base.
	//   pen:      esquina de arriba a la izquierda de la LÍNEA en el punto donde va
	//             esta letra (unidades del lote; lo que draw_text va avanzando).
	//   baseline: px de la fuente desde la parte de arriba de la línea hasta la
	//             línea de base (BitmapFont::baseline()).
	//   bearing:  px de la fuente desde el lápiz sobre la línea de base hasta la
	//             esquina de arriba a la izquierda de la letra, con +Y ABAJO
	//             (BitmapFont::Glyph::bearing).
	//   size:     tamaño de la letra en px de la fuente.
	//   scale:    unidades del lote por px de la fuente.
	//   y_sign:   +1 mundo (+Y arriba), -1 UI (+Y abajo); ver ui_space.h.
	GlyphQuad place_glyph(math::Vector2f pen, float baseline, math::Vector2f bearing, math::Vector2f size,
	                      float scale, float y_sign);

} // namespace luxel::detail
