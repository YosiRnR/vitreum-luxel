// Pruebas de la parte de CPU de luxel_3d (hito R5f), sin GPU:
//   - order_draws (R5f-3): el orden de dibujo de Renderer3D.
//   - make_cube y make_sphere: número de vértices e índices, normales de
//     longitud 1 hacia fuera, UV en [0, 1], índices en rango y triángulos
//     ANTIHORARIOS vistos desde fuera (el contrato de cara frontal de luxel).
//
// La parte con GPU (Mesh sube los buffers, se dibuja sin avisos) está en
// test_deferred y se ve en test_1.

#include <luxel/mesh.h>
#include "draw_order.h"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <vector>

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

	struct V3 { double x, y, z; };

	V3 pos(const luxel::Vertex3D& v) { return { v.position[0], v.position[1], v.position[2] }; }
	V3 nrm(const luxel::Vertex3D& v) { return { v.normal[0], v.normal[1], v.normal[2] }; }
	V3 sub(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	V3 cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	double length(V3 a) { return std::sqrt(dot(a, a)); }
	bool near(double a, double b, double eps = 1e-5) { return std::abs(a - b) <= eps; }

	// Lo que tiene que cumplir cualquier malla de luxel_3d. Devuelve el número
	// de triángulos de área 0 (los de los polos de la esfera pueden serlo).
	//   - índices múltiplo de 3 y en rango;
	//   - normales de longitud 1, UV en [0, 1];
	//   - cada triángulo con área: (b - a) x (c - a) en el mismo sentido que la
	//     normal de sus vértices (antihorario visto desde fuera).
	// Además calcula el área y el volumen con signo (suma de a . (b x c) / 6):
	// el volumen solo sale positivo si TODOS van hacia fuera, y solo sale el de
	// la figura si la superficie está cerrada.
	struct MeshStats { uint32_t degenerate = 0; double area = 0; double volume = 0; bool ok = true; };

	MeshStats check_mesh(const luxel::MeshData& mesh, int line)
	{
		MeshStats stats;
		auto expect = [&](bool c, const char* what) {
			if (!c) { stats.ok = false; check(false, what, line); }
		};

		expect(!mesh.vertices.empty(), "hay vertices");
		expect(!mesh.indices.empty() && mesh.indices.size() % 3 == 0, "indices en triangulos");
		for (uint32_t i : mesh.indices) {
			if (i >= mesh.vertices.size()) { expect(false, "indice en rango"); return stats; }
		}
		for (const auto& v : mesh.vertices)
		{
			if (!near(length(nrm(v)), 1.0, 1e-4)) { expect(false, "normal de longitud 1"); break; }
			if (v.uv[0] < 0 || v.uv[0] > 1 || v.uv[1] < 0 || v.uv[1] > 1) { expect(false, "UV en [0, 1]"); break; }
		}

		bool reported_winding = false;
		for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
		{
			const auto& va = mesh.vertices[mesh.indices[t]];
			const auto& vb = mesh.vertices[mesh.indices[t + 1]];
			const auto& vc = mesh.vertices[mesh.indices[t + 2]];
			const V3 a = pos(va), b = pos(vb), c = pos(vc);
			const V3 n = cross(sub(b, a), sub(c, a));
			const double twice_area = length(n);
			stats.volume += dot(a, cross(b, c)) / 6.0;
			if (twice_area < 1e-9) { ++stats.degenerate; continue; }
			stats.area += twice_area / 2.0;

			const V3 na = nrm(va), nb = nrm(vb), nc = nrm(vc);
			const V3 avg{ na.x + nb.x + nc.x, na.y + nb.y + nc.y, na.z + nb.z + nc.z };
			if (dot(n, avg) <= 0 && !reported_winding) {
				reported_winding = true;
				std::cout << "  (triangulo " << t / 3 << ": indices " << mesh.indices[t] << ", "
				          << mesh.indices[t + 1] << ", " << mesh.indices[t + 2] << ")\n";
				expect(false, "triangulo antihorario visto desde fuera");
			}
		}
		return stats;
	}
}

#define CHECK(cond) check((cond), #cond, __LINE__)

// 1. El cubo: el mismo que escribiste a mano en R5d, ahora calculado.
static void test_cube()
{
	std::cout << "[1] make_cube\n";
	const luxel::MeshData cube = luxel::make_cube(2.0f);
	CHECK(cube.vertices.size() == 24);
	CHECK(cube.indices.size() == 36);

	const MeshStats s = check_mesh(cube, __LINE__);
	CHECK(s.degenerate == 0);
	CHECK(near(s.area, 6 * 4.0, 1e-4));     // 6 caras de 2 x 2
	CHECK(near(s.volume, 8.0, 1e-4));       // 2^3, positivo = todo hacia fuera

	// Cada vértice está en su cara: la coordenada del eje de la normal vale
	// +-1 (medio lado) con el signo de la normal.
	bool on_faces = true;
	for (const auto& v : cube.vertices) {
		const V3 p = pos(v), n = nrm(v);
		if (!near(dot(p, n), 1.0)) { on_faces = false; }
	}
	CHECK(on_faces);

	// Cara 0 (+Z): esquina 0 abajo a la izquierda con UV (0, 1).
	CHECK(cube.vertices[0].position[0] == -1.0f && cube.vertices[0].position[1] == -1.0f);
	CHECK(cube.vertices[0].uv[0] == 0.0f && cube.vertices[0].uv[1] == 1.0f);

	bool threw = false;
	try { (void)luxel::make_cube(0.0f); } catch (const std::invalid_argument&) { threw = true; }
	CHECK(threw);
}

// 2. Parámetros de la esfera que no valen.
static void test_sphere_arguments()
{
	std::cout << "[2] make_sphere: parametros no validos\n";
	auto throws = [](float r, uint32_t rings, uint32_t sectors) {
		try { (void)luxel::make_sphere(r, rings, sectors); } catch (const std::invalid_argument&) { return true; }
		return false;
	};
	CHECK(throws(0.0f, 8, 8));
	CHECK(throws(-1.0f, 8, 8));
	CHECK(throws(1.0f, 1, 8));
	CHECK(throws(1.0f, 8, 2));
	CHECK(!throws(1.0f, 2, 3));   // la mínima: dos franjas y tres gajos
}

// 3. Vértices de la esfera: cuántos, dónde y con qué normal y UV.
static void test_sphere_vertices()
{
	std::cout << "[3] make_sphere: vertices\n";
	constexpr float r = 2.0f;
	constexpr uint32_t rings = 6, sectors = 8;
	const luxel::MeshData s = luxel::make_sphere(r, rings, sectors);

	CHECK(s.vertices.size() == (rings + 1) * (sectors + 1));
	if (s.vertices.size() != (rings + 1) * (sectors + 1)) { return; }

	bool on_sphere = true, normal_is_direction = true;
	for (const auto& v : s.vertices) {
		const V3 p = pos(v), n = nrm(v);
		if (!near(length(p), r, 1e-4)) { on_sphere = false; }
		if (!near(p.x, n.x * r, 1e-4) || !near(p.y, n.y * r, 1e-4) || !near(p.z, n.z * r, 1e-4)) { normal_is_direction = false; }
	}
	CHECK(on_sphere);
	CHECK(normal_is_direction);   // normal = posición / radio

	auto at = [&](uint32_t row, uint32_t col) -> const luxel::Vertex3D& { return s.vertices[row * (sectors + 1) + col]; };

	// Fila 0 = polo norte (0, r, 0) con v = 0; fila rings = polo sur con v = 1.
	CHECK(near(at(0, 3).position[1], r, 1e-4) && near(at(0, 3).uv[1], 0.0));
	CHECK(near(at(rings, 5).position[1], -r, 1e-4) && near(at(rings, 5).uv[1], 1.0));

	// La costura: primera y última columna en el mismo sitio, con u = 0 y u = 1.
	bool seam = true;
	for (uint32_t row = 0; row <= rings; ++row) {
		const auto& first = at(row, 0);
		const auto& last = at(row, sectors);
		if (!near(length(sub(pos(first), pos(last))), 0.0, 1e-4)) { seam = false; }
		if (!near(first.uv[0], 0.0) || !near(last.uv[0], 1.0)) { seam = false; }
	}
	CHECK(seam);

	// El ecuador (fila rings / 2) tiene y = 0.
	CHECK(near(at(rings / 2, 2).position[1], 0.0, 1e-4));
}

// 4. Triángulos de la esfera: antihorarios desde fuera, superficie cerrada.
static void test_sphere_triangles()
{
	std::cout << "[4] make_sphere: triangulos\n";
	constexpr float r = 1.0f;
	constexpr uint32_t rings = 16, sectors = 32;
	const luxel::MeshData s = luxel::make_sphere(r, rings, sectors);
	if (s.indices.empty()) { CHECK(!s.indices.empty()); return; }

	// Con los triángulos de los polos o sin ellos (los de área 0).
	const size_t with_poles    = size_t{ rings } * sectors * 6;
	const size_t without_poles = (size_t{ rings } - 2) * sectors * 6 + 2 * size_t{ sectors } * 3;
	CHECK(s.indices.size() == with_poles || s.indices.size() == without_poles);

	const MeshStats st = check_mesh(s, __LINE__);
	if (s.indices.size() == with_poles) {
		CHECK(st.degenerate == 2 * sectors);   // uno por celda en cada polo
	} else {
		CHECK(st.degenerate == 0);
	}

	// Un poliedro inscrito queda algo por debajo de la esfera (16 x 32: ~1-2 %).
	const double sphere_area = 4.0 * std::numbers::pi * r * r;
	const double sphere_volume = 4.0 / 3.0 * std::numbers::pi * r * r * r;
	CHECK(st.area < sphere_area && st.area > 0.97 * sphere_area);
	CHECK(st.volume < sphere_volume && st.volume > 0.95 * sphere_volume);   // positivo: todo hacia fuera
}

// ----------------------------------------------------------------------------
// 5) order_draws (R5f-3): por pipeline, luego por malla, estable.
// ----------------------------------------------------------------------------
static void test_order_draws()
{
	using luxel::detail::DrawKey;
	using luxel::detail::order_draws;
	std::vector<uint32_t> order;

	// Vacío: nada que ordenar.
	order = { 7, 7 };
	order_draws({}, order);
	CHECK(order.empty());

	// Ya en orden: se queda igual.
	const DrawKey sorted[] = { { 0, 10 }, { 0, 10 }, { 0, 20 }, { 1, 10 } };
	order_draws(sorted, order);
	CHECK((order == std::vector<uint32_t>{ 0, 1, 2, 3 }));

	// El ejemplo de draw_order.h (A = 10, B = 20).
	const DrawKey example[] = { { 1, 10 }, { 0, 20 }, { 0, 10 }, { 1, 10 }, { 0, 20 } };
	order_draws(example, order);
	CHECK((order == std::vector<uint32_t>{ 2, 1, 4, 0, 3 }));

	// El pipeline manda sobre la malla: (0, 99) va antes que (1, 1).
	const DrawKey pipeline_first[] = { { 1, 1 }, { 0, 99 } };
	order_draws(pipeline_first, order);
	CHECK((order == std::vector<uint32_t>{ 1, 0 }));

	// Todos iguales: el orden de envío intacto (estabilidad).
	const DrawKey equal[] = { { 0, 5 }, { 0, 5 }, { 0, 5 }, { 0, 5 } };
	order_draws(equal, order);
	CHECK((order == std::vector<uint32_t>{ 0, 1, 2, 3 }));
}

// ----------------------------------------------------------------------------
// 6) order_draws con muchos al azar: es una permutación, queda ordenado por
//    (pipeline, malla) y, a igual clave, los índices crecen (estable).
// ----------------------------------------------------------------------------
static void test_order_draws_random()
{
	using luxel::detail::DrawKey;
	std::vector<DrawKey> keys;
	uint32_t seed = 12345;
	auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
	for (int i = 0; i < 20000; ++i) {
		keys.push_back({ next() % 2, 1000 + next() % 7 });
	}

	std::vector<uint32_t> order;
	luxel::detail::order_draws(keys, order);
	if (order.size() != keys.size()) { CHECK(order.size() == keys.size()); return; }

	std::vector<bool> seen(keys.size(), false);
	bool permutation = true;
	for (const uint32_t i : order) {
		if (i >= keys.size() || seen[i]) { permutation = false; break; }
		seen[i] = true;
	}
	CHECK(permutation);
	if (!permutation) { return; }

	bool in_order = true;
	bool stable = true;
	for (size_t i = 1; i < order.size(); ++i) {
		const DrawKey& a = keys[order[i - 1]];
		const DrawKey& b = keys[order[i]];
		if (a.pipeline > b.pipeline || (a.pipeline == b.pipeline && a.mesh > b.mesh)) { in_order = false; }
		if (a.pipeline == b.pipeline && a.mesh == b.mesh && order[i - 1] > order[i]) { stable = false; }
	}
	CHECK(in_order);
	CHECK(stable);
}

int main()
{
	std::cout << std::unitbuf;
	test_cube();
	test_sphere_arguments();
	test_sphere_vertices();
	test_sphere_triangles();
	test_order_draws();
	test_order_draws_random();

	if (g_failures == 0) {
		std::cout << "TODO OK\n";
		return 0;
	}
	std::cout << g_failures << " FALLOS\n";
	return 1;
}
