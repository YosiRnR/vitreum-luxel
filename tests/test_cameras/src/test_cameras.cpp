// Pruebas de la convencion de ejes de luxel (hito R1c).
//
// Contrato que se fija aqui:
//   - Mundo (Camera2D):  +Y hacia arriba; angulo positivo = giro antihorario.
//   - NDC de luxel:      +Y hacia arriba (como D3D12, OpenGL y Metal). El backend
//                        de Vulkan lo cumple con un viewport de altura negativa.
//   - Pixeles:           (0,0) arriba a la izquierda, +Y hacia abajo.
//
// Solo usa la API publica (luxel/cameras.h y luxel/math): no necesita GPU.
// Lo que NO puede comprobar es el viewport negativo de Vulkan; eso se ve en
// test_1 (el quad sale derecho y gira en sentido antihorario).

#include <luxel/cameras.h>
#include <luxel/math/vectors.h>
#include <luxel/math/matrix4.h>
#include "fly_camera_controller.h"
#include "model_fit.h"
#include <algorithm>
#include <iostream>
#include <cmath>
#include <numbers>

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

	bool near(float a, float b, float eps = 1e-3f)
	{
		return std::fabs(a - b) <= eps;
	}

	bool near(const luxel::math::Vector2f& a, const luxel::math::Vector2f& b, float eps = 1e-3f)
	{
		return near(a.x, b.x, eps) && near(a.y, b.y, eps);
	}
}

#define CHECK(cond) check((cond), #cond, __LINE__)

using luxel::math::Vector2f;
using luxel::math::Vector4f;
using luxel::math::Matrix4x4;

// Camara de 8 x 4 unidades sobre una ventana de 800 x 400 pixeles:
// 100 pixeles por unidad, mundo de x en [-4, 4] e y en [-2, 2].
constexpr float k_world_w = 8.0f;
constexpr float k_world_h = 4.0f;
const Vector2f k_viewport{ 800.0f, 400.0f };

// 1. Las esquinas del mundo caen en las esquinas de la ventana que tocan.
static void test_world_corners_to_screen()
{
	std::cout << "[1] world_to_screen: esquinas y centro\n";
	luxel::Camera2D camera{ k_world_w, k_world_h };

	CHECK(near(camera.world_to_screen({ -4.0f,  2.0f }, k_viewport), Vector2f{   0.0f,   0.0f }));  // arriba izquierda
	CHECK(near(camera.world_to_screen({  4.0f,  2.0f }, k_viewport), Vector2f{ 800.0f,   0.0f }));  // arriba derecha
	CHECK(near(camera.world_to_screen({ -4.0f, -2.0f }, k_viewport), Vector2f{   0.0f, 400.0f }));  // abajo izquierda
	CHECK(near(camera.world_to_screen({  4.0f, -2.0f }, k_viewport), Vector2f{ 800.0f, 400.0f }));  // abajo derecha
	CHECK(near(camera.world_to_screen({  0.0f,  0.0f }, k_viewport), Vector2f{ 400.0f, 200.0f }));  // centro
}

// 2. Subir en el mundo (+Y) es subir en pantalla (pixel Y mas pequeno).
static void test_world_up_is_screen_up()
{
	std::cout << "[2] +Y del mundo va hacia arriba en pantalla\n";
	luxel::Camera2D camera{ k_world_w, k_world_h };

	const Vector2f below = camera.world_to_screen({ 0.0f, -1.0f }, k_viewport);
	const Vector2f above = camera.world_to_screen({ 0.0f,  1.0f }, k_viewport);
	CHECK(above.y < below.y);
	CHECK(near(above.y, 100.0f));
	CHECK(near(below.y, 300.0f));
}

// 3. Un clic en una esquina de la ventana da la esquina del mundo que se ve ahi.
static void test_screen_corners_to_world()
{
	std::cout << "[3] screen_to_world: esquinas y centro\n";
	luxel::Camera2D camera{ k_world_w, k_world_h };

	CHECK(near(camera.screen_to_world({   0.0f,   0.0f }, k_viewport), Vector2f{ -4.0f,  2.0f }));
	CHECK(near(camera.screen_to_world({ 800.0f, 400.0f }, k_viewport), Vector2f{  4.0f, -2.0f }));
	CHECK(near(camera.screen_to_world({ 400.0f, 200.0f }, k_viewport), Vector2f{  0.0f,  0.0f }));
	CHECK(near(camera.screen_to_world({ 400.0f, 100.0f }, k_viewport), Vector2f{  0.0f,  1.0f }));
}

// 4. La camara movida: el punto al que mira queda en el centro de la ventana.
static void test_camera_position()
{
	std::cout << "[4] la posicion de la camara queda en el centro\n";
	luxel::Camera2D camera{ k_world_w, k_world_h };
	camera.set_position({ 10.0f, 5.0f });

	CHECK(near(camera.world_to_screen({ 10.0f, 5.0f }, k_viewport), Vector2f{ 400.0f, 200.0f }));
	CHECK(near(camera.world_to_screen({ 10.0f, 6.0f }, k_viewport), Vector2f{ 400.0f, 100.0f }));  // 1 unidad mas arriba
	CHECK(near(camera.screen_to_world({   0.0f, 0.0f }, k_viewport), Vector2f{  6.0f, 7.0f }));
}

// 5. Zoom 2: cada unidad del mundo ocupa el doble de pixeles.
static void test_camera_zoom()
{
	std::cout << "[5] zoom 2 duplica los pixeles por unidad\n";
	luxel::Camera2D camera{ k_world_w, k_world_h };
	camera.set_zoom(2.0f);

	CHECK(near(camera.world_to_screen({ 1.0f, 0.0f }, k_viewport), Vector2f{ 600.0f, 200.0f }));
	CHECK(near(camera.world_to_screen({ 0.0f, 1.0f }, k_viewport), Vector2f{ 400.0f,   0.0f }));
}

// 6. Ida y vuelta: screen_to_world(world_to_screen(p)) == p con la camara
//    movida, girada y con zoom.
static void test_round_trip()
{
	std::cout << "[6] ida y vuelta mundo -> pantalla -> mundo\n";
	luxel::Camera2D camera{ k_world_w, k_world_h };
	camera.set_position({ -3.0f, 1.5f });
	camera.set_rotation(0.7f);
	camera.set_zoom(1.5f);

	const Vector2f points[] = { { 0.0f, 0.0f }, { -3.0f, 1.5f }, { 2.5f, -1.25f }, { -7.0f, 4.0f } };
	for (const auto& p : points) {
		const Vector2f screen = camera.world_to_screen(p, k_viewport);
		CHECK(near(camera.screen_to_world(screen, k_viewport), p));
	}
}

// 7. rotateZ con angulo positivo gira en sentido antihorario:
//    el eje +X pasa a +Y y el eje +Y pasa a -X.
static void test_rotate_z_counter_clockwise()
{
	std::cout << "[7] rotateZ positivo gira en sentido antihorario\n";
	const Matrix4x4 r = Matrix4x4::rotateZ(std::numbers::pi_v<float> * 0.5f);

	const Vector4f x = r * Vector4f{ 1.0f, 0.0f, 0.0f, 1.0f };
	const Vector4f y = r * Vector4f{ 0.0f, 1.0f, 0.0f, 1.0f };
	CHECK(near(x.x, 0.0f) && near(x.y,  1.0f));
	CHECK(near(y.x, -1.0f) && near(y.y, 0.0f));
}

// ---------------------------------------------------------------------------
// R5c: Camera3D y FlyCameraController.
//
// Contrato (mano derecha, como perspective):
//   - Sin girar, la camara mira hacia -Z con +Y arriba y +X a la derecha.
//   - Guinada (rotation.y) positiva = girar a la izquierda (antihorario visto
//     desde +Y, como rotateY). Cabeceo (rotation.x) positivo = mirar arriba.
//   - La guinada gira alrededor del eje Y del MUNDO y el cabeceo alrededor del
//     eje X de la CAMARA ya girada: el horizonte nunca se inclina.
// ---------------------------------------------------------------------------

using luxel::math::Vector3f;

namespace
{
	constexpr float k_pi = std::numbers::pi_v<float>;

	// Punto del mundo -> NDC (tras dividir por w). z en [0, 1] si esta entre near y far.
	Vector3f project(const luxel::Camera3D& camera, const Vector3f& p)
	{
		const Vector4f clip = camera.view_proj_matrix() * Vector4f{ p.x, p.y, p.z, 1.0f };
		return { clip.x / clip.w, clip.y / clip.w, clip.z / clip.w };
	}

	bool is_centered(const Vector3f& ndc)
	{
		return near(ndc.x, 0.0f) && near(ndc.y, 0.0f) && ndc.z > 0.0f && ndc.z < 1.0f;
	}

	// Direcciones de una camara con esa guinada y ese cabeceo, calculadas a mano
	// (sin matrices) para no comprobar el codigo con el mismo codigo.
	Vector3f expected_forward(float yaw, float pitch)
	{
		return { -std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch) };
	}

	Vector3f expected_right(float yaw)
	{
		return { std::cos(yaw), 0.0f, -std::sin(yaw) };
	}

	luxel::Camera3D make_camera3d()
	{
		return luxel::Camera3D{ 60.0f, 800.0f, 600.0f, 0.1f, 100.0f };
	}
}

// 8. Sin girar: mira a -Z; +X a la derecha y +Y arriba en pantalla.
static void test_camera3d_default_axes()
{
	std::cout << "[8] Camera3D sin girar: mira a -Z, +X derecha, +Y arriba\n";
	luxel::Camera3D camera = make_camera3d();
	camera.set_position({ 0.0f, 0.0f, 0.0f });

	CHECK(is_centered(project(camera, { 0.0f, 0.0f, -5.0f })));
	CHECK(project(camera, { 1.0f, 0.0f, -5.0f }).x > 0.0f);
	CHECK(project(camera, { 0.0f, 1.0f, -5.0f }).y > 0.0f);
	// Detras de la camara: w negativo (no se dibuja).
	const Vector4f behind = camera.view_proj_matrix() * Vector4f{ 0.0f, 0.0f, 5.0f, 1.0f };
	CHECK(behind.w < 0.0f);
}

// 9. Guinada y cabeceo por separado.
static void test_camera3d_yaw_and_pitch()
{
	std::cout << "[9] Camera3D: guinada positiva = izquierda, cabeceo positivo = arriba\n";
	luxel::Camera3D camera = make_camera3d();
	camera.set_position({ 0.0f, 0.0f, 0.0f });

	camera.set_rotation({ 0.0f, k_pi * 0.5f, 0.0f });  // 90 grados a la izquierda
	CHECK(is_centered(project(camera, { -5.0f, 0.0f, 0.0f })));
	CHECK(project(camera, { -5.0f, 0.0f, -1.0f }).x > 0.0f);  // lo que estaba delante queda a la derecha

	camera.set_rotation({ k_pi * 0.25f, 0.0f, 0.0f }); // 45 grados arriba
	CHECK(is_centered(project(camera, { 0.0f, 5.0f, -5.0f })));
}

// 10. Las dos a la vez (el fallo del orden de las rotaciones): girar y luego
//     mirar arriba no debe inclinar el horizonte.
static void test_camera3d_yaw_then_pitch()
{
	std::cout << "[10] Camera3D: guinada + cabeceo sin alabeo\n";
	luxel::Camera3D camera = make_camera3d();
	const Vector3f eye{ 2.0f, 1.0f, 3.0f };
	camera.set_position(eye);

	const float rotations[][2] = { { k_pi * 0.5f, k_pi * 0.25f }, { 0.7f, -0.4f }, { -2.5f, 1.2f }, { 3.0f, 0.3f } };
	for (const auto& r : rotations) {
		const float yaw = r[0];
		const float pitch = r[1];
		camera.set_rotation({ pitch, yaw, 0.0f });

		// Lo que tiene delante sale en el centro...
		CHECK(is_centered(project(camera, eye + expected_forward(yaw, pitch) * 5.0f)));
		// ...lo que tiene a su derecha (horizontal) sale a la derecha, a la
		// altura del centro: si la camara alabease, y no seria 0.
		const Vector3f right_point = eye + expected_forward(yaw, pitch) * 5.0f + expected_right(yaw);
		const Vector3f ndc = project(camera, right_point);
		CHECK(ndc.x > 0.0f);
		CHECK(near(ndc.y, 0.0f));
	}
}

// 11. El controlador se mueve hacia donde mira la camara (en horizontal).
static void test_fly_controller_moves_where_it_looks()
{
	std::cout << "[11] FlyCameraController: adelante y derecha segun la guinada\n";
	luxel::Camera3D camera = make_camera3d();
	FlyCameraController controller{ camera, 1.0f }; // 1 unidad por segundo

	for (float yaw : { 0.0f, k_pi * 0.5f, 0.7f, -2.5f }) {
		camera.set_position({ 0.0f, 0.0f, 0.0f });
		camera.set_rotation({ 0.3f, yaw, 0.0f }); // con cabeceo: el avance sigue siendo horizontal

		controller.move_forward(2.0f);
		const Vector3f f = camera.position();
		CHECK(near(f.x, -2.0f * std::sin(yaw)) && near(f.y, 0.0f) && near(f.z, -2.0f * std::cos(yaw)));

		camera.set_position({ 0.0f, 0.0f, 0.0f });
		controller.move_right(1.0f);
		const Vector3f r = camera.position();
		CHECK(near(r.x, std::cos(yaw)) && near(r.y, 0.0f) && near(r.z, -std::sin(yaw)));
	}
}

// 12. rotate suma a la guinada y al cabeceo, con el cabeceo limitado.
static void test_fly_controller_rotate()
{
	std::cout << "[12] FlyCameraController::rotate y limite del cabeceo\n";
	luxel::Camera3D camera = make_camera3d();
	FlyCameraController controller{ camera };
	camera.set_rotation({ 0.1f, 0.2f, 0.0f });

	controller.rotate(0.5f, 0.25f);
	CHECK(near(camera.rotation().y, 0.7f));
	CHECK(near(camera.rotation().x, 0.35f));
	CHECK(near(camera.rotation().z, 0.0f));

	controller.rotate(0.0f, 10.0f);
	CHECK(near(camera.rotation().x, FlyCameraController::k_max_pitch));
	controller.rotate(0.0f, -20.0f);
	CHECK(near(camera.rotation().x, -FlyCameraController::k_max_pitch));
	CHECK(near(camera.rotation().y, 0.7f)); // el cabeceo no toca la guinada
}

// 13. El alabeo (rotation.z) gira la imagen alrededor de la direccion en la
//     que se mira: NO cambia lo que queda en el centro. Positivo = la camara
//     gira en sentido antihorario visto desde detras (su "arriba" se inclina a
//     su izquierda), asi que el mundo se ve girar en sentido horario.
static void test_camera3d_roll()
{
	std::cout << "[13] Camera3D: el alabeo no cambia hacia donde se mira\n";
	luxel::Camera3D camera = make_camera3d();
	const Vector3f eye{ 2.0f, 1.0f, 3.0f };
	camera.set_position(eye);

	const float yaw = 0.7f;
	const float pitch = -0.4f;
	const float roll = 0.5f;
	camera.set_rotation({ pitch, yaw, roll });

	const Vector3f ahead = eye + expected_forward(yaw, pitch) * 5.0f;
	CHECK(is_centered(project(camera, ahead)));

	// Con alabeo positivo, un punto a la derecha (horizontal) de lo que se
	// mira sube en pantalla: el horizonte gira en sentido horario en la imagen.
	const Vector3f ndc = project(camera, ahead + expected_right(yaw));
	CHECK(ndc.x > 0.0f);
	CHECK(ndc.y < 0.0f);
}

// 14. R5e: Transposed() y la matriz de normales.
//     Con una escala no uniforme, transformar la normal con la propia matriz
//     del modelo la deja torcida (ya no es perpendicular a la superficie); con
//     la inversa traspuesta sigue siendo perpendicular.
static void test_transposed_and_normal_matrix()
{
	std::cout << "[14] Transposed() y matriz de normales (inversa traspuesta)\n";

	// Elementos distintos para ver que cada uno acaba en su sitio:
	// (fila i, columna j) vale 10 * i + j, guardado column-major.
	Matrix4x4 a;
	for (int col = 0; col < 4; ++col) {
		for (int row = 0; row < 4; ++row) {
			a.m[col * 4 + row] = static_cast<float>(10 * row + col);
		}
	}
	const Matrix4x4 t = a.Transposed();
	bool all_swapped = true;
	for (int col = 0; col < 4; ++col) {
		for (int row = 0; row < 4; ++row) {
			all_swapped = all_swapped && t.m[col * 4 + row] == static_cast<float>(10 * col + row);
		}
	}
	CHECK(all_swapped);
	CHECK(a.Transposed().Transposed().m == a.m);

	// Plano inclinado 45 grados: tangente (1, 1, 0) y normal (1, -1, 0).
	// El modelo lo estira x3 en X y luego lo gira.
	const Matrix4x4 model = Matrix4x4::rotateY(0.7f) * Matrix4x4::scale({ 3.0f, 1.0f, 1.0f });
	const Vector4f tangent = model * Vector4f{ 1.0f, 1.0f, 0.0f, 0.0f };   // w = 0: dirección
	const Vector4f normal  = Vector4f{ 1.0f, -1.0f, 0.0f, 0.0f };

	const Vector4f wrong = model * normal;
	const Vector4f right = model.Inverted().Transposed() * normal;
	auto dot3 = [](const Vector4f& u, const Vector4f& v) { return u.x * v.x + u.y * v.y + u.z * v.z; };
	CHECK(!near(dot3(wrong, tangent), 0.0f));   // con el modelo: torcida
	CHECK(near(dot3(right, tangent), 0.0f));    // con la inversa traspuesta: perpendicular

	// Si el modelo solo gira, la inversa traspuesta es el propio modelo.
	const Matrix4x4 rotation = Matrix4x4::rotateY(0.7f) * Matrix4x4::rotateX(-0.3f);
	const Matrix4x4 normal_matrix = rotation.Inverted().Transposed();
	bool same = true;
	for (int i = 0; i < 16; ++i) {
		same = same && near(normal_matrix.m[i], rotation.m[i]);
	}
	CHECK(same);
}

// 15. Hito M4: fit_model (tests/test_1/src/model_fit.cpp). Se aplica la
//     matriz a las posiciones y se mira la caja resultante.

struct Box { float min[3]; float max[3]; };

static Box transformed_box(const luxel::MeshData& data, const luxel::math::Matrix4x4& m)
{
	Box box{ { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } };
	for (const auto& v : data.vertices) {
		const luxel::math::Vector4f p = m * luxel::math::Vector4f{ v.position[0], v.position[1], v.position[2], 1.0f };
		const float c[3] = { p.x, p.y, p.z };
		for (int i = 0; i < 3; ++i) {
			box.min[i] = std::min(box.min[i], c[i]);
			box.max[i] = std::max(box.max[i], c[i]);
		}
	}
	return box;
}

static luxel::MeshData box_corners(float x0, float x1, float y0, float y1, float z0, float z1)
{
	luxel::MeshData data;
	for (float x : { x0, x1 }) {
		for (float y : { y0, y1 }) {
			for (float z : { z0, z1 }) {
				data.vertices.push_back({ { x, y, z }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f } });
			}
		}
	}
	return data;
}

static void test_fit_model()
{
	std::cout << "[15] fit_model\n";

	// Como Suzanne: descentrada y lejos del origen. Lado más largo = 3 (X),
	// así que con size = 2 la escala es 2/3 en los TRES ejes.
	const Box a = transformed_box(box_corners(-4.0f, -1.0f, 0.5f, 2.5f, 3.0f, 5.0f),
	                              fit_model(box_corners(-4.0f, -1.0f, 0.5f, 2.5f, 3.0f, 5.0f), 2.0f));
	CHECK(near(a.min[0], -1.0f) && near(a.max[0], 1.0f));                 // centrada en X, mide 2
	CHECK(near(a.min[1], 0.0f) && near(a.max[1], 2.0f * 2.0f / 3.0f));   // apoyada en 0, 2 x 2/3
	CHECK(near(a.min[2], -2.0f / 3.0f) && near(a.max[2], 2.0f / 3.0f));  // centrada en Z, 2 x 2/3

	// El lado más largo puede ser el Y (alto y estrecho).
	const luxel::MeshData tall = box_corners(10.0f, 11.0f, -3.0f, 5.0f, -1.0f, 1.0f);
	const Box b = transformed_box(tall, fit_model(tall, 4.0f));
	CHECK(near(b.min[1], 0.0f) && near(b.max[1], 4.0f));
	CHECK(near(b.min[0], -0.25f) && near(b.max[0], 0.25f));
	CHECK(near(b.min[2], -0.5f) && near(b.max[2], 0.5f));

	// Un solo punto: no escala (ni NaN), solo lo lleva al origen.
	luxel::MeshData point;
	point.vertices.push_back({ { 3.0f, 4.0f, 5.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f } });
	const Box c = transformed_box(point, fit_model(point, 2.0f));
	CHECK(near(c.min[0], 0.0f) && near(c.min[1], 0.0f) && near(c.min[2], 0.0f));

	// Sin vértices: la identidad.
	const luxel::math::Vector4f p = fit_model(luxel::MeshData{}, 2.0f) * luxel::math::Vector4f{ 1.0f, 2.0f, 3.0f, 1.0f };
	CHECK(near(p.x, 1.0f) && near(p.y, 2.0f) && near(p.z, 3.0f) && near(p.w, 1.0f));
}

int main()
{
	test_world_corners_to_screen();
	test_world_up_is_screen_up();
	test_screen_corners_to_world();
	test_camera_position();
	test_camera_zoom();
	test_round_trip();
	test_rotate_z_counter_clockwise();
	test_camera3d_default_axes();
	test_camera3d_yaw_and_pitch();
	test_camera3d_yaw_then_pitch();
	test_fly_controller_moves_where_it_looks();
	test_fly_controller_rotate();
	test_camera3d_roll();
	test_transposed_and_normal_matrix();
	test_fit_model();

	std::cout << (g_failures == 0 ? "\nTODO OK\n" : "\nHAY FALLOS\n");
	return g_failures == 0 ? 0 : 1;
}
