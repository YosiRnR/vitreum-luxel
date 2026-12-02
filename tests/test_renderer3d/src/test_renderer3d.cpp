// Pruebas de la parte de CPU de luxel_3d (hito R5f), sin GPU:
//   - order_draws (R5f-3): el orden de dibujo de Renderer3D.
//   - el lector de OBJ (hito M): read_obj (M1) y parse_obj (M2, M3).
//   - OBJ por material (M5a): usemtl en read_obj y parse_obj_parts.
//   - make_cube y make_sphere: número de vértices e índices, normales de
//     longitud 1 hacia fuera, UV en [0, 1], índices en rango y triángulos
//     ANTIHORARIOS vistos desde fuera (el contrato de cara frontal de luxel).
//
// La parte con GPU (Mesh sube los buffers, se dibuja sin avisos) está en
// test_deferred y se ve en test_1.

#include <luxel/mesh.h>
#include "draw_order.h"
#include "obj_reader.h"
#include <luxel/obj.h>
#include <clocale>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <limits>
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

// ----------------------------------------------------------------------------
// Lector de OBJ (hito M). Los OBJ van escritos aquí mismo, como texto.
// ----------------------------------------------------------------------------

// Lanza "parse" (read_obj o parse_obj) con "text" y comprueba que sale
// runtime_error cuyo mensaje empieza por "obj línea <line>: " y contiene
// "fragment".
template <typename F>
static void expect_obj_error(F&& parse, std::string_view text, size_t line, std::string_view fragment, int test_line)
{
	try {
		(void)parse(text);
		check(false, "deberia lanzar runtime_error", test_line);
	}
	catch (const std::runtime_error& e) {
		const std::string message = e.what();
		const std::string prefix = "obj l\xC3\xADnea " + std::to_string(line) + ": ";
		const bool ok = message.rfind(prefix, 0) == 0 && message.find(fragment) != std::string::npos;
		if (!ok) { std::cout << "  mensaje: " << message << "\n"; }
		check(ok, "mensaje de error con su linea", test_line);
	}
}

// 7) read_obj (M1) con un OBJ bien escrito: números, las cuatro formas de
//    esquina, negativos en crudo, lo que se ignora y los contadores por cara.
static void test_obj_read()
{
	using namespace luxel::detail;
	std::cout << "[7] read_obj\n";

	// \r\n en algunas líneas, tabuladores, comentarios al final, palabras
	// ignoradas, '+' y exponentes, "v" con cuarto número y con color, "vt"
	// con un solo número.
	const std::string_view text =
		"# cabecera\r\n"                  // 1
		"mtllib cosas.mtl\n"              // 2
		"o Cubo\n"                        // 3
		"v 1.5 -2 3e-1\r\n"               // 4
		"v\t+0.25   .5 -0   # comentario\n" // 5
		"v 0 0 0 1\n"                     // 6
		"v 1 1 1 0.2 0.3 0.4\n"           // 7
		"\n"                              // 8
		"   \t  \n"                       // 9
		"vt 0.25\n"                       // 10
		"vt 0.5 0.75 0\n"                 // 11
		"vn 0 0 1\n"                      // 12
		"g grupo\n"                       // 13
		"usemtl rojo\n"                   // 14
		"s off\n"                         // 15
		"f 1 2 3\n"                       // 16
		"f 1/1 2/2 3/1 4/2\n"             // 17
		"v 9 9 9\n"                       // 18
		"f 1//1 2//1 5//1\n"              // 19
		"f -1/-2/-1 -2/-1/-1 -3/1/1\n"    // 20
		"l 1 2";                          // 21, sin '\n' al final

	// from_chars no depende del locale: con el de España (coma decimal) tiene
	// que dar lo mismo. Si el sistema no lo tiene, se prueba con el "C".
	const char* previous = std::setlocale(LC_ALL, nullptr);
	const std::string saved = previous ? previous : "C";
	std::setlocale(LC_ALL, "es-ES");
	ObjData obj;
	try { obj = read_obj(text); }
	catch (const std::exception& e) { std::cout << "  " << e.what() << "\n"; check(false, "read_obj sin errores", __LINE__); }
	std::setlocale(LC_ALL, saved.c_str());

	CHECK(obj.positions.size() == 5);
	CHECK(obj.uvs.size() == 2);
	CHECK(obj.normals.size() == 1);
	CHECK(obj.faces.size() == 4);
	CHECK(obj.corners.size() == 13);
	if (obj.positions.size() != 5 || obj.faces.size() != 4 || obj.corners.size() != 13 || obj.uvs.size() != 2) { return; }

	CHECK(obj.positions[0][0] == 1.5f && obj.positions[0][1] == -2.0f && obj.positions[0][2] == 0.3f);
	CHECK(obj.positions[1][0] == 0.25f && obj.positions[1][1] == 0.5f && obj.positions[1][2] == 0.0f);
	CHECK(obj.positions[3][0] == 1.0f && obj.positions[3][2] == 1.0f);  // el color se ignora
	CHECK(obj.uvs[0][0] == 0.25f && obj.uvs[0][1] == 0.0f);             // sin v -> 0
	CHECK(obj.uvs[1][0] == 0.5f && obj.uvs[1][1] == 0.75f);              // V sin voltear todavía
	CHECK(obj.normals[0][2] == 1.0f);

	// Caras: línea, esquinas y lo que había definido antes de cada una.
	const ObjFace& f0 = obj.faces[0];
	CHECK(f0.line == 16 && f0.first_corner == 0 && f0.corner_count == 3);
	CHECK(f0.position_count == 4 && f0.uv_count == 2 && f0.normal_count == 1);
	const ObjFace& f1 = obj.faces[1];
	CHECK(f1.line == 17 && f1.first_corner == 3 && f1.corner_count == 4);
	const ObjFace& f2 = obj.faces[2];
	CHECK(f2.line == 19 && f2.position_count == 5);                       // ya cuenta el "v 9 9 9"
	const ObjFace& f3 = obj.faces[3];
	CHECK(f3.line == 20 && f3.first_corner == 10 && f3.corner_count == 3);

	auto same = [](const ObjCorner& c, int32_t p, int32_t t, int32_t n) {
		return c.position == p && c.uv == t && c.normal == n;
	};
	CHECK(same(obj.corners[0], 1, 0, 0));      // "1"
	CHECK(same(obj.corners[4], 2, 2, 0));      // "2/2"
	CHECK(same(obj.corners[9], 5, 0, 1));      // "5//1"
	CHECK(same(obj.corners[10], -1, -2, -1));  // negativos tal cual
	CHECK(same(obj.corners[12], -3, 1, 1));

	// usemtl (M5a): las cuatro caras van tras "usemtl rojo".
	CHECK(obj.materials.size() == 1 && obj.materials[0] == "rojo");
	CHECK(f0.material == 0 && f3.material == 0);

	// Vacío o solo comentarios: nada, sin error.
	const ObjData empty = read_obj("# nada\n\n");
	CHECK(empty.positions.empty() && empty.faces.empty());
	CHECK(empty.materials.empty());
	CHECK(read_obj("").faces.empty());
}

// 8) read_obj (M1) con errores de sintaxis: cada uno con su línea.
static void test_obj_read_errors()
{
	std::cout << "[8] read_obj: errores\n";
	auto read = [](std::string_view t) { return luxel::detail::read_obj(t); };

	expect_obj_error(read, "v 1 2\n", 1, "al menos 3", __LINE__);
	expect_obj_error(read, "v 0 0 0\nv 1,5 2 3\n", 2, "\"1,5\" no es un n", __LINE__);
	expect_obj_error(read, "v 1 2 3x\n", 1, "\"3x\"", __LINE__);
	expect_obj_error(read, "v 1 2 nan\n", 1, "\"nan\"", __LINE__);
	expect_obj_error(read, "v 1 2 inf\n", 1, "\"inf\"", __LINE__);
	expect_obj_error(read, "v 1 2 +\n", 1, "\"+\"", __LINE__);
	expect_obj_error(read, "vt\n", 1, "al menos 1", __LINE__);
	expect_obj_error(read, "vn 0 1\n", 1, "al menos 3", __LINE__);
	expect_obj_error(read, "\n\nf 1 2\n", 3, "2 esquinas", __LINE__);
	expect_obj_error(read, "f 1 0 2\n", 1, "0", __LINE__);
	expect_obj_error(read, "f 1 2 3/1/1/1\n", 1, "3 partes", __LINE__);
	expect_obj_error(read, "f 1 /1 2\n", 1, "sin posici", __LINE__);
	expect_obj_error(read, "f 1 2 3a\n", 1, "mal escrita", __LINE__);
	expect_obj_error(read, "f 1 2 1.5\n", 1, "mal escrita", __LINE__);
	expect_obj_error(read, "f 1 2 99999999999\n", 1, "demasiado grande", __LINE__);
	expect_obj_error(read, "# bien\nvx 1 2 3\n", 2, "desconocida \"vx\"", __LINE__);
	expect_obj_error(read, "V 1 2 3\n", 1, "desconocida", __LINE__); // distingue mayúsculas
}

// Casos 9 a 12: build_obj_mesh / parse_obj (M2).

// Cubo de lado 1 con 8 posiciones, 6 normales y una cara de 4 lados por cada
// normal (antihorarias vistas desde fuera). Con "negative", los mismos
// índices contados hacia atrás (todas las v y vn van antes de las caras).
static std::string cube_obj(bool negative)
{
	const char* header =
		"v -0.5 -0.5  0.5\nv  0.5 -0.5  0.5\nv  0.5  0.5  0.5\nv -0.5  0.5  0.5\n"
		"v -0.5 -0.5 -0.5\nv  0.5 -0.5 -0.5\nv  0.5  0.5 -0.5\nv -0.5  0.5 -0.5\n"
		"vn 0 0 1\nvn 0 0 -1\nvn 1 0 0\nvn -1 0 0\nvn 0 1 0\nvn 0 -1 0\n";
	const int faces[6][4] = { { 1, 2, 3, 4 }, { 6, 5, 8, 7 }, { 2, 6, 7, 3 },
	                          { 5, 1, 4, 8 }, { 4, 3, 7, 8 }, { 5, 6, 2, 1 } };
	std::string text = header;
	for (int f = 0; f < 6; ++f) {
		text += "f";
		for (int c = 0; c < 4; ++c) {
			const int p = negative ? faces[f][c] - 9 : faces[f][c];
			const int n = negative ? (f + 1) - 7 : f + 1;
			text += " " + std::to_string(p) + "//" + std::to_string(n);
		}
		text += "\n";
	}
	return text;
}

// 9) El cubo: 24 vértices (no 36: las esquinas repetidas de cada cara se
//    juntan; no 8: cada posición va con 3 normales distintas), 36 índices,
//    cerrado y hacia fuera. Con índices negativos, exactamente lo mismo.
static void test_obj_cube()
{
	std::cout << "[9] parse_obj: cubo\n";
	const luxel::MeshData cube = luxel::parse_obj(cube_obj(false));
	CHECK(cube.vertices.size() == 24);
	CHECK(cube.indices.size() == 36);
	const MeshStats s = check_mesh(cube, __LINE__);
	CHECK(s.degenerate == 0);
	CHECK(near(s.area, 6.0, 1e-5));
	CHECK(near(s.volume, 1.0, 1e-5));

	const luxel::MeshData neg = luxel::parse_obj(cube_obj(true));
	bool equal = neg.indices == cube.indices && neg.vertices.size() == cube.vertices.size();
	for (size_t i = 0; equal && i < cube.vertices.size(); ++i) {
		equal = std::memcmp(&neg.vertices[i], &cube.vertices[i], sizeof(luxel::Vertex3D)) == 0;
	}
	CHECK(equal);
}

// 10) UV (v' = 1 - v), esquinas sin UV a (0, 0) y abanico de un pentágono.
static void test_obj_uv_and_fan()
{
	std::cout << "[10] parse_obj: UV y abanico\n";
	const luxel::MeshData m = luxel::parse_obj(
		"v 0 0 0\nv 1 0 0\nv 2 1 0\nv 1 2 0\nv 0 1 0\n"
		"vt 0.25 0.75\nvt 1 0\nvn 0 0 1\n"
		"f 1/1/1 2/2/1 3//1 4//1 5//1\n");
	CHECK(m.vertices.size() == 5);
	CHECK((m.indices == std::vector<uint32_t>{ 0, 1, 2, 0, 2, 3, 0, 3, 4 }));
	if (m.vertices.size() != 5) { return; }
	CHECK(m.vertices[0].uv[0] == 0.25f && m.vertices[0].uv[1] == 0.25f);
	CHECK(m.vertices[1].uv[0] == 1.0f && m.vertices[1].uv[1] == 1.0f);
	CHECK(m.vertices[2].uv[0] == 0.0f && m.vertices[2].uv[1] == 0.0f);
	CHECK(m.vertices[4].position[0] == 0.0f && m.vertices[4].position[1] == 1.0f);
	CHECK(m.vertices[4].normal[2] == 1.0f);
}

// 11) Juntar esquinas: la misma (pos, uv, normal) es el mismo vértice
//     aunque venga en otra cara o con índices negativos; si cambia una sola
//     de las tres, es otro.
static void test_obj_dedup()
{
	std::cout << "[11] parse_obj: esquinas repetidas\n";
	const luxel::MeshData m = luxel::parse_obj(
		"v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 1\nvn 0 0 1\n"
		"f 1/1/1 2/1/1 3/1/1\n"
		"f -4/-2/-1 3/1/1 4/1/1\n"   // 1/1/1 y 3/1/1 repetidas
		"f 1/2/1 2/1/1 3/1/1\n");    // 1/2/1: otra UV -> vértice nuevo
	CHECK(m.vertices.size() == 5);
	CHECK((m.indices == std::vector<uint32_t>{ 0, 1, 2, 0, 2, 3, 4, 1, 2 }));
}

// 12) Índices fuera de rango, con la línea y lo que había.
static void test_obj_range_errors()
{
	std::cout << "[12] parse_obj: fuera de rango\n";
	auto parse = [](std::string_view t) { return luxel::parse_obj(t); };
	const std::string eight = "v 0 0 0\nv 0 0 0\nv 0 0 0\nv 0 0 0\nv 0 0 0\nv 0 0 0\nv 0 0 0\nv 0 0 0\n";

	expect_obj_error(parse, eight + "\n\n\nf 1 2 9\n", 12, "9 fuera de rango (hay 8 posiciones)", __LINE__);
	expect_obj_error(parse, eight + "f 1 2 -9\n", 9, "-9 fuera de rango (hay 8 posiciones)", __LINE__);
	expect_obj_error(parse, eight + "vt 0 0\nf 1/1 2/2 3/1\n", 10, "fuera de rango (hay 1 UV)", __LINE__);
	expect_obj_error(parse, eight + "f 1//1 2//1 3//1\n", 9, "fuera de rango (hay 0 normales)", __LINE__);
	// Un negativo cuenta desde lo definido HASTA ESA LÍNEA, no hasta el final.
	expect_obj_error(parse, "v 0 0 0\nv 0 0 0\nf -1 -2 -3\nv 0 0 0\n", 3, "fuera de rango (hay 2 posiciones)", __LINE__);
}

// Casos 13 a 18: normales que faltan (M3).

static bool near_normal(const luxel::Vertex3D& v, double x, double y, double z, double eps = 1e-5)
{
	return near(v.normal[0], x, eps) && near(v.normal[1], y, eps) && near(v.normal[2], z, eps);
}

// Octaedro sin "vn": 6 posiciones en los ejes a distancia r del centro y 8
// triángulos antihorarios vistos desde fuera.
static std::string octahedron_obj(const std::string& r)
{
	std::string text = "v " + r + " 0 0\nv -" + r + " 0 0\nv 0 " + r + " 0\nv 0 -" + r + " 0\nv 0 0 " + r + "\nv 0 0 -" + r + "\n";
	for (int sx = -1; sx <= 1; sx += 2) {
		for (int sy = -1; sy <= 1; sy += 2) {
			for (int sz = -1; sz <= 1; sz += 2) {
				const int x = sx > 0 ? 1 : 2, y = sy > 0 ? 3 : 4, z = sz > 0 ? 5 : 6;
				// (x, y, z) es antihorario visto desde fuera si sx·sy·sz > 0.
				text += sx * sy * sz > 0 ? "f " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(z) + "\n"
				                         : "f " + std::to_string(x) + " " + std::to_string(z) + " " + std::to_string(y) + "\n";
			}
		}
	}
	return text;
}

// 13) Octaedro sin "vn": 6 posiciones en los ejes y 8 triángulos iguales. Cada
//     vértice toca 4 triángulos simétricos, así que su normal suavizada es
//     justo su eje (la dirección desde el centro).
static void test_obj_smooth_octahedron()
{
	std::cout << "[13] parse_obj: normales suavizadas (octaedro)\n";
	const luxel::MeshData m = luxel::parse_obj(octahedron_obj("1"));
	CHECK(m.vertices.size() == 6); // sin vn, las esquinas de la misma posición comparten vértice
	CHECK(m.indices.size() == 24);
	const MeshStats s = check_mesh(m, __LINE__);
	CHECK(near(s.area, 4.0 * std::sqrt(3.0), 1e-4));
	CHECK(near(s.volume, 4.0 / 3.0, 1e-5));

	bool along_axis = true;
	for (const auto& v : m.vertices) {
		if (!near_normal(v, v.position[0], v.position[1], v.position[2])) { along_axis = false; }
	}
	CHECK(along_axis);
}

// 14) Ponderar por área: el vértice del origen toca un triángulo grande que
//     mira a +Z (producto vectorial (0, 0, 16)) y uno pequeño que mira a +X
//     ((1, 0, 0)). Su normal es (1, 0, 16) normalizada, NO (1, 0, 1)
//     normalizada, que sería la media sin ponderar.
static void test_obj_smooth_area_weighted()
{
	std::cout << "[14] parse_obj: normales ponderadas por area\n";
	const luxel::MeshData m = luxel::parse_obj(
		"v 0 0 0\nv 4 0 0\nv 0 4 0\nv 0 1 0\nv 0 0 1\n"
		"f 1 2 3\n"
		"f 1 4 5\n");
	CHECK(m.vertices.size() == 5);
	if (m.vertices.size() != 5) { return; }
	const double len = std::sqrt(257.0);
	CHECK(near_normal(m.vertices[0], 1.0 / len, 0.0, 16.0 / len));
	CHECK(near_normal(m.vertices[1], 0.0, 0.0, 1.0)); // solo en el grande
	CHECK(near_normal(m.vertices[3], 1.0, 0.0, 0.0)); // solo en el pequeño
}

// 15) Mezcla: la cara con "vn" conserva la normal del fichero tal cual
//     (aunque no sea la geométrica) y la que no trae se calcula.
static void test_obj_smooth_mixed()
{
	std::cout << "[15] parse_obj: con y sin vn en el mismo fichero\n";
	const luxel::MeshData m = luxel::parse_obj(
		"v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 5\nv 1 0 5\nv 0 1 5\n"
		"vn 1 0 0\n"
		"f 1//1 2//1 3//1\n"   // geométricamente mira a +Z, pero el fichero dice +X
		"f 4 6 5\n");          // mira a -Z
	CHECK(m.vertices.size() == 6);
	if (m.vertices.size() != 6) { return; }
	bool kept = true, computed = true;
	for (int i = 0; i < 3; ++i) {
		if (!near_normal(m.vertices[i], 1.0, 0.0, 0.0)) { kept = false; }
		if (!near_normal(m.vertices[3 + i], 0.0, 0.0, -1.0)) { computed = false; }
	}
	CHECK(kept);
	CHECK(computed);
}

// 16) Triángulo degenerado (los 3 puntos en línea): el producto vectorial
//     es (0, 0, 0) y normalizarlo dividiría entre 0. La normal que salga es
//     cosa tuya, pero tiene que ser un número y de longitud 1 (nada de NaN).
static void test_obj_smooth_degenerate()
{
	std::cout << "[16] parse_obj: triangulo degenerado sin vn\n";
	const luxel::MeshData m = luxel::parse_obj("v 0 0 0\nv 1 0 0\nv 2 0 0\nf 1 2 3\n");
	CHECK(m.vertices.size() == 3);
	bool finite_unit = true;
	for (const auto& v : m.vertices) {
		const V3 n = nrm(v);
		if (!std::isfinite(n.x) || !std::isfinite(n.y) || !std::isfinite(n.z) || !near(length(n), 1.0, 1e-5)) {
			finite_unit = false;
		}
	}
	CHECK(finite_unit);
}

// 17) Costura de UV sin "vn": dos triángulos que comparten la arista de las
//     posiciones 1 y 3, cada uno con su UV. Esas posiciones dan DOS vértices
//     cada una (otra UV = otra clave), pero la normal sale de la POSICIÓN:
//     los dos lados de la costura deben quedar iguales, (1, 0, 1) normalizada
//     (+Z del primero y +X del segundo, de la misma área). Sumando por
//     vértice, cada lado se quedaría solo con la normal de su triángulo.
static void test_obj_smooth_uv_seam()
{
	std::cout << "[17] parse_obj: costura de UV sin vn\n";
	const luxel::MeshData m = luxel::parse_obj(
		"v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\n"
		"vt 0 0\nvt 1 1\n"
		"f 1/1 2/1 3/1\n"    // mira a +Z
		"f 1/2 3/2 4/2\n");  // mira a +X
	// Vértices: 0 = 1/1, 1 = 2/1, 2 = 3/1, 3 = 1/2, 4 = 3/2, 5 = 4/2.
	CHECK(m.vertices.size() == 6);
	if (m.vertices.size() != 6) { return; }
	const double h = 1.0 / std::sqrt(2.0);
	CHECK(near_normal(m.vertices[0], h, 0.0, h));
	CHECK(near_normal(m.vertices[3], h, 0.0, h));
	CHECK(near_normal(m.vertices[2], h, 0.0, h));
	CHECK(near_normal(m.vertices[4], h, 0.0, h));
	CHECK(near_normal(m.vertices[1], 0.0, 0.0, 1.0)); // posición 2: solo el primero
	CHECK(near_normal(m.vertices[5], 1.0, 0.0, 0.0)); // posición 4: solo el segundo
}

// 18) Un modelo diminuto (el octaedro a escala 0,0001, como un modelo en
//     milímetros escalado a metros) es igual de válido: sus productos
//     vectoriales miden ~1e-8, por debajo del umbral absoluto de
//     Vector3f::normalized(), y no deben acabar en la normal de repuesto.
static void test_obj_smooth_tiny()
{
	std::cout << "[18] parse_obj: modelo diminuto sin vn\n";
	const luxel::MeshData m = luxel::parse_obj(octahedron_obj("0.0001"));
	CHECK(m.vertices.size() == 6);
	bool along_axis = true;
	for (const auto& v : m.vertices) {
		const double s = 1.0 / 0.0001;
		if (!near_normal(v, v.position[0] * s, v.position[1] * s, v.position[2] * s, 1e-4)) { along_axis = false; }
	}
	CHECK(along_axis);
}

// 19) make_quad: 4 vértices y 6 índices, todo en z = 0 con normal +Z, área
//     ancho x alto, los dos triángulos antihorarios vistos desde +Z
//     (check_mesh lo mira con la normal) y la UV derecha: (0,0) en la esquina
//     de arriba a la izquierda y (1,1) en la de abajo a la derecha.
static void test_make_quad()
{
	std::cout << "[19] make_quad\n";
	const luxel::MeshData quad = luxel::make_quad(2.0f, 3.0f);
	CHECK(quad.vertices.size() == 4);
	CHECK(quad.indices.size() == 6);
	if (quad.vertices.size() != 4 || quad.indices.size() != 6) { return; }

	const MeshStats s = check_mesh(quad, __LINE__);
	CHECK(s.degenerate == 0);
	CHECK(near(s.area, 6.0, 1e-5));

	bool flat = true;
	for (const auto& v : quad.vertices) {
		if (v.position[2] != 0.0f || v.normal[0] != 0.0f || v.normal[1] != 0.0f || v.normal[2] != 1.0f) { flat = false; }
	}
	CHECK(flat);

	// Cada esquina con su UV, esté en el orden que esté.
	auto uv_at = [&](float x, float y, float u, float v) {
		for (const auto& vert : quad.vertices) {
			if (vert.position[0] == x && vert.position[1] == y) {
				return vert.uv[0] == u && vert.uv[1] == v;
			}
		}
		return false;
	};
	CHECK(uv_at(-1.0f,  1.5f, 0.0f, 0.0f));   // arriba a la izquierda
	CHECK(uv_at( 1.0f,  1.5f, 1.0f, 0.0f));   // arriba a la derecha
	CHECK(uv_at( 1.0f, -1.5f, 1.0f, 1.0f));   // abajo a la derecha
	CHECK(uv_at(-1.0f, -1.5f, 0.0f, 1.0f));   // abajo a la izquierda

	auto rejects = [](float w, float h) {
		try { (void)luxel::make_quad(w, h); } catch (const std::invalid_argument&) { return true; }
		return false;
	};
	CHECK(rejects(0.0f, 1.0f));
	CHECK(rejects(1.0f, -1.0f));
	CHECK(rejects(std::numeric_limits<float>::quiet_NaN(), 1.0f));
}

// ----------------------------------------------------------------------------
// M5a: OBJ por material (usemtl).
// ----------------------------------------------------------------------------

// 20) read_obj apunta el material de cada cara: "" antes del primer usemtl,
//     nombres sin repetir en orden de primer uso, un usemtl sin caras detrás no
//     cuenta, el nombre es el resto de la línea (con espacios, sin comentario).
static void test_obj_read_materials()
{
	using namespace luxel::detail;
	std::cout << "[20] read_obj: usemtl\n";
	const std::string_view text =
		"v 0 0 0\nv 1 0 0\nv 0 1 0\n"           // 1-3
		"f 1 2 3\n"                             // 4: sin material -> ""
		"usemtl A\n"                            // 5
		"f 1 2 3\n"                             // 6: A
		"usemtl B\n"                            // 7: B sin caras: no se apunta
		"usemtl C\n"                            // 8
		"f 1 2 3\n"                             // 9: C
		"usemtl A\n"                            // 10: A otra vez: el mismo número
		"f 1 2 3\n"                             // 11
		"usemtl \t nombre con espacios  # x\n"  // 12
		"f 1 2 3\n";                            // 13
	ObjData obj;
	try { obj = read_obj(text); }
	catch (const std::exception& e) { std::cout << "  " << e.what() << "\n"; check(false, "read_obj sin errores", __LINE__); return; }

	const std::vector<std::string> expected = { "", "A", "C", "nombre con espacios" };
	CHECK(obj.materials == expected);
	CHECK(obj.faces.size() == 5);
	if (obj.faces.size() == 5) {
		CHECK(obj.faces[0].material == 0);
		CHECK(obj.faces[1].material == 1);
		CHECK(obj.faces[2].material == 2);
		CHECK(obj.faces[3].material == 1);
		CHECK(obj.faces[4].material == 3);
	}

	// Sin "" si todas las caras tienen material.
	const ObjData named = read_obj("v 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl X\nf 1 2 3\n");
	CHECK(named.materials.size() == 1 && named.materials[0] == "X");

	// usemtl sin nombre (o con solo un comentario) es un error.
	expect_obj_error(read_obj, "v 0 0 0\nusemtl\n", 2, "usemtl", __LINE__);
	expect_obj_error(read_obj, "usemtl   # nada\n", 1, "usemtl", __LINE__);
}

// Un pliegue de 90 grados entre dos materiales, sin normales en el fichero:
//   suelo: dos triángulos en y = 0 (normal +Y), uno al principio y otro al
//          final del fichero (la parte los junta);
//   pared: un triángulo en x = 0 (normal +X) que comparte la arista v1-v2.
// Con parse_obj, v1 y v2 promedian las dos normales; por partes, cada parte
// solo ve sus caras y sus normales son las de su plano.
static const char* k_fold_obj =
	"v 0 0 0\n"     // 1  (arista compartida)
	"v 0 0 1\n"     // 2  (arista compartida)
	"v 1 0 0\n"     // 3
	"v 0 1 0\n"     // 4
	"v 1 0 1\n"     // 5
	"usemtl suelo\n"
	"f 1 2 3\n"
	"usemtl pared\n"
	"f 1 4 2\n"
	"usemtl suelo\n"
	"f 2 5 3\n";

// 21) parse_obj_parts: partes en orden de primer uso, cada una con sus
//     vértices, índices desde 0 y normales calculadas solo con sus caras.
static void test_obj_parts()
{
	std::cout << "[21] parse_obj_parts\n";

	std::vector<luxel::ObjPart> parts;
	try { parts = luxel::parse_obj_parts(k_fold_obj); }
	catch (const std::exception& e) { std::cout << "  " << e.what() << "\n"; check(false, "parse_obj_parts sin errores", __LINE__); return; }

	CHECK(parts.size() == 2);
	if (parts.size() != 2) { return; }
	CHECK(parts[0].material == "suelo");
	CHECK(parts[1].material == "pared");

	const luxel::MeshData& floor = parts[0].mesh;
	const luxel::MeshData& wall = parts[1].mesh;
	CHECK(floor.indices.size() == 6);   // los dos triángulos del suelo juntos
	CHECK(floor.vertices.size() == 4);  // v1, v2, v3, v5: no los de la pared
	CHECK(wall.indices.size() == 3);
	CHECK(wall.vertices.size() == 3);   // v1, v4, v2

	// check_mesh: índices en rango (desde 0 en cada parte), normales de
	// longitud 1 y triángulos antihorarios respecto a su normal.
	const MeshStats sf = check_mesh(floor, __LINE__);
	const MeshStats sw = check_mesh(wall, __LINE__);
	CHECK(near(sf.area, 1.0, 1e-6));
	CHECK(near(sw.area, 0.5, 1e-6));

	// Normales: las de su plano, también en la arista compartida.
	bool floor_up = true;
	for (const auto& v : floor.vertices) {
		if (!near(v.normal[0], 0.0) || !near(v.normal[1], 1.0) || !near(v.normal[2], 0.0)) { floor_up = false; }
	}
	CHECK(floor_up);
	bool wall_x = true;
	for (const auto& v : wall.vertices) {
		if (!near(v.normal[0], 1.0) || !near(v.normal[1], 0.0) || !near(v.normal[2], 0.0)) { wall_x = false; }
	}
	CHECK(wall_x);

	// parse_obj sigue juntándolo todo: 5 vértices, 9 índices, y en la arista
	// compartida la normal es el promedio (diagonal entre +X y +Y).
	const luxel::MeshData all = luxel::parse_obj(k_fold_obj);
	CHECK(all.vertices.size() == 5);
	CHECK(all.indices.size() == 9);
	bool diagonal = false;
	for (const auto& v : all.vertices) {
		if (v.position[0] == 0.0f && v.position[1] == 0.0f && v.position[2] == 0.0f) {
			diagonal = near(v.normal[0], v.normal[1], 1e-5) && v.normal[0] > 0.1 && near(v.normal[2], 0.0);
		}
	}
	CHECK(diagonal);

	// Caras antes del primer usemtl: la parte "" va la primera.
	const std::vector<luxel::ObjPart> first =
		luxel::parse_obj_parts("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\nusemtl Z\nf 3 2 1\n");
	CHECK(first.size() == 2 && first[0].material.empty() && first[1].material == "Z");

	// Sin usemtl: una sola parte "", igual que parse_obj byte a byte.
	const std::string cube_text = cube_obj(false);
	const std::vector<luxel::ObjPart> cube = luxel::parse_obj_parts(cube_text);
	const luxel::MeshData cube_all = luxel::parse_obj(cube_text);
	CHECK(cube.size() == 1);
	if (cube.size() == 1) {
		CHECK(cube[0].material.empty());
		bool equal = cube[0].mesh.indices == cube_all.indices && cube[0].mesh.vertices.size() == cube_all.vertices.size();
		for (size_t i = 0; equal && i < cube_all.vertices.size(); ++i) {
			equal = std::memcmp(&cube[0].mesh.vertices[i], &cube_all.vertices[i], sizeof(luxel::Vertex3D)) == 0;
		}
		CHECK(equal);
	}

	// Sin caras: ninguna parte (tampoco por un usemtl suelto).
	CHECK(luxel::parse_obj_parts("").empty());
	CHECK(luxel::parse_obj_parts("v 0 0 0\nusemtl a\n").empty());

	// Los mismos errores que parse_obj, con su línea.
	expect_obj_error(luxel::parse_obj_parts, "v 0 0 0\nv 1 0 0\nusemtl a\nf 1 2 3\n", 4, "fuera de rango", __LINE__);
	expect_obj_error(luxel::parse_obj_parts, "v 0 0 0\nusemtl\n", 2, "usemtl", __LINE__);
}

// 22) Los OBJ de Quaternius (tests/assets, sin versionar; si faltan, se
//     salta): las partes que tiene cada uno, y entre todas las mismas caras
//     que parse_obj.
static std::optional<std::string> read_asset(const std::string& relative)
{
	std::ifstream file(std::string(LUXEL_TEST_ASSETS_DIR) + "/" + relative, std::ios::binary);
	if (!file) { return std::nullopt; }
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

static void test_obj_parts_quaternius()
{
	std::cout << "[22] parse_obj_parts: Quaternius\n";
	struct Case { const char* file; std::vector<std::string> materials; };
	const Case cases[] = {
		{ "MapleTree_1.obj", { "MapleTree_Bark", "MapleTree_Leaves" } },
		{ "Bush_Flowers.obj", { "Bush_Leaves", "Flowers" } },
		{ "Rock_1.obj", { "Rock" } },
		{ "Grass_Large.obj", { "None" } },
	};
	for (const Case& c : cases)
	{
		const std::optional<std::string> text =
			read_asset(std::string("Quaternius Ultimate Stylized Nature Pack/OBJ/") + c.file);
		if (!text) { std::cout << "  (no esta " << c.file << ": se salta)\n"; continue; }

		const std::vector<luxel::ObjPart> parts = luxel::parse_obj_parts(*text);
		std::vector<std::string> names;
		size_t indices = 0;
		bool in_range = true;
		for (const luxel::ObjPart& p : parts) {
			names.push_back(p.material);
			indices += p.mesh.indices.size();
			if (p.mesh.indices.empty() || p.mesh.indices.size() % 3 != 0) { in_range = false; }
			for (const uint32_t i : p.mesh.indices) {
				if (i >= p.mesh.vertices.size()) { in_range = false; break; }
			}
		}
		const bool same_names = names == c.materials;
		if (!same_names) { std::cout << "  " << c.file << ": materiales distintos de los esperados\n"; }
		CHECK(same_names);
		CHECK(in_range);
		CHECK(indices == luxel::parse_obj(*text).indices.size());
	}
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
	test_obj_read();
	test_obj_read_errors();
	test_obj_cube();
	test_obj_uv_and_fan();
	test_obj_dedup();
	test_obj_range_errors();
	test_obj_smooth_octahedron();
	test_obj_smooth_area_weighted();
	test_obj_smooth_mixed();
	test_obj_smooth_degenerate();
	test_obj_smooth_uv_seam();
	test_obj_smooth_tiny();
	test_make_quad();
	test_obj_read_materials();
	test_obj_parts();
	test_obj_parts_quaternius();

	if (g_failures == 0) {
		std::cout << "TODO OK\n";
		return 0;
	}
	std::cout << g_failures << " FALLOS\n";
	return 1;
}
