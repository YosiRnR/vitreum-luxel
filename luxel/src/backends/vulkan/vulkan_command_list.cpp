#include "vulkan_command_list.h"
#include <luxel/types.h>
#include <luxel/flags.h>
#include <luxel/command_list.h>
#include <luxel/buffer.h>
#include <luxel/graphics_pipeline.h>
#include "vulkan_bindless_table.h"
#include "vulkan_graphics_pipeline.h"
#include "vulkan_buffer.h"
#include "vulkan_texture.h"
#include "vulkan_depth.h"
#include "vulkan_color_barrier.h"
#include <luxel/texture.h>
#include "vulkan_common.h"
#include <stdexcept>
#include <cstdint>
#include <cassert>
#include <cstddef>
#include <format>
#include <span>

namespace luxel::vulkan
{
	namespace
	{
		vk::IndexType to_vk_index_type(IndexType index_type)
		{
			switch (index_type)
			{
			case IndexType::Uint16: return vk::IndexType::eUint16;
			case IndexType::Uint32: return vk::IndexType::eUint32;
			}

			return vk::IndexType::eUint16;
		}

	} // namespace 

	void VulkanCommandList::reset(vk::raii::CommandBuffer& cmd_buffer,
		                          vk::Image image, const vk::raii::ImageView& view,
		                          vk::Extent2D extent,
		                          vk::PipelineLayout pipeline_layout)
	{
		m_command_buffer  = &cmd_buffer;
		m_image           = image;
		m_image_view      = &view;
		m_extent          = extent;
		m_pipeline_layout = pipeline_layout;
	}

	void VulkanCommandList::begin_rendering(const RenderingDescriptor& desc)
	{
		assert(m_command_buffer != nullptr);

		vk::RenderingAttachmentInfo color_attachment{
			.imageView   = **m_image_view,
			.imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
			.loadOp      = desc.color_load == LoadOp::Load ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear,
			.storeOp     = vk::AttachmentStoreOp::eStore,
			.clearValue  = vk::ClearColorValue{ desc.clear.r, desc.clear.g, desc.clear.b, desc.clear.a }
		};

		vk::RenderingInfo rendering_info{
			.renderArea           = vk::Rect2D{ .offset = { 0, 0 }, .extent = m_extent },
			.layerCount           = 1,
			.colorAttachmentCount = 1,
			.pColorAttachments    = &color_attachment
		};

		// Profundidad (opcional). Se comprueba todo ANTES de grabar nada.
		vk::RenderingAttachmentInfo depth_attachment{};
		m_pass_depth_format = Format::Undefined;
		if (desc.depth != nullptr)
		{
			const auto& depth = static_cast<const VulkanTexture&>(*desc.depth);
			if (!has_flag(depth.usage(), TextureUsage::DepthAttachment)) {
				throw std::invalid_argument("RenderingDescriptor::depth debe ser una textura DepthAttachment");
			}
			if (depth.width() != m_extent.width || depth.height() != m_extent.height) {
				throw std::invalid_argument(std::format(
					"La textura de profundidad ({}x{}) no tiene el tamaño de la swapchain ({}x{}); hay que recrearla al redimensionar",
					depth.width(), depth.height(), m_extent.width, m_extent.height));
			}

			const vk::ImageMemoryBarrier2 barrier = depth_attachment_barrier(depth.image(), depth.format());
			m_command_buffer->pipelineBarrier2(vk::DependencyInfo{
				.imageMemoryBarrierCount = 1,
				.pImageMemoryBarriers    = &barrier
			});

			depth_attachment = vk::RenderingAttachmentInfo{
				.imageView   = *depth.view(),
				.imageLayout = depth_attachment_layout(depth.format()),
				.loadOp      = vk::AttachmentLoadOp::eClear,
				.storeOp     = vk::AttachmentStoreOp::eDontCare,   // nadie la lee después de la pasada
				.clearValue  = vk::ClearDepthStencilValue{ desc.clear_depth, 0 }
			};
			rendering_info.pDepthAttachment = &depth_attachment;
			if (has_stencil(depth.format())) {
				// Con D24S8 la parte de stencil también es un adjunto (la misma vista).
				rendering_info.pStencilAttachment = &depth_attachment;
			}
			m_pass_depth_format = depth.format();
		}

		// Color: esperar a lo que escribieran las pasadas anteriores de este frame.
		const vk::ImageMemoryBarrier2 color_barrier = color_attachment_barrier(m_image);
		m_command_buffer->pipelineBarrier2(vk::DependencyInfo{
			.imageMemoryBarrierCount = 1,
			.pImageMemoryBarriers    = &color_barrier
		});

		m_command_buffer->setViewport(
			0,
			vk::Viewport{
				.x = 0.0f,
				.y = static_cast<float>(m_extent.height),
				.width  = static_cast<float>(m_extent.width),
				.height = -static_cast<float>(m_extent.height), // La Y del mundo crece hacía arriba
				.minDepth = 0.0f,
				.maxDepth = 1.0f
			}
		);

		m_command_buffer->setScissor(
			0,
			vk::Rect2D{
				.offset = { 0, 0 },
				.extent = m_extent
			}
		);

		m_command_buffer->beginRendering(rendering_info);
	}

	void VulkanCommandList::end_rendering()
	{
		assert(m_command_buffer != nullptr);

		m_command_buffer->endRendering();
	}

	void VulkanCommandList::bind_pipeline(GraphicsPipeline& pipeline)
	{
		VulkanGraphicsPipeline& vk_pipeline = static_cast<VulkanGraphicsPipeline&>(pipeline);

		// Con dynamic rendering, el formato de profundidad del pipeline debe ser el
		// de la pasada; si no, la validación da un error poco claro al dibujar.
		if (vk_pipeline.depth_format() != m_pass_depth_format) {
			throw std::logic_error(m_pass_depth_format == Format::Undefined
				? "El pipeline tiene depth_format pero la pasada no tiene textura de profundidad"
				: "La pasada tiene profundidad y el pipeline no tiene ese mismo depth_format");
		}

		m_command_buffer->bindPipeline(vk::PipelineBindPoint::eGraphics, vk_pipeline.pipeline());
	}

	void VulkanCommandList::draw(uint32_t num_vertices)
	{
		assert(m_command_buffer != nullptr);

		m_command_buffer->draw(num_vertices, 1, 0, 0);
	}

	void VulkanCommandList::bind_constants(std::span<const std::byte> data)
	{
		assert(m_command_buffer != nullptr);

		if (data.size() == 0 || data.size() % 4 != 0 || data.size() > VulkanBindlessTable::k_push_constant_range.size) {
			throw std::runtime_error(std::format("Buffer de Push Constants incompatible. Debe cumplir (tamaño > 0, múltiplo de 4, máximo {})", VulkanBindlessTable::k_push_constant_range.size));
		}

		m_command_buffer->pushConstants(
			m_pipeline_layout,
			VulkanBindlessTable::k_push_constant_range.stageFlags,
			VulkanBindlessTable::k_push_constant_range.offset,
			static_cast<uint32_t>(data.size()),
			data.data()
		);
	}

	void VulkanCommandList::bind_index_buffer(Buffer& index_buffer, IndexType index_type)
	{
		assert(m_command_buffer != nullptr);

		if (!has_flag(index_buffer.usage(), BufferUsage::Index)) {
			throw std::runtime_error("El buffer que se intenta utilizar como Index Buffer, no está creado con el tipo de BufferUsage::Index");
		}

		VulkanBuffer& vk_buffer = static_cast<VulkanBuffer&>(index_buffer);

		m_command_buffer->bindIndexBuffer(vk_buffer.buffer(), 0, to_vk_index_type(index_type));
	}

	void VulkanCommandList::draw_indexed(uint32_t index_count)
	{
		assert(m_command_buffer != nullptr);

		m_command_buffer->drawIndexed(index_count, 1, 0, 0, 0);
	}

} // namespace luxel::vulkan
