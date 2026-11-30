// Pruebas de la lógica de games/iria25d sin GPU (hito G).
//   - place_background (G3a): el fondo cubre la ventana y el parallax lo
//     desplaza de un borde al otro.

#include "parallax.h"
#include <cmath>
#include <cstdint>
#include <iostream>

namespace
{
	int g_failures = 0;

	void check(bool condition, const char* what, int line)
	{
		if (!condition) {
			++g_failures;
			std::cout << "  FALLO (linea " << line << "): " << what << "\n";
		}
	}

	bool near(double a, double b, double eps = 1e-3) { return std::abs(a - b) <= eps; }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

// Imagen del bosque: 1280 x 704.
constexpr double k_forest_aspect = 1280.0 / 704.0;

// 1) Ventana 1280x720: cubre el alto (720) y el ancho sale de la proporción
//    (1309,1), algo más que la ventana. El parallax va de un borde al otro.
static void test_cover_by_height()
{
	std::cout << "[1] place_background: cubre por el alto\n";
	const double w = 720.0 * k_forest_aspect;   // 1309,09
	const BackgroundPlacement left = place_background(1280, 720, static_cast<float>(k_forest_aspect), 1.0f, -1.0f);
	CHECK(near(left.height, 720.0) && near(left.width, w));
	CHECK(near(left.left, 0.0) && near(left.top, 0.0));                // borde izquierdo
	const BackgroundPlacement right = place_background(1280, 720, static_cast<float>(k_forest_aspect), 1.0f, 1.0f);
	CHECK(near(right.left + right.width, 1280.0));                     // borde derecho
	const BackgroundPlacement middle = place_background(1280, 720, static_cast<float>(k_forest_aspect), 1.0f, 0.0f);
	CHECK(near(middle.left, -(w - 1280.0) / 2.0));                     // centrada
}

// 2) Ventana muy ancha (2560x720): con el alto de la ventana no llegaría al
//    ancho; manda el ancho (2560) y el alto sale de la proporción (1408),
//    centrada en vertical (sobresale 344 por arriba y por abajo).
static void test_cover_by_width()
{
	std::cout << "[2] place_background: cubre por el ancho\n";
	const BackgroundPlacement p = place_background(2560, 720, static_cast<float>(k_forest_aspect), 1.0f, 0.0f);
	CHECK(near(p.width, 2560.0) && near(p.height, 2560.0 / k_forest_aspect));
	CHECK(near(p.top, (720.0 - 2560.0 / k_forest_aspect) / 2.0));
	CHECK(near(p.left, 0.0));   // no sobra nada en horizontal: no hay parallax
}

// 3) zoom 1,3: los dos lados 1,3 veces mayores, más margen para moverse; y
//    travel fuera de [-1, 1] se recorta.
static void test_zoom_and_clamp()
{
	std::cout << "[3] place_background: zoom y recorte de travel\n";
	const float aspect = static_cast<float>(k_forest_aspect);
	const BackgroundPlacement p = place_background(1280, 720, aspect, 1.3f, 1.0f);
	CHECK(near(p.height, 720.0 * 1.3) && near(p.width, 720.0 * 1.3 * k_forest_aspect));
	CHECK(near(p.top, (720.0 - 720.0 * 1.3) / 2.0));
	CHECK(near(p.left + p.width, 1280.0));

	const BackgroundPlacement far_right = place_background(1280, 720, aspect, 1.3f, 5.0f);
	const BackgroundPlacement far_left  = place_background(1280, 720, aspect, 1.3f, -3.0f);
	CHECK(near(far_right.left, p.left));
	CHECK(near(far_left.left, 0.0));
}

// 4) Muchos tamaños al azar: siempre cubre la ventana entera, sin deformar.
static void test_always_covers()
{
	std::cout << "[4] place_background: siempre cubre, sin deformar\n";
	uint32_t seed = 2024;
	auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 16777216.0f; };
	bool covers = true;
	bool keeps_aspect = true;
	for (int i = 0; i < 10000; ++i)
	{
		const float vw = 100.0f + 3000.0f * next();
		const float vh = 100.0f + 2000.0f * next();
		const float aspect = 0.3f + 3.0f * next();
		const float zoom = 1.0f + next();
		const float travel = -1.5f + 3.0f * next();
		const BackgroundPlacement p = place_background(vw, vh, aspect, zoom, travel);
		const float eps = 0.01f;
		if (p.left > eps || p.top > eps || p.left + p.width < vw - eps || p.top + p.height < vh - eps) { covers = false; }
		if (!near(p.width / p.height, aspect, 1e-3)) { keeps_aspect = false; }
	}
	CHECK(covers);
	CHECK(keeps_aspect);
}

int main()
{
	std::cout << std::unitbuf;
	test_cover_by_height();
	test_cover_by_width();
	test_zoom_and_clamp();
	test_always_covers();

	if (g_failures == 0) {
		std::cout << "TODO OK\n";
		return 0;
	}
	std::cout << g_failures << " FALLOS\n";
	return 1;
}
