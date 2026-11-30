#include "game.h"
#include "image_loading.h"
#include "parallax.h"
#include "ttf_font.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <iostream>
#include <string>

namespace
{
	using luxel::math::Matrix4x4;
	using luxel::math::Vector3f;

	constexpr luxel::Format k_depth_format = luxel::Format::D32_Float;   // D24S8 no existe en AMD

	// El mundo: suelo de k_ground_length (centrado en x = 0) que va en Z de
	// k_ground_back a k_ground_front, con la cara de arriba en y = 0. Iria anda
	// por x en [-k_walk_x, k_walk_x] y puede meterse un poco hacia el fondo o
	// hacia delante (z en [-k_walk_z, k_walk_z]).
	// - Delante, z = 7: el borde queda fuera de la vista (con 5 se veía el
	//   canto del suelo y el cielo por debajo).
	// - Detrás, z = -20 (G3b): a más de k_fog_end de la cámara, así su borde
	//   queda del todo dentro de la niebla y se funde con el fondo pintado.
	constexpr float k_ground_length = 60.0f;
	constexpr float k_ground_front  = 7.0f;
	constexpr float k_ground_back   = -20.0f;
	constexpr float k_ground_depth  = k_ground_front - k_ground_back;
	// Niebla (G3b), elegida a ojo con capturas: Iria (a ~10 de la cámara) sin
	// niebla, los árboles del fondo un poco, el borde del suelo del todo.
	// El color, el del fondo pintado cerca del horizonte (verde azulado claro).
	constexpr luxel::math::Vector3f k_fog_color{ 0.75f, 0.86f, 0.82f };
	constexpr float k_fog_start = 11.0f;
	constexpr float k_fog_end   = 28.0f;
	constexpr float k_walk_x        = 28.0f;
	constexpr float k_walk_z        = 1.5f;

	constexpr float k_depth_speed = 2.5f;   // en Z (más despacio: es "profundidad")

	// Iria (G2). El quad mide k_iria_sprite_size x k_iria_sprite_size (la
	// celda de la hoja es cuadrada, 256x256) y el dibujo no la llena: así
	// Iria sale algo más alta que la vaca (elegido a ojo con capturas).
	// IriaController (de test_1) está pensado para un quad de 0,9 en la vista
	// 2D: sus unidades (velocidad, altura del salto) se pasan al mundo
	// multiplicando por k_iria_scale, y así corre y salta "lo mismo" respecto
	// a su tamaño.
	constexpr float k_iria_sprite_size = 2.6f;
	constexpr float k_iria_scale       = k_iria_sprite_size / 0.9f;
	constexpr const char* k_iria_sheet_file = "Iria-sprite-sheet.png";

	// Fondo pintado (G3a): 1,3 veces mayor que lo justo para cubrir la ventana;
	// ese 30 % de más es lo que se desplaza de un extremo del camino al otro.
	constexpr const char* k_background_file = "forest_00001_.png";

	// Recursos de Quaternius (CC0), en su carpeta tal como viene el pack.
	const std::string k_quaternius_dir = "Quaternius Ultimate Stylized Nature Pack/";
	constexpr float k_rock_size = 1.3f;   // lado más largo de cada roca (fit_model)

	// Suelo (textura de ambientCG, CC0): cada repetición mide k_ground_tile.
	constexpr const char* k_ground_file = "Ground Textures/Ground037_2K-PNG_Color.png";
	constexpr float k_ground_tile = 4.0f;
	constexpr float k_background_zoom = 1.3f;

	// Celda n de una hoja de columns x rows -> su rectángulo de UV (como
	// sprite_sheet_uv de test_1, pero devolviendo el UvRect de Renderer3D).
	luxel::UvRect sheet_cell(uint32_t cell, uint32_t columns, uint32_t rows)
	{
		const float step_u = 1.0f / static_cast<float>(columns);
		const float step_v = 1.0f / static_cast<float>(rows);
		const float col = static_cast<float>(cell % columns);
		const float row = static_cast<float>(cell / columns);
		return { { col * step_u, row * step_v }, { (col + 1.0f) * step_u, (row + 1.0f) * step_v } };
	}

	// Cámara: de lado, algo por encima y mirando un poco hacia abajo. Sigue a
	// Iria en X con un retraso suave (ver update).
	constexpr float k_camera_height   = 3.0f;
	constexpr float k_camera_distance = 10.0f;   // en +Z, hacia el jugador
	constexpr float k_camera_pitch    = -0.22f;  // radianes (negativo = mira abajo)
	constexpr float k_camera_follow   = 4.0f;    // cuanto mayor, más pegada

	std::u8string to_u8(const std::string& s)
	{
		return { reinterpret_cast<const char8_t*>(s.data()), s.size() };
	}

	// Y al revés (state_label() da UTF-8 en char8_t; std::format quiere char).
	std::string to_string(std::u8string_view s)
	{
		return { reinterpret_cast<const char*>(s.data()), s.size() };
	}

	// Textura del suelo: 2x2 baldosas de hierba en dos verdes (sRGB), con una
	// junta de tierra. Con uv_scale cada baldosa mide una unidad del mundo.
	std::vector<std::byte> make_ground_pixels(uint32_t size)
	{
		std::vector<std::byte> pixels(size * size * 4);
		const uint32_t half = size / 2;
		for (uint32_t y = 0; y < size; ++y) {
			for (uint32_t x = 0; x < size; ++x) {
				const bool seam = (x % half) < 1 || (y % half) < 1;
				const bool light = ((x / half) + (y / half)) % 2 == 0;
				const unsigned char r = seam ? 110 : light ? 120 : 95;
				const unsigned char g = seam ? 85  : light ? 185 : 160;
				const unsigned char b = seam ? 55  : light ? 80  : 65;
				std::byte* p = &pixels[(y * size + x) * 4];
				p[0] = std::byte{ r }; p[1] = std::byte{ g }; p[2] = std::byte{ b }; p[3] = std::byte{ 255 };
			}
		}
		return pixels;
	}
}

Game::Game(luxel::Device& device, luxel::Format color_format)
	: m_device(device)
	, m_r3d(device, color_format, k_depth_format)
	, m_r2d(device, color_format)
	, m_cube(device, luxel::make_cube())
	, m_sphere(device, luxel::make_sphere(0.5f, 16, 32))
	, m_quad(device, luxel::make_quad(k_iria_sprite_size, k_iria_sprite_size))
	, m_camera(50.0f, 16.0f, 9.0f, 0.1f, 200.0f)   // el aspecto se corrige en cada frame
{
	// Fuente del HUD (la misma que test_1). Sin ella el juego sigue, sin HUD.
	m_font = load_ttf_font(device, "C:/Windows/Fonts/segoeuib.ttf", 48.0f);
	if (!m_font) {
		std::cout << "No hay C:/Windows/Fonts/segoeuib.ttf: sin HUD\n";
	}

	// Suelo: la textura de ambientCG (CC0, en tests/assets, se repite sin
	// costuras) con mipmaps y anisotropía (se ve muy de lado); cada repetición
	// cubre k_ground_tile x k_ground_tile unidades. Si falta, el damero de
	// hierba generado de antes (2x2 baldosas de 1 x 1).
	m_ground_texture = load_png_texture(device, k_ground_file, luxel::k_full_mip_chain);
	const bool ground_from_file = static_cast<bool>(m_ground_texture);
	if (!ground_from_file)
	{
		constexpr uint32_t k_ground_size = 32;
		const std::vector<std::byte> ground = make_ground_pixels(k_ground_size);
		m_ground_texture = device.create_texture({
			.width        = k_ground_size,
			.height       = k_ground_size,
			.format       = luxel::Format::R8G8B8A8_SRGB,
			.usage        = luxel::TextureUsage::Sampled,
			.mip_levels   = luxel::k_full_mip_chain,
			.initial_data = ground
		});
	}
	m_ground_sampler = device.create_sampler({
		.mag_filter     = ground_from_file ? luxel::SamplerFilter::Linear : luxel::SamplerFilter::Nearest,
		.min_filter     = luxel::SamplerFilter::Linear,
		.mip_filter     = luxel::SamplerFilter::Linear,
		.max_anisotropy = 16.0f
	});
	// La cara de arriba del cubo lleva la UV 0..1 entera: uv_scale = cuántas
	// repeticiones caben a lo largo y a lo ancho.
	const float tile = ground_from_file ? k_ground_tile : 2.0f;
	m_ground_material = m_r3d.create_material({
		.base_texture = m_ground_texture.get(),
		.sampler      = m_ground_sampler.get(),
		.uv_scale     = { k_ground_length / tile, k_ground_depth / tile }
	});

	// Colores en sRGB (create_material los pasa a lineal).
	m_trunk_material  = m_r3d.create_material({ .base_color = { 0.45f, 0.30f, 0.18f, 1.0f } });
	m_leaves_material = m_r3d.create_material({ .base_color = { 0.25f, 0.60f, 0.25f, 1.0f } });
	// Rocas: modelos del "Ultimate Stylized Nature Pack" de Quaternius (CC0), en
	// tests/assets. Tienen UN solo material (usemtl Rock) y su textura es un
	// atlas (Rocks.png): entran ya con parse_obj, sin hito nuevo. Los árboles
	// del pack tienen dos (corteza y hojas) y esperan al M5.
	m_rock_texture  = load_png_texture(device, k_quaternius_dir + "Textures/Rocks.png");
	m_rock_material = m_r3d.create_material({
		.base_color   = m_rock_texture ? luxel::math::Vector4f{ 1.0f, 1.0f, 1.0f, 1.0f } : luxel::math::Vector4f{ 0.60f, 0.60f, 0.62f, 1.0f },
		.base_texture = m_rock_texture.get()
	});
	for (const char* rock : { "Rock_1.obj", "Rock_2.obj", "Rock_3.obj" }) {
		m_rocks.push_back(load_obj_model(device, k_quaternius_dir + "OBJ/" + rock, k_rock_size));
	}
	m_prop_material   = m_r3d.create_material({ .base_color = { 0.85f, 0.55f, 0.40f, 1.0f } });
	// La sombra de Iria: una mancha oscura y aplastada en el suelo. En 2.5D es
	// lo que dice a qué profundidad está (y a qué altura, al saltar: se encoge).
	m_shadow_material = m_r3d.create_material({ .type = luxel::MaterialType::Unlit, .base_color = { 0.20f, 0.30f, 0.15f, 1.0f } });

	// Iria: la hoja de sprites en un material Unlit (el dibujo ya trae su luz
	// y su sombra) con recorte por alfa: lo transparente del PNG se descarta y
	// no tapa lo de detrás. Sampler lineal con ClampToEdge: con Repeat, el
	// filtrado del borde de una celda podría mezclar el borde opuesto de la hoja.
	m_background = load_png_texture(device, k_background_file);
	m_iria_sheet = load_png_texture(device, k_iria_sheet_file);
	m_sprite_sampler = device.create_sampler({
		.mag_filter     = luxel::SamplerFilter::Linear,
		.min_filter     = luxel::SamplerFilter::Linear,
		.address_mode_u = luxel::SamplerAddressMode::ClampToEdge,
		.address_mode_v = luxel::SamplerAddressMode::ClampToEdge
	});
	m_iria_material = m_r3d.create_material({
		.type         = luxel::MaterialType::Unlit,
		.base_texture = m_iria_sheet.get(),   // nullptr si falta: un quad blanco (se ve que algo falla)
		.sampler      = m_sprite_sampler.get(),
		.alpha_cutoff = 0.5f
	});

	// Decorado OBJ: detrás del camino (z < 0) o delante (z > 0, tapa a Iria).
	m_props.push_back({ load_obj_model(device, "suzanne.obj", 1.6f), { -8.0f, 0.0f, -2.2f }, 0.4f });
	m_props.push_back({ load_obj_model(device, "teapot.obj",  1.8f), {  5.0f, 0.0f, -2.6f }, 2.2f });
	m_props.push_back({ load_obj_model(device, "cow.obj",     2.2f), { 14.0f, 0.0f,  2.6f }, -0.6f });

	m_camera.set_rotation({ k_camera_pitch, 0.0f, 0.0f });
	m_camera.set_position({ m_iria.x() * k_iria_scale, k_camera_height, k_camera_distance });
}

Game::~Game() = default;

void Game::update(float dt, const KeyboardState& keys)
{
	using vitreum::KeyCode;
	m_time += dt;

	// X, salto y animación: el controlador de Iria (en sus unidades: los
	// límites del camino se le pasan divididos por k_iria_scale). Saltar es
	// "pulsado este frame", no "mantenido": un salto por pulsación.
	const IriaInput input{
		.left  = keys.is_down(KeyCode::LeftArrow)  || keys.is_down(KeyCode::A),
		.right = keys.is_down(KeyCode::RightArrow) || keys.is_down(KeyCode::D),
		.jump  = keys.was_pressed(KeyCode::Space)
	};
	m_iria.update(dt, input, -k_walk_x / k_iria_scale, k_walk_x / k_iria_scale);

	// Z: hacia el fondo o hacia la cámara (lo que el controlador 2D no tiene).
	float dz = 0.0f;
	if (keys.is_down(KeyCode::UpArrow)   || keys.is_down(KeyCode::W)) { dz -= 1.0f; }   // hacia el fondo
	if (keys.is_down(KeyCode::DownArrow) || keys.is_down(KeyCode::S)) { dz += 1.0f; }   // hacia la cámara
	m_iria_z = std::clamp(m_iria_z + dz * k_depth_speed * dt, -k_walk_z, k_walk_z);

	// La cámara sigue a Iria en X con un retraso suave: cada frame recorre una
	// fracción de lo que le falta. Con 1 - exp(-k * dt) esa fracción depende
	// del tiempo, no de los frames: a 60 o a 144 Hz se mueve igual (con un
	// "0,1 por frame" fijo iría más pegada cuantos más frames por segundo).
	const Vector3f camera = m_camera.position();
	const float follow = 1.0f - std::exp(-k_camera_follow * dt);
	m_camera.set_position({ camera.x + (m_iria.x() * k_iria_scale - camera.x) * follow, k_camera_height, k_camera_distance });
}

void Game::ensure_depth(luxel::Size2D extent)
{
	if (m_depth && m_depth_size.width == extent.width && m_depth_size.height == extent.height) {
		return;
	}
	// La vieja la destruye la destrucción diferida cuando la GPU acabe con ella.
	m_depth = m_device.create_texture({
		.width  = extent.width,
		.height = extent.height,
		.format = k_depth_format,
		.usage  = luxel::TextureUsage::DepthAttachment
	});
	m_depth_size = extent;
}

void Game::render(luxel::Frame& frame, luxel::Size2D extent)
{
	ensure_depth(extent);
	const float width  = static_cast<float>(extent.width);
	const float height = static_cast<float>(extent.height);
	m_camera.set_viewport_size(width, height);

	auto& commands = frame.commands();

	// --- Pasada 1: el fondo pintado (G3a), en 2D y sin profundidad ---
	// Va en su propia pasada ANTES del mundo: así todo lo 3D queda delante sin
	// tener que ponerlo "lejos" en el mundo. El parallax: travel dice dónde
	// está la cámara dentro del camino (-1 a +1) y place_background desplaza
	// la imagen solo lo que le sobra, así que se mueve más despacio que el suelo.
	commands.begin_rendering({ .clear = { 0.55f, 0.75f, 0.95f, 1.0f } });   // cielo (si falta el fondo)
	if (m_background)
	{
		const float aspect = static_cast<float>(m_background->width()) / static_cast<float>(m_background->height());
		const float travel = m_camera.position().x / k_walk_x;
		const BackgroundPlacement bg = place_background(width, height, aspect, k_background_zoom, travel);
		m_r2d.begin_ui(frame, width, height);
		m_r2d.draw_quad({
			.position = { bg.left + 0.5f * bg.width, bg.top + 0.5f * bg.height },   // Quad va por el CENTRO
			.size     = { bg.width, bg.height },
			.texture  = m_background.get()
		});
		m_r2d.end();
	}
	commands.end_rendering();

	// --- Pasada 2: el mundo, con profundidad, CARGANDO el fondo ---
	commands.begin_rendering({ .clear = {}, .color_load = luxel::LoadOp::Load, .depth = m_depth.get() });
	// Con la cámara (para medir distancias) y niebla (G3b) del color del fondo
	// cerca del horizonte: lo lejano se funde con el bosque pintado.
	m_r3d.begin(frame, m_camera, {
		.direction = { -0.4f, 1.0f, 0.6f },        // sol arriba a la izquierda, algo por delante
		.color     = { 1.0f, 0.95f, 0.85f },
		.ambient   = { 0.20f, 0.24f, 0.30f }       // el cielo da un ambiente azulado
	}, {
		.color = k_fog_color,
		.start = k_fog_start,
		.end   = k_fog_end
	});

	// Suelo: un cubo aplastado con la cara de arriba en y = 0.
	m_r3d.submit(m_cube, Matrix4x4::translate({ 0.0f, -0.1f, 0.5f * (k_ground_front + k_ground_back) })
	                         * Matrix4x4::scale({ k_ground_length, 0.2f, k_ground_depth }),
	             m_ground_material);

	// Árboles al fondo (tronco + copa) y rocas delante, cada pocos metros.
	for (float x = -27.0f; x <= 27.0f; x += 6.0f)
	{
		const float z = -3.6f + 0.4f * std::sin(x);   // no todos en fila
		m_r3d.submit(m_cube, Matrix4x4::translate({ x, 0.7f, z }) * Matrix4x4::scale({ 0.3f, 1.4f, 0.3f }), m_trunk_material);
		m_r3d.submit(m_sphere, Matrix4x4::translate({ x, 1.9f, z }) * Matrix4x4::scale({ 1.6f, 1.4f, 1.6f }), m_leaves_material);
	}
	int rock_index = 0;
	for (float x = -24.0f; x <= 24.0f; x += 9.0f, ++rock_index)
	{
		// Las rocas de Quaternius, alternadas y cada una con su giro; si no
		// cargaron, las esferas aplastadas de antes.
		const ObjModel* rock = m_rocks.empty() ? nullptr : &m_rocks[static_cast<size_t>(rock_index) % m_rocks.size()];
		if (rock != nullptr && rock->mesh) {
			m_r3d.submit(*rock->mesh, Matrix4x4::translate({ x, 0.0f, 3.2f }) * Matrix4x4::rotateY(1.7f * static_cast<float>(rock_index)) * rock->fit,
			             m_rock_material);
		}
		else {
			m_r3d.submit(m_sphere, Matrix4x4::translate({ x, 0.15f, 3.2f }) * Matrix4x4::scale({ 0.9f, 0.5f, 0.7f }), m_rock_material);
		}
	}

	// Decorado OBJ: fit lo deja apoyado en y = 0 y centrado; luego su giro y su sitio.
	for (const Prop& prop : m_props) {
		if (prop.model.mesh) {
			m_r3d.submit(*prop.model.mesh,
			             Matrix4x4::translate(prop.position) * Matrix4x4::rotateY(prop.yaw) * prop.model.fit,
			             m_prop_material);
		}
	}

	// Iria (G2). El controlador da x y la altura del salto en sus unidades.
	const float iria_x      = m_iria.x() * k_iria_scale;
	const float iria_height = m_iria.height() * k_iria_scale;

	// Su sombra: en el suelo (un pelín por encima, para no pelearse en la
	// profundidad con él), más pequeña cuanto más alto salta.
	const float shadow = 1.0f / (1.0f + 0.6f * iria_height);
	m_r3d.submit(m_sphere, Matrix4x4::translate({ iria_x, 0.01f, m_iria_z }) * Matrix4x4::scale({ 0.9f * shadow, 0.02f, 0.35f * shadow }),
	             m_shadow_material);

	// El sprite: el quad está centrado, así que se sube medio quad para apoyar
	// el borde de abajo de la celda (donde la hoja tiene los pies) en el
	// suelo. La celda sale del controlador; mirando a la izquierda se cambian
	// las U (espejo), NUNCA con una escala negativa: daría la vuelta a los
	// triángulos y CullMode::Back los quitaría.
	luxel::UvRect cell = sheet_cell(m_iria.cell(), k_iria_columns, k_iria_rows);
	if (m_iria.facing_left()) {
		std::swap(cell.min.x, cell.max.x);
	}
	m_r3d.submit(m_quad, Matrix4x4::translate({ iria_x, 0.5f * k_iria_sprite_size + iria_height, m_iria_z }),
	             m_iria_material, cell);

	m_r3d.end();
	commands.end_rendering();

	// --- Pasada 3: HUD en píxeles, cargando lo dibujado ---
	if (!m_font) {
		return;
	}
	commands.begin_rendering({ .clear = {}, .color_load = luxel::LoadOp::Load });
	m_r2d.begin_ui(frame, width, height);

	const std::string lines[] = {
		"Iria 2.5D (G3)   A/D o flechas: correr   W/S: fondo / delante   espacio: saltar",
		std::format("Iria: {}  x = {:.1f}  z = {:.1f}  mirando a la {}", to_string(m_iria.state_label()),
		            m_iria.x() * k_iria_scale, m_iria_z, m_iria.facing_left() ? "izquierda" : "derecha"),
		std::format("Renderer3D: {} objetos, {} draws", m_r3d.last_object_count(), m_r3d.last_draw_count()),
	};
	constexpr float k_size = 22.0f;
	float y = 12.0f;
	for (const auto& line : lines)
	{
		const auto text = to_u8(line);
		m_r2d.draw_text(*m_font, text, { 13.0f, y + 1.0f }, k_size, { 0.0f, 0.0f, 0.0f, 0.7f }, 0);   // sombra
		m_r2d.draw_text(*m_font, text, { 12.0f, y }, k_size, {}, 1);
		y += k_size * 1.3f;
	}

	m_r2d.end();
	commands.end_rendering();
}
