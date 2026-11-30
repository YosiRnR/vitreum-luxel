#include "cube_scene.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>
#include <string>

namespace
{
	constexpr luxel::Format k_depth_format = luxel::Format::D32_Float;   // D24S8 no existe en AMD

	constexpr float k_turn_speed = 1.5f;   // radianes por segundo con las flechas

	// Anillo de objetos alrededor del centro.
	constexpr int   k_ring_count  = 10;
	constexpr float k_ring_radius = 4.0f;

	std::u8string to_u8(const std::string& s)
	{
		return { reinterpret_cast<const char8_t*>(s.data()), s.size() };
	}

	// Colores del anillo, en sRGB (elegidos a ojo): create_material los pasa a lineal.
	luxel::math::Vector4f ring_color(int i)
	{
		constexpr luxel::math::Vector4f k_colors[] = {
			{ 0.90f, 0.20f, 0.20f, 1.0f }, { 0.95f, 0.55f, 0.15f, 1.0f },
			{ 0.95f, 0.80f, 0.15f, 1.0f }, { 0.45f, 0.80f, 0.20f, 1.0f },
			{ 0.15f, 0.75f, 0.45f, 1.0f }, { 0.15f, 0.80f, 0.85f, 1.0f },
			{ 0.20f, 0.45f, 0.90f, 1.0f }, { 0.45f, 0.30f, 0.90f, 1.0f },
			{ 0.85f, 0.30f, 0.85f, 1.0f }, { 0.90f, 0.35f, 0.55f, 1.0f },
		};
		return k_colors[i % std::size(k_colors)];
	}
}

CubeScene::CubeScene(luxel::Device& device, luxel::Format color_format)
	: m_device(device)
	, m_r3d(device, color_format, k_depth_format)
	, m_cube(device, luxel::make_cube())
	, m_sphere(device, luxel::make_sphere(0.5f, 24, 48))
	, m_camera(60.0f, 16.0f, 9.0f, 0.1f, 100.0f)   // el aspecto se corrige en cada frame
	, m_controller(m_camera, 3.0f)
{
	// Algo por encima y atrás, mirando un poco hacia abajo.
	m_camera.set_position({ 0.0f, 2.0f, 7.0f });
	m_camera.set_rotation({ -0.25f, 0.0f, 0.0f });

	// Suelo: un tablero 2x2 (claro / oscuro) en sRGB, repetido con uv_scale y
	// muestreado con Nearest para que las baldosas tengan los bordes nítidos.
	// El formato _SRGB hace que la GPU pase cada muestra a lineal (el PS no
	// necesita pow).
	constexpr std::byte light{ 200 };
	constexpr std::byte dark{ 90 };
	constexpr std::byte opaque{ 255 };
	const std::array<std::byte, 16> tiles{
		light, light, light, opaque,   dark, dark, dark, opaque,
		dark, dark, dark, opaque,      light, light, light, opaque,
	};
	m_tiles = device.create_texture({
		.width        = 2,
		.height       = 2,
		.format       = luxel::Format::R8G8B8A8_SRGB,
		.usage        = luxel::TextureUsage::Sampled,
		.mip_levels   = 1,
		.initial_data = tiles
	});
	m_nearest = device.create_sampler({
		.mag_filter = luxel::SamplerFilter::Nearest,
		.min_filter = luxel::SamplerFilter::Nearest
	});
	// El suelo mide 14 x 14 y la UV de cada cara va de 0 a 1: con 7
	// repeticiones de un tablero de 2x2 salen baldosas de 1 x 1.
	m_floor_material = m_r3d.create_material({
		.base_color   = { 1.0f, 1.0f, 1.0f, 1.0f },
		.base_texture = m_tiles.get(),
		.sampler      = m_nearest.get(),
		.uv_scale     = { 7.0f, 7.0f }
	});
	m_center_material = m_r3d.create_material({ .base_color = { 0.90f, 0.90f, 0.92f, 1.0f } });
	m_sphere_material = m_r3d.create_material({ .base_color = { 0.95f, 0.95f, 0.95f, 1.0f } });
	m_sun_material    = m_r3d.create_material({ .type = luxel::MaterialType::Unlit, .base_color = { 1.0f, 0.85f, 0.4f, 1.0f } });
	for (int i = 0; i < k_ring_count; ++i) {
		m_ring_materials.push_back(m_r3d.create_material({ .base_color = ring_color(i) }));
	}
}

void CubeScene::update(float dt, const KeyboardState& keys)
{
	using vitreum::KeyCode;

	if (keys.is_down(KeyCode::W)) { m_controller.move_forward(dt); }
	if (keys.is_down(KeyCode::S)) { m_controller.move_backward(dt); }
	if (keys.is_down(KeyCode::D)) { m_controller.move_right(dt); }
	if (keys.is_down(KeyCode::A)) { m_controller.move_left(dt); }
	if (keys.is_down(KeyCode::E)) { m_controller.move_up(dt); }
	if (keys.is_down(KeyCode::Q)) { m_controller.move_down(dt); }

	// Guiñada positiva = izquierda; cabeceo positivo = arriba (contrato de R5c).
	float yaw = 0.0f;
	float pitch = 0.0f;
	if (keys.is_down(KeyCode::LeftArrow))  { yaw   += k_turn_speed * dt; }
	if (keys.is_down(KeyCode::RightArrow)) { yaw   -= k_turn_speed * dt; }
	if (keys.is_down(KeyCode::UpArrow))    { pitch += k_turn_speed * dt; }
	if (keys.is_down(KeyCode::DownArrow))  { pitch -= k_turn_speed * dt; }
	m_controller.rotate(yaw, pitch);

	if (keys.was_pressed(KeyCode::P)) { m_paused = !m_paused; }
	if (keys.was_pressed(KeyCode::N)) { m_stretched = !m_stretched; }
	if (keys.was_pressed(KeyCode::L)) { m_light_spins = !m_light_spins; }

	if (!m_paused) {
		m_spin += 0.6f * dt;
	}
	if (m_light_spins) {
		m_light_angle += 1.0f * dt;
	}
}

void CubeScene::ensure_depth(luxel::Size2D extent)
{
	if (m_depth && m_depth_size.width == extent.width && m_depth_size.height == extent.height) {
		return;
	}
	// Al reasignar el Ref, la textura vieja no se destruye ya: el frame
	// anterior puede seguir usándola en la GPU (destrucción diferida).
	m_depth = m_device.create_texture({
		.width  = extent.width,
		.height = extent.height,
		.format = k_depth_format,
		.usage  = luxel::TextureUsage::DepthAttachment
	});
	m_depth_size = extent;
}

void CubeScene::render(luxel::Frame& frame, luxel::Size2D extent, luxel::Renderer2D& r2d, const luxel::BitmapFont* font)
{
	using luxel::math::Matrix4x4;
	using luxel::math::Vector3f;
	using luxel::math::Vector4f;

	ensure_depth(extent);
	const float width  = static_cast<float>(extent.width);
	const float height = static_cast<float>(extent.height);
	m_camera.set_viewport_size(width, height);

	auto& commands = frame.commands();

	// --- Pasada 1: la escena 3D, con profundidad ---
	commands.begin_rendering({ .clear = { 0.08f, 0.09f, 0.12f, 1.0f }, .depth = m_depth.get() });

	// Luz: de arriba, algo a la derecha y por delante; con L gira alrededor de Y.
	const Vector4f light = Matrix4x4::rotateY(m_light_angle) * Vector4f{ 0.5f, 1.0f, 0.7f, 0.0f };
	m_r3d.begin(frame, m_camera.view_proj_matrix(), {
		.direction = { light.x, light.y, light.z },
		.color     = { 1.0f, 0.95f, 0.85f },     // blanco algo cálido
		.ambient   = { 0.12f, 0.13f, 0.16f }
	});

	// El "sol": una esfera Unlit en la dirección de la luz (lejos, por encima
	// de todo). Sin luz no tiene cara en sombra: se ve como un disco plano.
	// Se envía PRIMERO a propósito: end() la ordena detrás de los Lit.
	const float light_length = std::sqrt(light.x * light.x + light.y * light.y + light.z * light.z);
	const Vector3f sun_position{ light.x * 12.0f / light_length, light.y * 12.0f / light_length, light.z * 12.0f / light_length };
	m_r3d.submit(m_sphere, Matrix4x4::translate(sun_position) * Matrix4x4::scale({ 1.2f, 1.2f, 1.2f }), m_sun_material);

	// Suelo: un cubo aplastado. La escala va a la derecha (se aplica primero).
	m_r3d.submit(m_cube, Matrix4x4::translate({ 0.0f, -1.1f, 0.0f }) * Matrix4x4::scale({ 14.0f, 0.2f, 14.0f }),
	             m_floor_material);

	// El cubo del centro, girando; con N, estirado antes en X.
	Matrix4x4 model = Matrix4x4::rotateY(m_spin) * Matrix4x4::rotateX(m_spin * 0.6f);
	if (m_stretched) {
		model = model * Matrix4x4::scale({ 2.0f, 1.0f, 1.0f });
	}
	m_r3d.submit(m_cube, model, m_center_material);

	// Una esfera grande a la derecha: aquí las normales sí cambian dentro de
	// cada triángulo (se interpolan entre vértices).
	m_r3d.submit(m_sphere, Matrix4x4::translate({ 2.2f, 0.0f, 0.0f }) * Matrix4x4::scale({ 1.6f, 1.6f, 1.6f }),
	             m_sphere_material);

	// El anillo: cubos y esferas alternos, girando despacio alrededor del centro.
	for (int i = 0; i < k_ring_count; ++i)
	{
		const float angle = m_spin * 0.3f + 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / k_ring_count;
		const Vector3f where{ k_ring_radius * std::cos(angle), -0.5f, k_ring_radius * std::sin(angle) };
		const Matrix4x4 ring_model = Matrix4x4::translate(where) * Matrix4x4::rotateY(-angle) * Matrix4x4::scale({ 0.8f, 0.8f, 0.8f });
		m_r3d.submit(i % 2 == 0 ? m_cube : m_sphere, ring_model, m_ring_materials[i]);
	}

	m_r3d.end();
	commands.end_rendering();

	// --- Pasada 2: el HUD, cargando lo que dibujó la pasada 1 ---
	if (font == nullptr) {
		return;
	}
	commands.begin_rendering({ .clear = {}, .color_load = luxel::LoadOp::Load });
	r2d.begin_ui(frame, width, height);

	constexpr float k_rad_to_deg = 180.0f / std::numbers::pi_v<float>;
	const auto& pos = m_camera.position();
	const auto& rot = m_camera.rotation();
	const std::string lines[] = {
		"WASD: moverse   E/Q: subir/bajar   flechas: girar",
		std::format("P: {} el giro   N: estirar en X ({})   L: girar la luz ({})",
		            m_paused ? "reanudar" : "pausar", m_stretched ? "sí" : "no", m_light_spins ? "sí" : "no"),
		std::format("Renderer3D: {} objetos, {} draws, {} cambios de pipeline, {} materiales",
		            m_r3d.last_object_count(), m_r3d.last_draw_count(), m_r3d.last_pipeline_bind_count(), m_r3d.material_count()),
		std::format("Cámara: ({:.2f}, {:.2f}, {:.2f})   guiñada {:.0f}º   cabeceo {:.0f}º",
		            pos.x, pos.y, pos.z, rot.y * k_rad_to_deg, rot.x * k_rad_to_deg),
	};
	constexpr float k_size = 22.0f;
	float y = 12.0f;
	for (const auto& line : lines)
	{
		const auto text = to_u8(line);
		r2d.draw_text(*font, text, { 13.0f, y + 1.0f }, k_size, { 0.0f, 0.0f, 0.0f, 0.8f }, 0);   // sombra
		r2d.draw_text(*font, text, { 12.0f, y }, k_size, {}, 1);
		y += k_size * 1.3f;
	}

	r2d.end();
	commands.end_rendering();
}
