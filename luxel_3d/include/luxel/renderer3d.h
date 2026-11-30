#pragma once

#include <luxel/device.h>
#include <luxel/mesh.h>
#include <luxel/math/matrix4.h>
#include <luxel/math/vectors.h>
#include <cstdint>
#include <vector>

namespace luxel
{
	// Luz direccional (el sol): llega a toda la escena desde la misma dirección.
	//   direction: HACIA la luz, en el mundo (no hace falta normalizarla; si
	//              mide 0, no hay luz directa y solo queda el ambiente).
	//   color:     intensidad en rgb LINEAL (1 = "blanco normal"; puede pasar de 1).
	//   ambient:   lo que llega a las caras en sombra, rgb lineal.
	struct DirectionalLight
	{
		math::Vector3f direction{ 0.5f, 1.0f, 0.7f };
		math::Vector3f color{ 1.0f, 1.0f, 1.0f };
		math::Vector3f ambient{ 0.1f, 0.1f, 0.1f };
	};

	// Renderer 3D (R5f-2). Uso, dentro de un begin_rendering que lleve una
	// textura de profundidad del formato con el que se creó el renderer:
	//
	//   r3d.begin(frame, camera.view_proj_matrix(), light);
	//   r3d.submit(cube, model, { 0.9f, 0.2f, 0.2f, 1.0f });
	//   r3d.end();   // sube los datos y dibuja
	//
	// En R5f-2 hay un solo material: opaco, con luz (Lambert + ambiente), de un
	// color. En R5f-3 el color pasa a un material (tabla de materiales).
	//
	// Por frame se sube un bloque con view_proj y la luz; por objeto, un
	// registro con su modelo, su matriz de normales (calculada aquí, en la CPU)
	// y su color. Un draw_indexed por objeto: cada malla tiene sus buffers.
	class Renderer3D
	{
	public:
		// depth_format: el de la textura de profundidad de la pasada (el
		// pipeline tiene que casar con ella; bind_pipeline lo comprueba).
		Renderer3D(Device& device, Format color_format, Format depth_format);
		~Renderer3D();

		Renderer3D(const Renderer3D&) = delete;
		Renderer3D& operator=(const Renderer3D&) = delete;

		// Abre un lote. logic_error si ya hay uno abierto.
		void begin(Frame& frame, const math::Matrix4x4& view_proj, const DirectionalLight& light);

		// Acumula un objeto. La malla tiene que seguir viva hasta end() (se
		// guarda un puntero). base_color en sRGB, como sale de un selector de
		// color (se pasa a lineal aquí); el alfa no se usa todavía (opaco).
		// logic_error fuera de begin()/end().
		void submit(const Mesh& mesh, const math::Matrix4x4& model, math::Vector4f base_color = { 1.0f, 1.0f, 1.0f, 1.0f });

		// Sube los datos y graba los draws. El lote queda cerrado aunque algo
		// lance. logic_error sin begin().
		void end();

		// Del último end(), para el HUD y los tests.
		uint32_t last_object_count() const noexcept { return m_last_object_count; }
		uint32_t last_draw_count() const noexcept { return m_last_draw_count; }

		// Cuántos ObjectRecord caben en una reserva del asignador por frame. Con
		// más objetos, end() los sube en varios trozos (sigue siendo un draw
		// por objeto).
		static const uint32_t k_max_objects_per_allocation;

	private:
		struct ObjectRecord;   // formato en GPU, definido en el .cpp (como QuadInstance)

		struct Submission
		{
			const Mesh* mesh;
			uint32_t record;   // posición en m_records
		};

		Ref<Device> m_device;                   // el device no muere antes que el renderer
		Ref<GraphicsPipeline> m_lit_pipeline;

		std::vector<ObjectRecord> m_records;
		std::vector<Submission> m_submissions;

		Frame* m_frame{ nullptr };              // != nullptr <=> hay un lote abierto
		math::Matrix4x4 m_view_proj{};
		DirectionalLight m_light{};
		uint32_t m_last_object_count{ 0 };
		uint32_t m_last_draw_count{ 0 };
	};
}
