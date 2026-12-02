#pragma once

#include <luxel/luxel.h>
#include <luxel/bitmap_font.h>
#include <luxel/mesh.h>
#include <luxel/renderer2d.h>
#include <luxel/renderer3d.h>
#include "iria_controller.h"
#include "keyboard_state.h"
#include "gltf_library.h"
#include "nature.h"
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
// Iria (G2) es un sprite: un quad (make_quad) con la hoja de sprites en un
// material Unlit con recorte por alfa, la celda de la animación con UvRect y
// volteada al mirar a la izquierda. Su lógica (correr, saltar, qué celda) es
// la de IriaController (de test_1); la profundidad en Z la lleva Game.
class Game
{
public:
	Game(luxel::Device& device, luxel::Format color_format);
	~Game();

	// Lógica: entrada y simulación de dt segundos. Antes de render.
	void update(float dt, const KeyboardState& keys);

	// Tres pasadas: fondo pintado (2D), mundo 3D con profundidad y HUD encima.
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
	luxel::Ref<luxel::Texture> m_rock_texture;   // Rocks.png de Quaternius (vacío si falta: rocas grises)
	std::vector<ObjModel> m_rocks;               // Rock_1..3 de Quaternius (CC0)
	luxel::MaterialHandle m_prop_material;

	// Vegetación de Quaternius (M5c): modelos de varias partes (corteza + hojas...)
	// y dónde va cada planta (colocadas una vez en el constructor; ver
	// scatter_vegetation). Si no hay ningún árbol (faltan los recursos), vuelven
	// los árboles de cubo + esfera.
	std::unique_ptr<NatureLibrary> m_nature;
	struct Plant
	{
		const PartedModel* model;
		luxel::math::Matrix4x4 transform;
	};
	std::vector<Plant> m_vegetation;
	bool m_has_trees{ false };
	void scatter_vegetation();
	luxel::Mesh m_quad;                          // el sprite de Iria
	luxel::Ref<luxel::Texture> m_iria_sheet;     // vacío si falta el PNG (sale un quad blanco)
	luxel::Ref<luxel::Sampler> m_sprite_sampler;
	luxel::MaterialHandle m_iria_material;
	luxel::MaterialHandle m_shadow_material;

	// Fondo pintado (G3a): detrás de todo, en una pasada 2D previa, con parallax.
	luxel::Ref<luxel::Texture> m_background;   // vacío si falta el PNG (queda el cielo liso)

	// Decorado OBJ (suzanne, tetera, vaca): cada uno con su sitio en el mundo.
	struct Prop
	{
		ObjModel model;
		luxel::math::Vector3f position;
		float yaw;   // giro alrededor de Y (radianes)
	};
	std::vector<Prop> m_props;

	// Modelos glTF (hito GL, GL5): los de prueba de Khronos, delante de la
	// cámara del principio. "transform" ya incluye GltfLibrary::fit.
	std::unique_ptr<GltfLibrary> m_gltf;
	struct GltfProp
	{
		const GltfModel* model;
		luxel::math::Matrix4x4 transform;
		float x, z, radius;   // el sitio que ocupa en el suelo (la vegetación lo esquiva)
	};
	std::vector<GltfProp> m_gltf_props;

	luxel::Ref<luxel::Texture> m_depth;
	luxel::Size2D m_depth_size{};

	luxel::Camera3D m_camera;

	// Iria: X, altura y animación las lleva el controlador (en sus unidades:
	// ver k_iria_scale en game.cpp); la Z (profundidad), Game.
	IriaController m_iria;
	float m_iria_z{ 0.0f };
	float m_time{ 0.0f };
};
