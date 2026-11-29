#include "glyph_layout.h"
#include "ui_space.h"

namespace luxel::detail
{
	// ------------------------------------------------------------------------
	// Colocar una letra respecto a la línea de base (escrito por el usuario en T5b).
	//
	// Escenario en la UI (y_sign = -1, +Y abajo), con scale = 1 para no liarse:
	//
	//     pen = (100, 100) ●──────────────────────────── arriba de la línea
	//                      │
	//                      │ baseline = 40
	//                      │        bearing.x = 2
	//                      │       ├─┤┌──────┐ ─┐
	//                      │          │      │  │ bearing.y = -30 (encima: negativo)
	//                      │          │  g   │  │
	//       línea de base  ●──────────┼──────┼──┘───────  y = 100 + 40 = 140
	//                                 │      │  size = (20, 38): la cola baja 8
	//                                 └──────┘
	//
	//   esquina de arriba a la izquierda de la letra = (102, 110); centro = (112, 129).
	//
	// Pasos: pen -> línea de base -> esquina de la letra -> centro (rect_center).
	//   - Lo que viene en "px de la fuente" (baseline, bearing, size) se escala; el
	//     pen ya está en unidades del lote.
	//   - baseline + bearing.y van con +Y ABAJO: "bajar" es y -= y_sign * algo
	//     (ui_space.h), así vale para el mundo y para la UI.
	//
	// La rejilla es un caso particular (baseline = 0, bearing = (-padding, -padding)).
	// Lo prueba el caso 9 de test_renderer2d.
	// ------------------------------------------------------------------------

	GlyphQuad place_glyph(math::Vector2f pen, float baseline, math::Vector2f bearing, math::Vector2f size,
	                      float scale, float y_sign)
	{
		const float scaled_baseline = baseline * scale;
		const math::Vector2f scaled_bearing = bearing * scale;
		const math::Vector2f scaled_size = size * scale;

		math::Vector2f top_left{};
		top_left.x = pen.x + scaled_bearing.x;
		top_left.y = pen.y - y_sign * (scaled_baseline + scaled_bearing.y);

		auto center = rect_center(top_left, scaled_size, y_sign);

		return { .center = center, .size = scaled_size };
	}

} // namespace luxel::detail
