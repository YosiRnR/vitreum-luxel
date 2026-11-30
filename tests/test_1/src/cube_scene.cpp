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

	// Modelos OBJ (hito M4): a la izquierda, simétricos a la esfera, apoyados
	// en el suelo (su cara de arriba está en y = -1). Con 1,8 de lado más largo,
	// al girar no llegan al anillo.
	constexpr const char* k_model_files[] = { "suzanne.obj", "teapot.obj", "cow.obj" };
	constexpr float k_model_size = 1.8f;
	constexpr luxel::math::Vector3f k_model_position{ -2.2f, -1.0f, 0.0f };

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

	// Suelo: 64x64 sRGB con 2x2 baldosas de 32 px (claras y oscuras) y una
	// junta fina de 2 px en el borde de cada una: con detalle fino, la falta
	// de mipmaps se nota mucho a lo lejos (rayas que bailan al moverse).
	// El formato _SRGB hace que la GPU pase cada muestra a lineal.
	constexpr uint32_t k_tiles_size = 64;
	std::vector<std::byte> tiles(k_tiles_size * k_tiles_size * 4);
	for (uint32_t y = 0; y < k_tiles_size; ++y) {
		for (uint32_t x = 0; x < k_tiles_size; ++x) {
			const bool grout = (x % 32) < 2 || (y % 32) < 2;
			const bool light = ((x / 32) + (y / 32)) % 2 == 0;
			const auto value = std::byte{ static_cast<unsigned char>(grout ? 40 : light ? 205 : 110) };
			std::byte* pixel = &tiles[(y * k_tiles_size + x) * 4];
			pixel[0] = value; pixel[1] = value; pixel[2] = value; pixel[3] = std::byte{ 255 };
		}
	}
	luxel::TextureDescriptor tiles_desc{
		.width        = k_tiles_size,
		.height       = k_tiles_size,
		.format       = luxel::Format::R8G8B8A8_SRGB,
		.usage        = luxel::TextureUsage::Sampled,
		.mip_levels   = 1,
		.initial_data = tiles
	};
	m_tiles_flat = device.create_texture(tiles_desc);
	tiles_desc.mip_levels = luxel::k_full_mip_chain;   // 64x64 -> 7 niveles generados por la GPU
	m_tiles_mipped = device.create_texture(tiles_desc);

	// De cerca, Nearest (bordes nítidos); de lejos, lineal dentro de cada nivel
	// y entre niveles (trilineal).
	luxel::SamplerDescriptor floor_sampler{
		.mag_filter = luxel::SamplerFilter::Nearest,
		.min_filter = luxel::SamplerFilter::Linear,
		.mip_filter = luxel::SamplerFilter::Linear
	};
	m_floor_sampler = device.create_sampler(floor_sampler);
	floor_sampler.max_anisotropy = 16.0f;
	m_floor_sampler_aniso = device.create_sampler(floor_sampler);

	// El suelo mide 14 x 14 y la UV de cada cara va de 0 a 1: con 7
	// repeticiones de 2x2 baldosas salen baldosas de 1 x 1.
	auto floor_material = [&](luxel::Texture& texture, luxel::Sampler& sampler) {
		return m_r3d.create_material({
			.base_texture = &texture,
			.sampler      = &sampler,
			.uv_scale     = { 7.0f, 7.0f }
		});
	};
	m_floor_materials[static_cast<int>(FloorMode::NoMips)]          = floor_material(*m_tiles_flat, *m_floor_sampler);
	m_floor_materials[static_cast<int>(FloorMode::Mips)]            = floor_material(*m_tiles_mipped, *m_floor_sampler);
	m_floor_materials[static_cast<int>(FloorMode::MipsAnisotropic)] = floor_material(*m_tiles_mipped, *m_floor_sampler_aniso);
	m_center_material = m_r3d.create_material({ .base_color = { 0.90f, 0.90f, 0.92f, 1.0f } });
	m_sphere_material = m_r3d.create_material({ .base_color = { 0.95f, 0.95f, 0.95f, 1.0f } });
	m_sun_material    = m_r3d.create_material({ .type = luxel::MaterialType::Unlit, .base_color = { 1.0f, 0.85f, 0.4f, 1.0f } });
	for (int i = 0; i < k_ring_count; ++i) {
		m_ring_materials.push_back(m_r3d.create_material({ .base_color = ring_color(i) }));
	}

	// Modelos OBJ: si alguno falta o está roto, la escena sigue (el HUD lo dice).
	m_model_material = m_r3d.create_material({ .base_color = { 0.85f, 0.55f, 0.40f, 1.0f } });   // barro
	for (const char* file_name : k_model_files) {
		m_models.push_back(load_obj_model(device, file_name, k_model_size));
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
	if (keys.was_pressed(KeyCode::M)) {
		m_floor_mode = static_cast<FloorMode>((static_cast<int>(m_floor_mode) + 1) % 3);
	}
	if (keys.was_pressed(KeyCode::O) && !m_models.empty()) {
		m_model_index = (m_model_index + 1) % m_models.size();
	}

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
	             m_floor_materials[static_cast<int>(m_floor_mode)]);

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

	// El modelo OBJ elegido: fit lo deja centrado en X/Z, apoyado en y = 0 y de
	// k_model_size; luego gira sobre su eje vertical y se lleva a su sitio.
	const ObjModel* obj_model = m_models.empty() ? nullptr : &m_models[m_model_index];
	if (obj_model != nullptr && obj_model->mesh) {
		m_r3d.submit(*obj_model->mesh,
		             Matrix4x4::translate(k_model_position) * Matrix4x4::rotateY(m_spin) * obj_model->fit,
		             m_model_material);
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
		std::format("M: suelo {}", m_floor_mode == FloorMode::NoMips ? "SIN mipmaps"
		                         : m_floor_mode == FloorMode::Mips   ? "con mipmaps (trilineal)"
		                                                             : "con mipmaps + anisotropía x16"),
		std::format("Renderer3D: {} objetos, {} draws, {} cambios de pipeline, {} materiales",
		            m_r3d.last_object_count(), m_r3d.last_draw_count(), m_r3d.last_pipeline_bind_count(), m_r3d.material_count()),
		std::format("Cámara: ({:.2f}, {:.2f}, {:.2f})   guiñada {:.0f}º   cabeceo {:.0f}º",
		            pos.x, pos.y, pos.z, rot.y * k_rad_to_deg, rot.x * k_rad_to_deg),
		obj_model == nullptr ? std::string("O: sin modelos OBJ")
		: obj_model->mesh    ? std::format("O: modelo {}/{} {}: {} vértices, {} índices", m_model_index + 1, m_models.size(),
		                                   obj_model->file_name, obj_model->vertex_count, obj_model->index_count)
		                     : std::format("O: modelo {}/{} {}: ERROR {}", m_model_index + 1, m_models.size(),
		                                   obj_model->file_name, obj_model->error),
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
