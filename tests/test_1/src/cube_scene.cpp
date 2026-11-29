#include "cube_scene.h"
#include "cube_mesh.h"
#include "cube_vs_spv.h"   // generadas al compilar por luxel_embed_shaders (tests/test_1/shaders)
#include "cube_ps_spv.h"
#include <format>
#include <numbers>
#include <span>
#include <string>
#include <cstddef>

namespace
{
	// Datos del cubo para este frame (R5e). Ya no caben en los 128 bytes de push
	// constants (dos matrices = 128), así que van en la memoria temporal del
	// frame (Frame::allocate) y las push constants solo dicen dónde están.
	// Debe coincidir con las lecturas de cube_vs.hlsl y cube_ps.hlsl (offsets).
	struct CubeFrameData
	{
		std::array<float, 16> mvp;            //   0: proyección * vista * modelo (column-major)
		std::array<float, 16> normal_matrix;  //  64: lleva las normales al mundo (la 3x3 de arriba a la izquierda)
		std::array<float, 4>  light_dir;      // 128: HACIA la luz, en el mundo, normalizada (w sin usar)
		std::array<float, 4>  light_color;    // 144: rgb lineal (a sin usar)
		std::array<float, 4>  ambient;        // 160: rgb lineal (a sin usar)
	};
	static_assert(sizeof(CubeFrameData) == 176);

	// Debe coincidir con PushConstants de cube_vs.hlsl y cube_ps.hlsl.
	struct CubePushConstants
	{
		uint32_t frame_data_slot;     // hueco bindless del buffer de CubeFrameData
		uint32_t frame_data_offset;   // byte donde empieza dentro de ese buffer
		uint32_t vertices_slot;       // hueco bindless del buffer de CubeVertex
	};
	static_assert(sizeof(CubePushConstants) == 12);

	constexpr luxel::Format k_depth_format = luxel::Format::D32_Float;   // D24S8 no existe en AMD

	constexpr luxel::CullMode k_cull_modes[] = { luxel::CullMode::Back, luxel::CullMode::Front, luxel::CullMode::None };
	constexpr const char* k_cull_names[] = { "Back (se quitan las de atrás)", "Front (se quitan las de delante)", "None" };

	constexpr float k_turn_speed = 1.5f;   // radianes por segundo con las flechas

	std::u8string to_u8(const std::string& s)
	{
		return { reinterpret_cast<const char8_t*>(s.data()), s.size() };
	}
}

CubeScene::CubeScene(luxel::Device& device, luxel::Format color_format)
	: m_device(device)
	, m_camera(60.0f, 16.0f, 9.0f, 0.1f, 100.0f)   // el aspecto se corrige en cada frame
	, m_controller(m_camera, 3.0f)
{
	for (size_t i = 0; i < m_pipelines.size(); ++i)
	{
		m_pipelines[i] = device.create_graphics_pipeline({
			.vs_byte_code  = cube_vs_spv,
			.ps_byte_code  = cube_ps_spv,
			.format        = color_format,
			.cull_mode     = k_cull_modes[i],
			.depth_format  = k_depth_format,
			.depth_test    = true,
			.depth_write   = true,
			.depth_compare = luxel::CompareOp::Less
		});
	}

	const auto vertices = cube_vertices();
	const auto indices  = cube_indices();
	m_vertices    = device.create_buffer(luxel::BufferDescriptor::from_data(vertices, luxel::BufferUsage::Storage));
	m_indices     = device.create_buffer(luxel::BufferDescriptor::from_data(indices, luxel::BufferUsage::Index));
	m_index_count = static_cast<uint32_t>(indices.size());

	// Un poco por encima y mirando ligeramente hacia abajo.
	m_camera.set_position({ 0.0f, 0.8f, 3.0f });
	m_camera.set_rotation({ -0.25f, 0.0f, 0.0f });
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

	if (keys.was_pressed(KeyCode::C)) { m_cull_index = (m_cull_index + 1) % static_cast<uint32_t>(m_pipelines.size()); }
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

	ensure_depth(extent);
	const float width  = static_cast<float>(extent.width);
	const float height = static_cast<float>(extent.height);
	m_camera.set_viewport_size(width, height);

	auto& commands = frame.commands();

	// --- Pasada 1: el cubo, con profundidad ---
	commands.begin_rendering({ .clear = { 0.08f, 0.09f, 0.12f, 1.0f }, .depth = m_depth.get() });

	// Modelo: girar y, con N, estirar antes en X (la escala va a la derecha:
	// se aplica primero, en el espacio del propio cubo).
	Matrix4x4 model = Matrix4x4::rotateY(m_spin) * Matrix4x4::rotateX(m_spin * 0.6f);
	if (m_stretched) {
		model = model * Matrix4x4::scale({ 2.0f, 1.0f, 1.0f });
	}

	// Matriz de normales = INVERSA TRASPUESTA del modelo. Con `model` a secas
	// solo vale mientras el cubo gire: al estirarlo, la normal se tumbaría
	// con la superficie y dejaría de ser perpendicular a ella.
	const Matrix4x4 normal_matrix = model.Inverted().Transposed();

	// Luz: de arriba, algo a la derecha y por delante; con L gira alrededor de Y.
	const luxel::math::Vector4f light = Matrix4x4::rotateY(m_light_angle) * luxel::math::Vector4f{ 0.5f, 1.0f, 0.7f, 0.0f };
	const luxel::math::Vector3f light_dir = luxel::math::Vector3f{ light.x, light.y, light.z }.normalized();

	const CubeFrameData frame_data{
		.mvp           = (m_camera.view_proj_matrix() * model).m,
		.normal_matrix = normal_matrix.m,
		.light_dir     = { light_dir.x, light_dir.y, light_dir.z, 0.0f },
		.light_color   = { 1.0f, 0.95f, 0.85f, 0.0f },   // blanco algo cálido
		.ambient       = { 0.12f, 0.13f, 0.16f, 0.0f }   // lo que llega a las caras en sombra
	};
	const luxel::BufferAllocation allocation = frame.allocate(std::as_bytes(std::span(&frame_data, 1)));

	const CubePushConstants push_constants{
		.frame_data_slot   = allocation.slot_index,
		.frame_data_offset = allocation.offset,
		.vertices_slot     = m_vertices->bindless_index()
	};
	commands.bind_pipeline(*m_pipelines[m_cull_index]);
	commands.bind_constants(std::as_bytes(std::span(&push_constants, 1)));
	commands.bind_index_buffer(*m_indices, luxel::IndexType::Uint16);
	commands.draw_indexed(m_index_count);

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
		std::format("C: culling = {}   P: {} el giro", k_cull_names[m_cull_index], m_paused ? "reanudar" : "pausar"),
		std::format("N: estirar en X ({})   L: girar la luz ({})", m_stretched ? "sí" : "no", m_light_spins ? "sí" : "no"),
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
