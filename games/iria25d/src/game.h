#pragma once

#include <luxel/luxel.h>
#include <luxel/bitmap_font.h>
#include <luxel/mesh.h>
#include <luxel/renderer2d.h>
#include <luxel/renderer3d.h>
#include "keyboard_state.h"
#include "obj_model.h"
#include <memory>
#include <vector>

// El juego (hito G). Sabe de su mundo, de su lógica y de cómo dibujarlo; NO
// sabe de ventanas ni del bucle: eso es de main.cpp, que le pasa el teclado,
// el tiempo y el frame.
//
// Mundo: una franja de suelo larga en X (por donde avanza Iria) y estrecha en
// Z (la "profundidad" del 2.5D). Decorado delante y detrás del camino a
// distintas Z, para que se note la profundidad: lo de delante tapa a Iria al
// pasar y lo de detrás queda tapado. La cámara mira de lado, algo desde arriba,
// y sigue a Iria en X.
//
// Ejes (los de luxel, R1c): +X derecha, +Y arriba, +Z hacia la cámara. El
// suelo tiene su cara de arriba en y = 0.
//
// G1: Iria es todavía un bloque de color (el sprite llega en G2).
class Game
{
public:
	Game(luxel::Device& device, luxel::Format color_format);
	~Game();

	// Lógica: entrada y simulación de dt segundos. Antes de render.
	void update(float dt, const KeyboardState& keys);

	// Las dos pasadas: 3D con profundidad y HUD encima.
	void render(luxel::Frame& frame, luxel::Size2D extent);

private:
	void ensure_depth(luxel::Size2D extent);

	luxel::Device& m_device;
	luxel::Renderer3D m_r3d;
	luxel::Renderer2D m_r2d;
	std::unique_ptr<luxel::BitmapFont> m_font;   // nullptr = sin HUD (falta la fuente)

	luxel::Mesh m_cube;
	luxel::Mesh m_sphere;
	luxel::Ref<luxel::Texture> m_ground_texture;
	luxel::Ref<luxel::Sampler> m_ground_sampler;
	luxel::MaterialHandle m_ground_material;
	luxel::MaterialHandle m_trunk_material;
	luxel::MaterialHandle m_leaves_material;
	luxel::MaterialHandle m_rock_material;
	luxel::MaterialHandle m_prop_material;
	luxel::MaterialHandle m_player_material;

	// Decorado OBJ (suzanne, tetera, vaca): cada uno con su sitio en el mundo.
	struct Prop
	{
		ObjModel model;
		luxel::math::Vector3f position;
		float yaw;   // giro alrededor de Y (radianes)
	};
	std::vector<Prop> m_props;

	luxel::Ref<luxel::Texture> m_depth;
	luxel::Size2D m_depth_size{};

	luxel::Camera3D m_camera;

	// Iria (provisional): solo su posición en el camino y hacia dónde mira.
	luxel::math::Vector3f m_player{ 0.0f, 0.0f, 0.0f };
	bool m_facing_right{ true };
	float m_time{ 0.0f };
};
