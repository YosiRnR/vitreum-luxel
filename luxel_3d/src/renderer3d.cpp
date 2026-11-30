#include <luxel/renderer3d.h>

#include "lit_vs_spv.h"   // generadas al compilar por luxel_embed_shaders (luxel_3d/shaders)
#include "lit_ps_spv.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace luxel
{
	// ------------------------------------------------------------------------
	// Formato en GPU. Si se cambia algo, cambiar también los offsets de
	// shaders/lit_vs.hlsl y shaders/lit_ps.hlsl (los static_assert del
	// constructor vigilan el lado de C++).
	// ------------------------------------------------------------------------

	namespace
	{
		// Una vez por lote.
		struct FrameData
		{
			std::array<float, 16> view_proj;     //   0: column-major
			std::array<float, 4>  light_dir;     //  64: HACIA la luz, normalizada (w sin usar)
			std::array<float, 4>  light_color;   //  80: rgb lineal
			std::array<float, 4>  ambient;       //  96: rgb lineal
		};

		// Iguales en el VS y el PS (las push constants son las mismas para las
		// dos etapas). 20 bytes de 128.
		struct PushConstants
		{
			uint32_t frame_slot;      // hueco bindless del FrameData
			uint32_t frame_offset;
			uint32_t objects_slot;    // hueco bindless del trozo de ObjectRecord de este objeto
			uint32_t object_offset;   // byte donde empieza SU registro (no el del trozo)
			uint32_t vertices_slot;   // hueco bindless del buffer de Vertex3D de su malla
		};

		// Color elegido "a ojo" (sRGB) -> lineal, la misma aproximación que en
		// R5e. Se hace aquí, una vez por objeto, y no en el PS, una vez por píxel.
		float srgb_to_linear(float c)
		{
			return std::pow(std::clamp(c, 0.0f, 1.0f), 2.2f);
		}

		std::array<float, 4> to_array(math::Vector3f v, float w = 0.0f)
		{
			return { v.x, v.y, v.z, w };
		}
	}

	// Uno por objeto (privado: el usuario solo ve submit).
	struct Renderer3D::ObjectRecord
	{
		std::array<float, 16> model;           //   0: column-major
		std::array<float, 16> normal_matrix;   //  64: inversa traspuesta de model (se usa su 3x3)
		std::array<float, 4>  base_color;      // 128: rgba LINEAL
	};

	const uint32_t Renderer3D::k_max_objects_per_allocation =
		static_cast<uint32_t>(k_frame_allocation_max_size / sizeof(Renderer3D::ObjectRecord));

	// ------------------------------------------------------------------------
	// Construcción
	// ------------------------------------------------------------------------

	Renderer3D::Renderer3D(Device& device, Format color_format, Format depth_format)
		: m_device(&device)
	{
		static_assert(sizeof(FrameData) == 112, "FrameData: ver lit_vs.hlsl / lit_ps.hlsl");
		static_assert(offsetof(FrameData, light_dir) == 64);
		static_assert(offsetof(FrameData, light_color) == 80);
		static_assert(offsetof(FrameData, ambient) == 96);
		static_assert(sizeof(ObjectRecord) == 144, "ObjectRecord: ver lit_vs.hlsl / lit_ps.hlsl");
		static_assert(offsetof(ObjectRecord, normal_matrix) == 64);
		static_assert(offsetof(ObjectRecord, base_color) == 128);
		static_assert(sizeof(ObjectRecord) % 16 == 0, "cada registro debe empezar alineado a 16");
		static_assert(sizeof(PushConstants) == 20);

		// Opaco, sin blending; cara de atrás fuera (las mallas de luxel_3d son
		// antihorarias vistas desde fuera); profundidad con Less.
		m_lit_pipeline = device.create_graphics_pipeline({
			.vs_byte_code  = lit_vs_spv,
			.ps_byte_code  = lit_ps_spv,
			.format        = color_format,
			.cull_mode     = CullMode::Back,
			.depth_format  = depth_format,
			.depth_test    = true,
			.depth_write   = true,
			.depth_compare = CompareOp::Less
		});

		m_records.reserve(256);
		m_submissions.reserve(256);
	}

	// Aquí y no en la cabecera: destruir m_records necesita ObjectRecord completo.
	Renderer3D::~Renderer3D() = default;

	// ------------------------------------------------------------------------
	// Lote
	// ------------------------------------------------------------------------

	void Renderer3D::begin(Frame& frame, const math::Matrix4x4& view_proj, const DirectionalLight& light)
	{
		if (m_frame != nullptr) {
			throw std::logic_error("Renderer3D::begin: ya hay un lote abierto (falta end())");
		}
		m_frame = &frame;
		m_view_proj = view_proj;
		m_light = light;
		m_records.clear();
		m_submissions.clear();
	}

	void Renderer3D::submit(const Mesh& mesh, const math::Matrix4x4& model, math::Vector4f base_color)
	{
		if (m_frame == nullptr) {
			throw std::logic_error("Renderer3D::submit: fuera de begin()/end()");
		}

		// La matriz de normales se calcula aquí (CPU, una vez por objeto) en vez
		// de en el VS (GPU, una vez por vértice): invertir una 4x4 no es barato.
		m_records.push_back(ObjectRecord{
			.model         = model.m,
			.normal_matrix = model.Inverted().Transposed().m,
			.base_color    = { srgb_to_linear(base_color.x), srgb_to_linear(base_color.y),
			                   srgb_to_linear(base_color.z), base_color.w }
		});
		m_submissions.push_back({ &mesh, static_cast<uint32_t>(m_records.size() - 1) });
	}

	void Renderer3D::end()
	{
		if (m_frame == nullptr) {
			throw std::logic_error("Renderer3D::end: no hay lote abierto (falta begin())");
		}

		// Cerrado pase lo que pase (como en Renderer2D).
		Frame& frame = *m_frame;
		m_frame = nullptr;
		const auto object_count = static_cast<uint32_t>(m_submissions.size());
		m_last_object_count = object_count;
		m_last_draw_count = 0;
		if (object_count == 0) {
			return;
		}

		// 1) Los datos del lote, una vez.
		const float light_length = m_light.direction.length();
		const math::Vector3f light_dir = light_length > 0.0f ? m_light.direction * (1.0f / light_length) : math::Vector3f{};
		const FrameData frame_data{
			.view_proj   = m_view_proj.m,
			.light_dir   = to_array(light_dir),
			.light_color = to_array(m_light.color),
			.ambient     = to_array(m_light.ambient)
		};
		const BufferAllocation frame_allocation = frame.allocate(std::as_bytes(std::span(&frame_data, 1)));

		CommandList& commands = frame.commands();
		commands.bind_pipeline(*m_lit_pipeline);

		// 2) Los registros, en trozos de como mucho k_max_objects_per_allocation
		//    (una reserva del asignador por frame es de 1 MB como mucho). Con
		//    menos de ~7.000 objetos el bucle de fuera da una sola vuelta.
		const std::span<const ObjectRecord> records = m_records;
		const Mesh* bound_mesh = nullptr;   // para no reenlazar el index buffer si se repite la malla
		for (uint32_t first = 0; first < object_count; first += k_max_objects_per_allocation)
		{
			const uint32_t count = std::min(k_max_objects_per_allocation, object_count - first);
			const BufferAllocation chunk = frame.allocate(std::as_bytes(records.subspan(first, count)));

			for (uint32_t i = first; i < first + count; ++i)
			{
				const Submission& sub = m_submissions[i];
				// En R5f-2 sub.record == i (sin ordenar); R5f-3 ordenará las
				// submissions y entonces el registro i del trozo será el suyo.
				const uint32_t index_in_chunk = sub.record - first;

				if (sub.mesh != bound_mesh) {
					commands.bind_index_buffer(sub.mesh->indices(), IndexType::Uint32);
					bound_mesh = sub.mesh;
				}

				const PushConstants push_constants{
					.frame_slot    = frame_allocation.slot_index,
					.frame_offset  = frame_allocation.offset,
					.objects_slot  = chunk.slot_index,
					.object_offset = chunk.offset + index_in_chunk * static_cast<uint32_t>(sizeof(ObjectRecord)),
					.vertices_slot = sub.mesh->vertices().bindless_index()
				};
				commands.bind_constants(std::as_bytes(std::span(&push_constants, 1)));
				commands.draw_indexed(sub.mesh->index_count());
				++m_last_draw_count;
			}
		}
	}
}
