#include <luxel/renderer3d.h>

#include "draw_order.h"

#include "mesh_vs_spv.h"   // generadas al compilar por luxel_embed_shaders (luxel_3d/shaders)
#include "lit_ps_spv.h"
#include "unlit_ps_spv.h"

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
	// shaders/mesh_vs.hlsl, lit_ps.hlsl y unlit_ps.hlsl (los static_assert del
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
			std::array<float, 4>  camera_pos;    // 112: posición de la cámara en el mundo (G3b)
			std::array<float, 4>  fog_color;     // 128: rgb lineal
			std::array<float, 4>  fog_params;    // 144: x = start, y = 1 / (end - start) (0 = sin niebla)
		};

		// Iguales en todas las etapas y pipelines (las push constants son las
		// mismas para el VS y el PS). 28 bytes de 128.
		struct PushConstants
		{
			uint32_t frame_slot;         // hueco bindless del FrameData
			uint32_t frame_offset;
			uint32_t objects_slot;       // hueco bindless del trozo de ObjectRecord de este objeto
			uint32_t object_offset;      // byte donde empieza SU registro (no el del trozo)
			uint32_t vertices_slot;      // hueco bindless del buffer de Vertex3D de su malla
			uint32_t materials_slot;     // hueco bindless de la tabla de MaterialRecord
			uint32_t materials_offset;   // byte donde empieza la tabla (el material i está en + i * 48)
		};

		// Color elegido "a ojo" (sRGB) -> lineal, la misma aproximación que en
		// R5e. Se hace al crear el material, no en el PS una vez por píxel.
		float srgb_to_linear(float c)
		{
			return std::pow(std::clamp(c, 0.0f, 1.0f), 2.2f);
		}

		std::array<float, 4> to_array(math::Vector3f v, float w = 0.0f)
		{
			return { v.x, v.y, v.z, w };
		}

		// Número de pipeline: posición en m_pipelines y clave para ordenar
		// (DrawKey::pipeline). Lit = 0, Lit por las dos caras = 1, Unlit = 2,
		// Unlit por las dos caras = 3.
		uint32_t pipeline_number(MaterialType type, bool two_sided)
		{
			return static_cast<uint32_t>(type) * 2u + (two_sided ? 1u : 0u);
		}
	}

	// Uno por objeto (privado: el usuario solo ve submit).
	struct Renderer3D::ObjectRecord
	{
		std::array<float, 16> model;           //   0: column-major
		std::array<float, 16> normal_matrix;   //  64: inversa traspuesta de model (se usa su 3x3)
		uint32_t material_index;               // 128: posición en la tabla de materiales
		std::array<uint32_t, 3> padding;       // 132
		std::array<float, 4> uv_rect;          // 144: UvRect (min.x, min.y, max.x, max.y); hasta 160 (múltiplo de 16)
	};

	// Uno por material; la tabla entera se sube en cada lote.
	struct Renderer3D::MaterialRecord
	{
		std::array<float, 4> base_color;       //  0: rgba LINEAL
		std::array<float, 2> uv_scale;         // 16
		uint32_t texture_index;                // 24: hueco bindless de la textura
		uint32_t sampler_index;                // 28: hueco bindless del sampler
		float alpha_cutoff;                    // 32: 0 = sin recorte (G2)
		std::array<uint32_t, 3> padding;       // 36: hasta 48 (crece de 16 en 16)
	};

	const uint32_t Renderer3D::k_max_objects_per_allocation =
		static_cast<uint32_t>(k_frame_allocation_max_size / sizeof(Renderer3D::ObjectRecord));

	const uint32_t Renderer3D::k_max_materials =
		static_cast<uint32_t>(k_frame_allocation_max_size / sizeof(Renderer3D::MaterialRecord));

	// ------------------------------------------------------------------------
	// Construcción
	// ------------------------------------------------------------------------

	Renderer3D::Renderer3D(Device& device, Format color_format, Format depth_format)
		: m_device(&device)
	{
		static_assert(sizeof(FrameData) == 160, "FrameData: ver los shaders de luxel_3d");
		static_assert(offsetof(FrameData, light_dir) == 64);
		static_assert(offsetof(FrameData, light_color) == 80);
		static_assert(offsetof(FrameData, ambient) == 96);
		static_assert(offsetof(FrameData, camera_pos) == 112);
		static_assert(offsetof(FrameData, fog_color) == 128);
		static_assert(offsetof(FrameData, fog_params) == 144);
		static_assert(sizeof(ObjectRecord) == 160, "ObjectRecord: ver los shaders de luxel_3d");
		static_assert(offsetof(ObjectRecord, normal_matrix) == 64);
		static_assert(offsetof(ObjectRecord, material_index) == 128);
		static_assert(offsetof(ObjectRecord, uv_rect) == 144);
		static_assert(sizeof(ObjectRecord) % 16 == 0, "cada registro debe empezar alineado a 16");
		static_assert(sizeof(MaterialRecord) == 48, "MaterialRecord: ver los shaders de luxel_3d");
		static_assert(offsetof(MaterialRecord, uv_scale) == 16);
		static_assert(offsetof(MaterialRecord, texture_index) == 24);
		static_assert(offsetof(MaterialRecord, sampler_index) == 28);
		static_assert(offsetof(MaterialRecord, alpha_cutoff) == 32);
		static_assert(sizeof(PushConstants) == 28);

		// Opacos, sin blending, profundidad con Less. Todos comparten el VS; el
		// tipo decide el PS y two_sided el culling: cara de atrás fuera (las
		// mallas de luxel_3d son antihorarias vistas desde fuera) o ninguna
		// (M5b). Se crean los cuatro aunque no se usen: son baratos y así
		// create_material no tiene que crear pipelines a mitad de un frame.
		static_assert(static_cast<uint32_t>(MaterialType::Unlit) * 2u + 1u < k_pipeline_count);
		GraphicsPipelineDescriptor pipeline_desc{
			.vs_byte_code  = mesh_vs_spv,
			.format        = color_format,
			.depth_format  = depth_format,
			.depth_test    = true,
			.depth_write   = true,
			.depth_compare = CompareOp::Less
		};
		for (const MaterialType type : { MaterialType::Lit, MaterialType::Unlit }) {
			pipeline_desc.ps_byte_code = type == MaterialType::Lit ? std::span<const uint32_t>(lit_ps_spv)
			                                                       : std::span<const uint32_t>(unlit_ps_spv);
			for (const bool two_sided : { false, true }) {
				pipeline_desc.cull_mode = two_sided ? CullMode::None : CullMode::Back;
				m_pipelines[pipeline_number(type, two_sided)] = device.create_graphics_pipeline(pipeline_desc);
			}
		}

		// Textura blanca 1x1 (para los materiales sin textura: textura * color
		// = color) y sampler por defecto: lineal con Repeat (en 3D la UV suele
		// pasar de 1 a propósito, como en un suelo de baldosas).
		constexpr std::array<std::byte, 4> white_pixel{
			std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xFF }
		};
		m_white_texture = device.create_texture({
			.width        = 1,
			.height       = 1,
			.format       = Format::R8G8B8A8_UNorm,
			.usage        = TextureUsage::Sampled,
			.mip_levels   = 1,
			.initial_data = white_pixel
		});
		m_default_sampler = device.create_sampler({});   // los valores por defecto: Linear + Repeat

		// El material 0 = MaterialHandle{}: Lit, blanco.
		create_material({});

		m_records.reserve(256);
		m_submissions.reserve(256);
	}

	// Aquí y no en la cabecera: destruir los vectores necesita los registros completos.
	Renderer3D::~Renderer3D() = default;

	// ------------------------------------------------------------------------
	// Materiales
	// ------------------------------------------------------------------------

	MaterialHandle Renderer3D::create_material(const MaterialDescriptor& desc)
	{
		if (m_materials.size() >= k_max_materials) {
			throw std::invalid_argument("Renderer3D::create_material: no caben más materiales");
		}
		if (desc.type != MaterialType::Lit && desc.type != MaterialType::Unlit) {
			throw std::invalid_argument("Renderer3D::create_material: MaterialType desconocido");
		}
		// Una textura sin Sampled no tiene hueco bindless (bindless_index() == 0).
		if (desc.base_texture != nullptr && !has_flag(desc.base_texture->usage(), TextureUsage::Sampled)) {
			throw std::invalid_argument("Renderer3D::create_material: la textura necesita uso Sampled");
		}
		// Escrito al revés (!(dentro)) para que NaN, que no cumple ninguna
		// comparación, también se rechace.
		if (!(desc.alpha_cutoff >= 0.0f && desc.alpha_cutoff <= 1.0f)) {
			throw std::invalid_argument("Renderer3D::create_material: alpha_cutoff debe estar en [0, 1]");
		}

		Texture& texture = desc.base_texture ? *desc.base_texture : *m_white_texture;
		Sampler& sampler = desc.sampler ? *desc.sampler : *m_default_sampler;

		// Validado todo: a partir de aquí solo puede fallar la memoria, y los dos
		// vectores siguen paralelos.
		m_material_records.push_back(MaterialRecord{
			.base_color    = { srgb_to_linear(desc.base_color.x), srgb_to_linear(desc.base_color.y),
			                   srgb_to_linear(desc.base_color.z), desc.base_color.w },
			.uv_scale      = { desc.uv_scale.x, desc.uv_scale.y },
			.texture_index = texture.bindless_index(),
			.sampler_index = sampler.bindless_index(),
			.alpha_cutoff  = desc.alpha_cutoff,
			.padding       = {}
		});
		m_materials.push_back(Material{ pipeline_number(desc.type, desc.two_sided), Ref<Texture>(&texture),
		                                Ref<Sampler>(&sampler) });
		return MaterialHandle{ static_cast<uint32_t>(m_materials.size() - 1) };
	}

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
		m_camera_position = {};
		m_fog = {};   // sin la cámara, sin niebla
		m_records.clear();
		m_submissions.clear();
	}

	void Renderer3D::begin(Frame& frame, const Camera3D& camera, const DirectionalLight& light, const Fog& fog)
	{
		// Se valida ANTES de abrir el lote: si lanza, no queda nada a medias.
		const bool finite = std::isfinite(fog.start) && std::isfinite(fog.end) && std::isfinite(fog.color.x)
		                 && std::isfinite(fog.color.y) && std::isfinite(fog.color.z);
		const bool off = fog.start == 0.0f && fog.end == 0.0f;
		if (!finite || !(off || (fog.start >= 0.0f && fog.end > fog.start))) {
			throw std::invalid_argument("Renderer3D::begin: niebla no válida (0 <= start < end, o las dos a 0 para apagarla)");
		}
		begin(frame, camera.view_proj_matrix(), light);
		m_camera_position = camera.position();
		m_fog = fog;
	}

	void Renderer3D::submit(const Mesh& mesh, const math::Matrix4x4& model, MaterialHandle material, const UvRect& uv_rect)
	{
		if (m_frame == nullptr) {
			throw std::logic_error("Renderer3D::submit: fuera de begin()/end()");
		}
		if (material.index >= m_materials.size()) {
			throw std::invalid_argument("Renderer3D::submit: el material no es de este renderer");
		}
		const std::array<float, 4> uv = { uv_rect.min.x, uv_rect.min.y, uv_rect.max.x, uv_rect.max.y };
		if (!std::ranges::all_of(uv, [](float v) { return std::isfinite(v); })) {
			throw std::invalid_argument("Renderer3D::submit: UvRect con valores no finitos");
		}

		// La matriz de normales se calcula aquí (CPU, una vez por objeto) en vez
		// de en el VS (GPU, una vez por vértice): invertir una 4x4 no es barato.
		m_records.push_back(ObjectRecord{
			.model          = model.m,
			.normal_matrix  = model.Inverted().Transposed().m,
			.material_index = material.index,
			.padding        = {},
			.uv_rect        = uv
		});
		m_submissions.push_back({ &mesh, m_materials[material.index].pipeline });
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
		m_last_pipeline_bind_count = 0;
		if (object_count == 0) {
			return;
		}

		// 1) Orden de dibujo: por pipeline y malla (estable). Los registros se
		//    copian en ese orden, así el registro i de un trozo es el del draw i.
		std::vector<detail::DrawKey> keys;
		keys.reserve(object_count);
		for (const Submission& sub : m_submissions) {
			keys.push_back({ sub.pipeline, reinterpret_cast<std::uintptr_t>(sub.mesh) });
		}
		std::vector<uint32_t> order;
		detail::order_draws(keys, order);
		if (order.size() != object_count) {
			throw std::logic_error("Renderer3D::end: order_draws no ha devuelto un índice por envío");
		}
		m_sorted_records.clear();
		m_sorted_records.reserve(object_count);
		for (const uint32_t i : order) {
			m_sorted_records.push_back(m_records[i]);
		}

		// 2) Los datos del lote, una vez: luz y cámara, y la tabla de materiales.
		const float light_length = m_light.direction.length();
		const math::Vector3f light_dir = light_length > 0.0f ? m_light.direction * (1.0f / light_length) : math::Vector3f{};
		// Niebla: se sube 1 / (end - start) ya calculado, así el PS hace
		// saturate((d - start) * inv_range) sin dividir, y apagada es
		// inv_range = 0 (la mezcla sale 0 siempre, sin un "if" en el shader).
		const bool fog_on = m_fog.end > m_fog.start;
		const float fog_inv_range = fog_on ? 1.0f / (m_fog.end - m_fog.start) : 0.0f;
		const FrameData frame_data{
			.view_proj   = m_view_proj.m,
			.light_dir   = to_array(light_dir),
			.light_color = to_array(m_light.color),
			.ambient     = to_array(m_light.ambient),
			.camera_pos  = to_array(m_camera_position, 1.0f),
			.fog_color   = { srgb_to_linear(m_fog.color.x), srgb_to_linear(m_fog.color.y), srgb_to_linear(m_fog.color.z), 0.0f },
			.fog_params  = { m_fog.start, fog_inv_range, 0.0f, 0.0f }
		};
		const BufferAllocation frame_allocation = frame.allocate(std::as_bytes(std::span(&frame_data, 1)));
		const BufferAllocation materials_allocation =
			frame.allocate(std::as_bytes(std::span<const MaterialRecord>(m_material_records)));

		// 3) Los registros, en trozos de como mucho k_max_objects_per_allocation
		//    (una reserva del asignador por frame es de 1 MB como mucho). Con
		//    menos de ~7.000 objetos el bucle de fuera da una sola vuelta.
		CommandList& commands = frame.commands();
		const std::span<const ObjectRecord> records = m_sorted_records;
		const Mesh* bound_mesh = nullptr;                  // no reenlazar el index buffer si se repite la malla
		const GraphicsPipeline* bound_pipeline = nullptr;  // ni el pipeline si se repite
		for (uint32_t first = 0; first < object_count; first += k_max_objects_per_allocation)
		{
			const uint32_t count = std::min(k_max_objects_per_allocation, object_count - first);
			const BufferAllocation chunk = frame.allocate(std::as_bytes(records.subspan(first, count)));

			for (uint32_t i = first; i < first + count; ++i)
			{
				const Submission& sub = m_submissions[order[i]];

				GraphicsPipeline& pipeline = *m_pipelines[sub.pipeline];
				if (&pipeline != bound_pipeline) {
					commands.bind_pipeline(pipeline);
					bound_pipeline = &pipeline;
					++m_last_pipeline_bind_count;
				}
				if (sub.mesh != bound_mesh) {
					commands.bind_index_buffer(sub.mesh->indices(), IndexType::Uint32);
					bound_mesh = sub.mesh;
				}

				const PushConstants push_constants{
					.frame_slot       = frame_allocation.slot_index,
					.frame_offset     = frame_allocation.offset,
					.objects_slot     = chunk.slot_index,
					.object_offset    = chunk.offset + (i - first) * static_cast<uint32_t>(sizeof(ObjectRecord)),
					.vertices_slot    = sub.mesh->vertices().bindless_index(),
					.materials_slot   = materials_allocation.slot_index,
					.materials_offset = materials_allocation.offset
				};
				commands.bind_constants(std::as_bytes(std::span(&push_constants, 1)));
				commands.draw_indexed(sub.mesh->index_count());
				++m_last_draw_count;
			}
		}
	}
}
