#pragma once

#include <luxel/cameras.h>
#include <luxel/device.h>
#include <luxel/mesh.h>
#include <luxel/sampler.h>
#include <luxel/texture.h>
#include <luxel/math/matrix4.h>
#include <luxel/math/vectors.h>
#include <array>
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

	// Niebla por distancia (G3b): cuanto más lejos de la cámara está un píxel,
	// más se mezcla su color con el de la niebla.
	//   color: sRGB, como base_color (el renderer lo pasa a lineal). Conviene
	//          el del fondo cerca del horizonte: lo lejano se funde con él.
	//   start: hasta esta distancia, nada de niebla.
	//   end:   desde esta distancia, todo niebla. En medio, mezcla lineal.
	// La distancia es la REAL en el mundo, de la cámara al píxel (no la
	// profundidad del depth buffer: esa depende de hacia dónde mira la cámara
	// y la niebla "giraría con la cabeza").
	// Fog{} (start = end = 0) = apagada. Si no, 0 <= start < end y todo
	// finito; si no, invalid_argument.
	struct Fog
	{
		math::Vector3f color{ 0.8f, 0.85f, 0.9f };
		float start{ 0.0f };
		float end{ 0.0f };
	};

	// Tipo de material = qué pipeline (qué pixel shader) lo dibuja.
	//   Lit:   Lambert + ambiente con la luz del lote.
	//   Unlit: el color tal cual, sin luz (cielo, marcadores, depuración...).
	// Los dos son opacos (la transparencia necesita otro orden: más adelante).
	enum class MaterialType : uint8_t { Lit, Unlit };

	// Cómo se ve un objeto. El color final es textura(uv * uv_scale) * base_color.
	//   base_color:   sRGB, como sale de un selector de color (el renderer lo
	//                 pasa a lineal); el alfa no se usa todavía (opaco).
	//   base_texture: nullptr = blanca 1x1 (solo cuenta base_color). Tiene que
	//                 tener uso Sampled. Si guarda COLOR (un PNG), créala con un
	//                 formato _SRGB: la GPU la pasa a lineal al muestrearla.
	//   sampler:      nullptr = lineal con Repeat.
	//   uv_scale:     multiplica la UV de la malla (con Repeat, (4, 4) repite la
	//                 textura 4 veces en cada eje: un suelo de baldosas).
	//   alpha_cutoff: recorte por alfa (G2). Los píxeles cuyo alfa final
	//                 (textura * base_color) sea MENOR que este valor se
	//                 descartan: ni color ni profundidad, como si no
	//                 estuvieran. Así un sprite con fondo transparente (Iria)
	//                 queda delante o detrás de lo demás sin ordenar nada.
	//                 0 = apagado (ningún alfa es menor que 0). De 0 a 1;
	//                 fuera de ese rango o NaN, invalid_argument. El borde
	//                 sale duro (un píxel está o no está), no semitransparente.
	//   two_sided:    se ve por las dos caras (M5b): sin culling. Para las
	//                 hojas de los árboles, la hierba o una tela: superficies
	//                 de UN solo plano que hay que ver desde los dos lados. En
	//                 Lit, por detrás la normal se da la vuelta (la cara de
	//                 atrás se ilumina como si fuera su propio lado, no con la
	//                 luz de la de delante). Cuesta un pipeline distinto: no
	//                 lo actives en mallas cerradas (un cubo, una roca), que
	//                 solo dibujarían de más por dentro.
	struct MaterialDescriptor
	{
		MaterialType type{ MaterialType::Lit };
		math::Vector4f base_color{ 1.0f, 1.0f, 1.0f, 1.0f };
		Texture* base_texture{ nullptr };
		Sampler* sampler{ nullptr };
		math::Vector2f uv_scale{ 1.0f, 1.0f };
		float alpha_cutoff{ 0.0f };
		bool two_sided{ false };
	};

	// El trozo de la textura que usa UN envío (G2): la UV de la malla (ya
	// multiplicada por el uv_scale del material) va de 0 a 1 y se lleva a
	// [min, max]:  uv' = min + uv * (max - min).
	// Por defecto, la textura entera. Sirve para las celdas de una hoja de
	// sprites (cada frame de la animación, un rectángulo distinto) sin crear un
	// material por celda. Con min.x > max.x la imagen sale volteada en
	// horizontal (mirar a la izquierda): NO se voltea con una escala negativa
	// en la matriz, que invertiría el sentido de los triángulos y CullMode::Back
	// los quitaría.
	struct UvRect
	{
		math::Vector2f min{ 0.0f, 0.0f };   // la esquina de arriba a la izquierda (R1c)
		math::Vector2f max{ 1.0f, 1.0f };
	};

	// Un material del renderer, por número. Se copia y se compara como un
	// entero; el material lo guarda el renderer (vive tanto como él).
	// MaterialHandle{} es el material por defecto: Lit, blanco, sin textura.
	struct MaterialHandle
	{
		uint32_t index{ 0 };
		friend bool operator==(MaterialHandle, MaterialHandle) = default;
	};

	// Renderer 3D (R5f). Uso, dentro de un begin_rendering que lleve una
	// textura de profundidad del formato con el que se creó el renderer:
	//
	//   const MaterialHandle red = r3d.create_material({ .base_color = { 0.9f, 0.2f, 0.2f, 1.0f } });
	//   ...
	//   r3d.begin(frame, camera.view_proj_matrix(), light);
	//   r3d.submit(cube, model, red);
	//   r3d.end();   // ordena, sube los datos y dibuja
	//
	// Por lote se suben: un bloque con view_proj y la luz, la tabla entera de
	// materiales y un registro por objeto (modelo, matriz de normales calculada
	// aquí en la CPU y número de material). Un draw_indexed por objeto; en end()
	// se ordenan por pipeline y malla (de forma estable) para cambiar de
	// pipeline y de index buffer lo menos posible.
	class Renderer3D
	{
	public:
		// depth_format: el de la textura de profundidad de la pasada (el
		// pipeline tiene que casar con ella; bind_pipeline lo comprueba).
		Renderer3D(Device& device, Format color_format, Format depth_format);
		~Renderer3D();

		Renderer3D(const Renderer3D&) = delete;
		Renderer3D& operator=(const Renderer3D&) = delete;

		// Crea un material (se puede en cualquier momento, también con un lote
		// abierto). invalid_argument si la textura no tiene uso Sampled o si ya
		// hay k_max_materials, o si alpha_cutoff no está en [0, 1]. Guarda un
		// Ref a la textura y al sampler.
		MaterialHandle create_material(const MaterialDescriptor& desc);

		uint32_t material_count() const noexcept { return static_cast<uint32_t>(m_materials.size()); }

		// Abre un lote. logic_error si ya hay uno abierto.
		// Sin la posición de la cámara no se puede medir la distancia: esta
		// versión no tiene niebla.
		void begin(Frame& frame, const math::Matrix4x4& view_proj, const DirectionalLight& light);
		// Con la cámara (su view_proj y su posición) y, opcional, niebla (G3b).
		// invalid_argument si la niebla no es válida (ver Fog), sin abrir el lote.
		void begin(Frame& frame, const Camera3D& camera, const DirectionalLight& light, const Fog& fog = {});

		// Acumula un objeto. La malla tiene que seguir viva hasta end() (se
		// guarda un puntero). logic_error fuera de begin()/end();
		// invalid_argument si el material no es de este renderer o si el
		// UvRect tiene algún valor no finito (NaN o infinito).
		void submit(const Mesh& mesh, const math::Matrix4x4& model, MaterialHandle material = {},
		            const UvRect& uv_rect = {});

		// Ordena, sube los datos y graba los draws. El lote queda cerrado
		// aunque algo lance. logic_error sin begin().
		void end();

		// Del último end(), para el HUD y los tests.
		uint32_t last_object_count() const noexcept { return m_last_object_count; }
		uint32_t last_draw_count() const noexcept { return m_last_draw_count; }
		uint32_t last_pipeline_bind_count() const noexcept { return m_last_pipeline_bind_count; }

		// Cuántos ObjectRecord caben en una reserva del asignador por frame. Con
		// más objetos, end() los sube en varios trozos (sigue siendo un draw
		// por objeto).
		static const uint32_t k_max_objects_per_allocation;
		// Cuántos materiales caben (la tabla se sube entera en UNA reserva).
		static const uint32_t k_max_materials;

	private:
		// Formatos en GPU, definidos en el .cpp (como QuadInstance).
		struct ObjectRecord;
		struct MaterialRecord;

		// Uno por combinación de MaterialType y two_sided (M5b):
		// número = tipo * 2 + two_sided (ver pipeline_number en el .cpp).
		static constexpr uint32_t k_pipeline_count = 4;

		// Lo que el renderer guarda de cada material.
		struct Material
		{
			uint32_t pipeline;      // número del pipeline que lo dibuja
			Ref<Texture> texture;   // los Ref mantienen vivo lo que usa su registro
			Ref<Sampler> sampler;
		};

		struct Submission
		{
			const Mesh* mesh;
			uint32_t pipeline;      // del material
		};

		Ref<Device> m_device;                   // el device no muere antes que el renderer
		std::array<Ref<GraphicsPipeline>, k_pipeline_count> m_pipelines;
		Ref<Texture> m_white_texture;
		Ref<Sampler> m_default_sampler;

		std::vector<Material> m_materials;
		std::vector<MaterialRecord> m_material_records;   // paralelo a m_materials

		// Del lote abierto; el registro i es el del envío i.
		std::vector<ObjectRecord> m_records;
		std::vector<Submission> m_submissions;
		std::vector<ObjectRecord> m_sorted_records;       // m_records en el orden de dibujo

		Frame* m_frame{ nullptr };              // != nullptr <=> hay un lote abierto
		math::Matrix4x4 m_view_proj{};
		DirectionalLight m_light{};
		math::Vector3f m_camera_position{};     // para la distancia de la niebla
		Fog m_fog{};
		uint32_t m_last_object_count{ 0 };
		uint32_t m_last_draw_count{ 0 };
		uint32_t m_last_pipeline_bind_count{ 0 };
	};
}
