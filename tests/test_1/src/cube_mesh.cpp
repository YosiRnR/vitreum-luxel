#include "cube_mesh.h"

#include <array>

// Las caras, en el orden de cube_mesh.h. Cómo pensar cada una: ponte FUERA del cubo mirando a esa cara (para +Z,
// desde z = +5 mirando hacia -Z). Decide qué eje del mundo queda a tu derecha
// y cuál hacia arriba en lo que ves, y numera las esquinas como en la +Z:
//
//     3 ---- 2        0 = abajo a la izquierda, 1 = abajo a la derecha,
//     |    / |        2 = arriba a la derecha,  3 = arriba a la izquierda
//     |  /   |        (tal como se VEN desde fuera)
//     0 ---- 1        triángulos (0, 1, 2) y (0, 2, 3): antihorarios
//
// Pista para comprobarlo sin ventana: para el triángulo (a, b, c),
// (b - a) x (c - a) debe apuntar HACIA FUERA (en el sentido de la normal).
// Los índices de la cara n son los de la cara 0 sumando 4 * n.

namespace
{
	constexpr float h = 0.5f;   // medio lado

	constexpr std::array k_vertices{
		// Cara 0: +Z. Vista desde fuera: +X a la derecha, +Y arriba.
		CubeVertex{ { -h, -h,  h }, { 0.0f, 0.0f, 1.0f } },   // 0 abajo izquierda
		CubeVertex{ {  h, -h,  h }, { 0.0f, 0.0f, 1.0f } },   // 1 abajo derecha
		CubeVertex{ {  h,  h,  h }, { 0.0f, 0.0f, 1.0f } },   // 2 arriba derecha
		CubeVertex{ { -h,  h,  h }, { 0.0f, 0.0f, 1.0f } },   // 3 arriba izquierda

		// Cara 1: -Z. Vista desde fuera: derecha -X, arriba +Y.
		CubeVertex{ {  h, -h, -h }, { 0.0f,  0.0f, -1.0f } }, // 4
		CubeVertex{ { -h, -h, -h }, { 0.0f,  0.0f, -1.0f } }, // 5
		CubeVertex{ { -h,  h, -h }, { 0.0f,  0.0f, -1.0f } }, // 6
		CubeVertex{ {  h,  h, -h }, { 0.0f,  0.0f, -1.0f } }, // 7

		// Cara 2: +X. Vista desde fuera: derecha -Z, arriba +Y.
		CubeVertex{ { h, -h,  h }, { 1.0f,  0.0f,  0.0f } }, // 8
		CubeVertex{ { h, -h, -h }, { 1.0f,  0.0f,  0.0f } }, // 9
		CubeVertex{ { h,  h, -h }, { 1.0f,  0.0f,  0.0f } }, // 10
		CubeVertex{ { h,  h,  h }, { 1.0f,  0.0f,  0.0f } }, // 11

		// Cara 3: -X. Vista desde fuera: derecha +Z, arriba +Y.
		CubeVertex{ { -h, -h, -h }, { -1.0f,  0.0f,  0.0f } }, // 12
		CubeVertex{ { -h, -h,  h }, { -1.0f,  0.0f,  0.0f } }, // 13
		CubeVertex{ { -h,  h,  h }, { -1.0f,  0.0f,  0.0f } }, // 14
		CubeVertex{ { -h,  h, -h }, { -1.0f,  0.0f,  0.0f } }, // 15

		// Cara 4: +Y. Vista desde fuera: derecha +X, arriba -Z.
		CubeVertex{ { -h,  h,  h }, { 0.0f,  1.0f,  0.0f } }, // 16
		CubeVertex{ {  h,  h,  h }, { 0.0f,  1.0f,  0.0f } }, // 17
		CubeVertex{ {  h,  h, -h }, { 0.0f,  1.0f,  0.0f } }, // 18
		CubeVertex{ { -h,  h, -h }, { 0.0f,  1.0f,  0.0f } }, // 19

		// Cara 5: -Y. Vista desde fuera: derecha +X, arriba +Z.
		CubeVertex{ { -h, -h, -h }, { 0.0f, -1.0f,  0.0f } }, // 20
		CubeVertex{ {  h, -h, -h }, { 0.0f, -1.0f,  0.0f } }, // 21
		CubeVertex{ {  h, -h,  h }, { 0.0f, -1.0f,  0.0f } }, // 22
		CubeVertex{ { -h, -h,  h }, { 0.0f, -1.0f,  0.0f } }, // 23
	};

	constexpr std::array<uint16_t, 36> k_indices{
		0,   1,  2,    0,  2,  3, // cara 0
		4,   5,  6,    4,  6,  7, // cara 1 (-Z)
		8,   9, 10,    8, 10, 11, // cara 2 (+X)
		12, 13, 14,   12, 14, 15, // cara 3 (-X)
		16, 17, 18,   16, 18, 19, // cara 4 (+Y)
		20, 21, 22,   20, 22, 23, // cara 5 (-Y)
	};
}

std::span<const CubeVertex> cube_vertices() { return k_vertices; }
std::span<const uint16_t>   cube_indices()  { return k_indices; }
