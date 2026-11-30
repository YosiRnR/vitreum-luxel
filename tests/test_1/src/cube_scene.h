#pragma once

#include <luxel/luxel.h>
#include <luxel/renderer2d.h>
#include <luxel/renderer3d.h>
#include <luxel/bitmap_font.h>
#include "fly_camera_controller.h"
#include "keyboard_state.h"
#include "obj_model.h"
#include <cstdint>
#include <vector>

// Escena 3D de test_1 (R5d, luz en R5e; desde R5f-2 dibuja con Renderer3D de
// luxel_3d y desde R5f-3 con materiales): un suelo de baldosas (textura sRGB
// con Repeat), un cubo que gira en el centro, una esfera, un anillo de cubos y
// esferas de colores, un "sol" Unlit en la dirección de la luz y (hito M4) un
// modelo OBJ de tests/assets a la izquierda, con la cámara libre. Dos pasadas por frame:
//   1. 3D: limpia color y profundidad; Renderer3D.
//   2. HUD: carga el color (LoadOp::Load), sin profundidad; Renderer2D.
//
// La textura de profundidad es de la escena (decisión de R5): se crea con el
// tamaño de la swapchain y se rehace cuando este cambia; la vieja la destruye
// la destrucción diferida cuando la GPU haya acabado con ella.
class CubeScene
{
public:
	CubeScene(luxel::Device& device, luxel::Format color_format);

	// Entrada y animación (antes de dibujar, como Iria).
	//   WASD: moverse en horizontal; E/Q: subir/bajar; flechas: girar la cámara;
	//   P: pausar el giro; N: estirar el cubo del centro en X; L: hacer girar la luz;
	//   M: cambiar el filtrado del suelo (sin mipmaps / mipmaps / + anisotropía).
	//   O: pasar al siguiente modelo OBJ.
	void update(float dt, const KeyboardState& keys);

	// Las dos pasadas. font puede ser nullptr (entonces no hay HUD).
	void render(luxel::Frame& frame, luxel::Size2D extent, luxel::Renderer2D& r2d, const luxel::BitmapFont* font);

private:
	void ensure_depth(luxel::Size2D extent);

	luxel::Device& m_device;
	luxel::Renderer3D m_r3d;

	luxel::Mesh m_cube;
	luxel::Mesh m_sphere;

	// Materiales (R5f-3): se crean una vez y se usan en cada frame.
	// Suelo (hito 9d): la misma imagen de baldosas sin y con mipmaps, y tres
	// materiales para comparar con la tecla M (FloorMode).
	enum class FloorMode { NoMips, Mips, MipsAnisotropic };
	luxel::Ref<luxel::Texture> m_tiles_flat;          // 1 nivel
	luxel::Ref<luxel::Texture> m_tiles_mipped;        // cadena completa
	luxel::Ref<luxel::Sampler> m_floor_sampler;       // Nearest de cerca, lineal de lejos y entre niveles
	luxel::Ref<luxel::Sampler> m_floor_sampler_aniso; // el mismo con anisotropía x16
	luxel::MaterialHandle m_floor_materials[3];       // uno por FloorMode
	FloorMode m_floor_mode{ FloorMode::MipsAnisotropic };
	luxel::MaterialHandle m_center_material;
	luxel::MaterialHandle m_sphere_material;
	luxel::MaterialHandle m_sun_material;            // Unlit: no le afecta la luz
	std::vector<luxel::MaterialHandle> m_ring_materials;

	// Modelos OBJ (hito M4): todos cargados al arrancar; se ve uno, y O pasa al
	// siguiente. Los que no se pudieron cargar se quedan con su error para el HUD.
	std::vector<ObjModel> m_models;
	size_t m_model_index{ 0 };
	luxel::MaterialHandle m_model_material;

	luxel::Ref<luxel::Texture> m_depth;
	luxel::Size2D m_depth_size{};

	luxel::Camera3D m_camera;
	FlyCameraController m_controller;                 // guarda una referencia a m_camera: va después

	float m_spin{ 0.0f };                             // ángulo de lo que gira (radianes)
	bool m_paused{ false };

	bool m_stretched{ false };                        // N: estira el cubo del centro x2 en X
	bool m_light_spins{ false };                      // L: la luz gira alrededor del eje Y
	float m_light_angle{ 0.0f };
};
