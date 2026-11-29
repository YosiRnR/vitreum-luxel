#pragma once

#include <luxel/luxel.h>
#include <luxel/renderer2d.h>
#include <luxel/bitmap_font.h>
#include "fly_camera_controller.h"
#include "keyboard_state.h"
#include <array>
#include <cstdint>

// Escena 3D de R5d: un cubo de colores girando, con profundidad, culling y la
// cámara libre. Dos pasadas por frame:
//   1. 3D: limpia color y profundidad, dibuja el cubo (pipeline con profundidad).
//   2. HUD: carga el color (LoadOp::Load), sin profundidad, texto en píxeles con
//      el Renderer2D compartido (sus pipelines no tienen depth_format).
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
	//   C: cambiar el culling (Back -> Front -> None); P: pausar el giro del cubo;
	//   N: estirar el cubo en X; L: hacer girar la luz.
	void update(float dt, const KeyboardState& keys);

	// Las dos pasadas. font puede ser nullptr (entonces no hay HUD).
	void render(luxel::Frame& frame, luxel::Size2D extent, luxel::Renderer2D& r2d, const luxel::BitmapFont* font);

private:
	void ensure_depth(luxel::Size2D extent);

	luxel::Device& m_device;

	// Un pipeline por modo de culling: el culling es estado del pipeline.
	std::array<luxel::Ref<luxel::GraphicsPipeline>, 3> m_pipelines;
	uint32_t m_cull_index{ 0 };                       // 0 Back, 1 Front, 2 None

	luxel::Ref<luxel::Buffer> m_vertices;
	luxel::Ref<luxel::Buffer> m_indices;
	uint32_t m_index_count{ 0 };

	luxel::Ref<luxel::Texture> m_depth;
	luxel::Size2D m_depth_size{};

	luxel::Camera3D m_camera;
	FlyCameraController m_controller;                 // guarda una referencia a m_camera: va después

	float m_spin{ 0.0f };                             // ángulo del cubo (radianes)
	bool m_paused{ false };

	// R5e: luz direccional y escala no uniforme (para ver por qué las normales
	// necesitan la inversa traspuesta).
	bool m_stretched{ false };                        // N: estira el cubo x2 en X
	bool m_light_spins{ false };                      // L: la luz gira alrededor del eje Y
	float m_light_angle{ 0.0f };
};
