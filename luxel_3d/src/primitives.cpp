#include <luxel/mesh.h>
#include <luxel/math/vectors.h>

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace luxel
{
	namespace
	{
		// Una cara del cubo vista desde FUERA: hacia dónde mira (normal) y qué
		// ejes del mundo quedan a la derecha y arriba en lo que se ve. Son los
		// mismos que escribiste a mano en tests/test_1/src/cube_mesh.cpp, solo
		// que ahora las 4 esquinas se calculan en vez de escribirse.
		struct CubeFace
		{
			float normal[3];
			float right[3];
			float up[3];
		};

		constexpr CubeFace k_cube_faces[6] = {
			{ {  0,  0,  1 }, {  1, 0,  0 }, { 0, 1,  0 } },   // +Z
			{ {  0,  0, -1 }, { -1, 0,  0 }, { 0, 1,  0 } },   // -Z
			{ {  1,  0,  0 }, {  0, 0, -1 }, { 0, 1,  0 } },   // +X
			{ { -1,  0,  0 }, {  0, 0,  1 }, { 0, 1,  0 } },   // -X
			{ {  0,  1,  0 }, {  1, 0,  0 }, { 0, 0, -1 } },   // +Y
			{ {  0, -1,  0 }, {  1, 0,  0 }, { 0, 0,  1 } },   // -Y
		};
	}

	MeshData make_cube(float size)
	{
		if (!(size > 0.0f)) {   // así también rechaza NaN
			throw std::invalid_argument("make_cube: el tamaño debe ser positivo");
		}
		const float h = size * 0.5f;

		// Esquinas como en cube_mesh.cpp: 0 abajo izquierda, 1 abajo derecha,
		// 2 arriba derecha, 3 arriba izquierda (vistas desde fuera). En
		// "unidades de cara": x = -1 izquierda / +1 derecha, y = -1 abajo / +1
		// arriba. La UV pone la textura derecha: v = 0 arriba (R1c).
		constexpr float k_corner_x[4] = { -1,  1, 1, -1 };
		constexpr float k_corner_y[4] = { -1, -1, 1,  1 };
		constexpr float k_corner_u[4] = {  0,  1, 1,  0 };
		constexpr float k_corner_v[4] = {  1,  1, 0,  0 };

		MeshData data;
		data.vertices.reserve(24);
		data.indices.reserve(36);

		for (uint32_t f = 0; f < 6; ++f)
		{
			const CubeFace& face = k_cube_faces[f];
			for (int c = 0; c < 4; ++c)
			{
				Vertex3D v{};
				for (int axis = 0; axis < 3; ++axis) {
					// centro de la cara + derecha * x + arriba * y, todo por h
					v.position[axis] = h * (face.normal[axis] + face.right[axis] * k_corner_x[c] + face.up[axis] * k_corner_y[c]);
					v.normal[axis]   = face.normal[axis];
				}
				v.uv[0] = k_corner_u[c];
				v.uv[1] = k_corner_v[c];
				data.vertices.push_back(v);
			}

			// (0, 1, 2) y (0, 2, 3): antihorarios vistos desde fuera.
			const uint32_t base = f * 4;
			for (uint32_t i : { 0u, 1u, 2u, 0u, 2u, 3u }) {
				data.indices.push_back(base + i);
			}
		}
		return data;
	}

	MeshData make_sphere(float radius, uint32_t rings, uint32_t sectors)
	{
		if (!(radius > 0.0f) || rings < 2 || sectors < 3) {
			throw std::invalid_argument("make_sphere: hace falta radio > 0, rings >= 2 y sectors >= 3");
		}

		MeshData data;

		// Esfera UV (escrita por el usuario). Rejilla de (rings + 1) filas, del
		// polo norte (phi = 0) al sur (phi = pi), por (sectors + 1) columnas
		// alrededor de Y: la última repite el sitio de la primera con u = 1 (la
		// costura). La normal es la dirección desde el centro; la posición, esa
		// dirección por el radio.
		data.vertices.reserve(static_cast<size_t>(rings + 1) * static_cast<size_t>(sectors +1 ));
		data.indices.reserve((static_cast<size_t>(rings) - 2) * sectors * 6 + static_cast<size_t>(2) * sectors * 3);

		for (uint32_t r = 0; r < rings + 1; ++r)
		{
			for (uint32_t s = 0; s < sectors + 1; ++s)
			{
				float phi   = std::numbers::pi_v<float> * r / static_cast<float>(rings);
				float theta = 2 * std::numbers::pi_v<float> * s / static_cast<float>(sectors);
				Vertex3D v{};
				math::Vector3f pos(std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta));
				v.normal[0] = pos.x;
				v.normal[1] = pos.y;
				v.normal[2] = pos.z;
				pos *= radius;
				v.position[0] = pos.x;
				v.position[1] = pos.y;
				v.position[2] = pos.z;
				v.uv[0] = s / static_cast<float>(sectors);
				v.uv[1] = r / static_cast<float>(rings);

				data.vertices.push_back(v);
			}
		}

		// Dos triángulos por celda (a, b arriba; c, d abajo), antihorarios desde
		// fuera: theta crece hacia la izquierda vista desde fuera, así que b queda
		// a la izquierda de a. Junto a cada polo, uno de los dos tiene dos
		// vértices en el polo (área 0) y se salta: (a, b, c) en la primera fila y
		// (b, d, c) en la última.
		const uint32_t stride = sectors + 1;

		for (uint32_t r = 0; r < rings; ++r)
		{
			for (uint32_t s = 0; s < sectors; ++s)
			{
				const uint32_t a = r * stride + s;
				const uint32_t b = r * stride + (s + 1);
				const uint32_t c = (r + 1) * stride + s;
				const uint32_t d = (r + 1) * stride + (s + 1);

				if (r > 0)
				{
					data.indices.push_back(a);
					data.indices.push_back(b);
					data.indices.push_back(c);
				}

				if (r + 1 < rings)
				{
					data.indices.push_back(b);
					data.indices.push_back(d);
					data.indices.push_back(c);
				}
			}
		}

		return data;
	}

	// make_quad (G2, contrato en mesh.h): esquinas 0 arriba a la izquierda, 1
	// abajo a la izquierda, 2 abajo a la derecha y 3 arriba a la derecha;
	// (0, 1, 2) y (0, 2, 3) son antihorarios vistos desde +Z.
	MeshData make_quad(float width, float height)
	{
		if (!(width > 0.0f) || !(height > 0.0f)) {
			throw std::invalid_argument("make_quad: width y height deben ser positivos");
		}

		const float half_w = 0.5f * width;
		const float half_h = 0.5f * height;

		MeshData mesh;
		mesh.vertices = {
			Vertex3D{ { -half_w,  half_h, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f } }, // 0: arriba-izq
			Vertex3D{ { -half_w, -half_h, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f } }, // 1: abajo-izq
			Vertex3D{ {  half_w, -half_h, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 1.0f } }, // 2: abajo-der
			Vertex3D{ {  half_w,  half_h, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f } }, // 3: arriba-der
		};

		mesh.indices = {
			0u, 1u, 2u,
			0u, 2u, 3u,
		};

		return mesh;
	}
}
