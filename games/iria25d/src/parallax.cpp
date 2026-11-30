#include "parallax.h"
#include <algorithm>

// place_background (G3a, escrita por el usuario; contrato en parallax.h).
// Cover: se parte del alto de la ventana y, si con él el ancho no llega
// (ventana muy ancha), manda el ancho. Luego el zoom, que deja margen en
// horizontal. travel de [-1, 1] se lleva a [0, 1] (norm_t) y desplaza la
// imagen esa fracción de lo que sobra: 0 = borde izquierdo, 1 = derecho.
// (std::max) entre paréntesis por la macro max de <windows.h> (clamp no tiene).
BackgroundPlacement place_background(float view_width, float view_height, float image_aspect, float zoom, float travel)
{
	float h = view_height;
	float w = h * image_aspect;

	if (w < view_width)
	{
		w = view_width;
		h = w / image_aspect;
	}

	const float clamped_travel = std::clamp(travel, -1.0f, 1.0f);

	w *= zoom;
	h *= zoom;

	const float surplus_x = (std::max)(0.0f, w - view_width);
	const float norm_t = 0.5f * (clamped_travel + 1.0f); // 0.0 en -1, 0.5 en 0, 1.0 en +1

	const float left = -norm_t * surplus_x;
	const float top = 0.5f * (view_height - h);

	return { left, top, w, h };
}
