#pragma once

#include <luxel/types.h>
#include <cstdint>
#include <cstddef>
#include <span>

namespace luxel
{
	struct ClearColor
	{
		float r;
		float g;
		float b;
		float a;
	};

	class GraphicsPipeline;
	class Buffer;
	class Texture;

	struct RenderingDescriptor
	{
		ClearColor clear;

		// Opcional. Textura con TextureUsage::DepthAttachment del MISMO tamaño
		// que la swapchain; se limpia a clear_depth al empezar la pasada y su
		// contenido no se conserva al acabar. Si el tamaño de la ventana cambia,
		// la aplicación la vuelve a crear.
		Texture* depth{ nullptr };
		float clear_depth{ 1.0f };
	};

	class CommandList
	{
	public:
		virtual ~CommandList() = default;

		virtual void begin_rendering(const RenderingDescriptor&) = 0;
		virtual void end_rendering() = 0;

		virtual void bind_pipeline(GraphicsPipeline&) = 0;
		virtual void draw(uint32_t num_vertices) = 0;
		virtual void bind_constants(std::span<const std::byte>) = 0; // Tamaño máximo 128 bytes y además debe ser múltiplo de 4
		virtual void bind_index_buffer(Buffer&, IndexType) = 0;
		virtual void draw_indexed(uint32_t index_count) = 0;
	};

} // namespace luxel
