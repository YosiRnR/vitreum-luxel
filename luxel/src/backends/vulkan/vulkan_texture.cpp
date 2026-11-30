#include <luxel/types.h>
#include <luxel/texture.h>
#include "vulkan_texture.h"
#include "vulkan_common.h"
#include "vulkan_device.h"
#include "vulkan_format.h"
#include "vulkan_mipmaps.h"
#include "vulkan_staging_buffer.h"
#include "vulkan_texture_usage.h"
#include <span>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <stdexcept>

namespace luxel::vulkan
{
	VulkanTexture::VulkanTexture(const Ref<VulkanDevice>& vk_device, const TextureDescriptor& texture_desc)
		: Texture(texture_desc.width, texture_desc.height, texture_desc.format, texture_desc.mip_levels, texture_desc.usage)
		, m_ref_device(vk_device)
		, m_bindless_table(&vk_device->bindless_table())
	{
		// Image. Con mipmaps, cada nivel se LEE para generar el siguiente (blit):
		// la imagen también tiene que ser origen de transferencias.
		vk::ImageUsageFlags image_usage = to_vk_image_usage(texture_desc.usage);
		if (texture_desc.mip_levels > 1) {
			image_usage |= vk::ImageUsageFlagBits::eTransferSrc;
		}
		vk::ImageCreateInfo image_info{
			.imageType     = vk::ImageType::e2D,
			.format        = to_vk_format(texture_desc.format),
			.extent        = { texture_desc.width, texture_desc.height, 1 },
			.mipLevels     = texture_desc.mip_levels,
			.arrayLayers   = 1,
			.samples       = vk::SampleCountFlagBits::e1,
			.tiling        = vk::ImageTiling::eOptimal,
			.usage         = image_usage,
			.sharingMode   = vk::SharingMode::eExclusive,
			.initialLayout = vk::ImageLayout::eUndefined
		};
		m_image = vk::raii::Image(m_ref_device->logical_device(), image_info);

		// Memoria de la imagen
		vk::MemoryRequirements mem_requirements = m_image.getMemoryRequirements();
		vk::MemoryPropertyFlags properties      = vk::MemoryPropertyFlagBits::eDeviceLocal; // Memoria de GPU

		m_image_memory = m_ref_device->memory_allocator().allocate(mem_requirements, properties, ResourceKind::Image);
		m_image.bindMemory(m_image_memory.memory(), m_image_memory.offset());

		// ImageView
		vk::ImageViewCreateInfo view_info{
			.image    = *m_image,
			.viewType = vk::ImageViewType::e2D,
			.format   = to_vk_format(texture_desc.format),
			.subresourceRange = {
				.aspectMask     = to_vk_image_aspect(texture_desc.format),
				.baseMipLevel   = 0,
				.levelCount     = texture_desc.mip_levels,
				.baseArrayLayer = 0,
				.layerCount     = 1
			}
		};
		m_view = vk::raii::ImageView(m_ref_device->logical_device(), view_info);

		// Una textura de profundidad no lleva datos ni hueco bindless: nadie la
		// muestrea (todavía; un mapa de sombras sería Sampled | DepthAttachment).
		// Se queda en layout Undefined; la pasada que la use hace la transición.
		if (!has_flag(texture_desc.usage, TextureUsage::Sampled)) {
			return;
		}

		upload(texture_desc.initial_data);

		if (texture_desc.initial_data.size() > VulkanMemoryAllocator::k_default_block_size) {
			m_ref_device->memory_allocator().trim();
		}

		// Entrada en el SlotAllocator de Texturas
		m_slot_index = m_bindless_table->allocate_texture_slot(*m_view);
	}

	void VulkanTexture::upload(std::span<const std::byte> data)
	{
		VulkanStagingBuffer staging(*m_ref_device, data.size());
		staging.write_data(data);

		m_ref_device->submit_immediate([this, &staging](vk::raii::CommandBuffer& command)
		{
			vk::ImageMemoryBarrier2 to_transfer{
				.srcStageMask  = vk::PipelineStageFlagBits2::eNone,
				.srcAccessMask = vk::AccessFlags2{},
				.dstStageMask  = vk::PipelineStageFlagBits2::eTransfer,
				.dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
				.oldLayout     = vk::ImageLayout::eUndefined,
				.newLayout     = vk::ImageLayout::eTransferDstOptimal,
				.srcQueueFamilyIndex = vk::QueueFamilyIgnored,
				.dstQueueFamilyIndex = vk::QueueFamilyIgnored,
				.image            = *m_image,
				.subresourceRange = {
					.aspectMask     = to_vk_image_aspect(format()),
					.baseMipLevel   = 0,
					.levelCount     = mip_levels(),   // TODOS: los blits escriben en los demás
					.baseArrayLayer = 0,
					.layerCount     = 1
				}
			};

			command.pipelineBarrier2(vk::DependencyInfo{
				.imageMemoryBarrierCount = 1,
				.pImageMemoryBarriers    = &to_transfer
			});

			command.copyBufferToImage(
				*staging.buffer(),
				*m_image,
				vk::ImageLayout::eTransferDstOptimal,
				vk::BufferImageCopy{
					.bufferOffset      = 0,
					.bufferRowLength   = 0,
					.bufferImageHeight = 0,
					.imageSubresource{
						.aspectMask     = to_vk_image_aspect(format()),
						.mipLevel       = 0,
						.baseArrayLayer = 0,
						.layerCount     = 1
					},
					.imageOffset = { 0, 0, 0 },
					.imageExtent = { width(), height(), 1 }
				}
			);

			// Con mipmaps, los niveles 1..N-1 salen del 0 y la función deja
			// todos en ShaderReadOnly (hito 9b).
			if (mip_levels() > 1) {
				record_mip_generation(command, *m_image, width(), height(), mip_levels());
				return;
			}

			vk::ImageMemoryBarrier2 to_final{
				.srcStageMask  = vk::PipelineStageFlagBits2::eTransfer,
				.srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
				.dstStageMask  = vk::PipelineStageFlagBits2::eFragmentShader,
				.dstAccessMask = vk::AccessFlagBits2::eShaderRead,
				.oldLayout     = vk::ImageLayout::eTransferDstOptimal,
				.newLayout     = vk::ImageLayout::eShaderReadOnlyOptimal,
				.srcQueueFamilyIndex = vk::QueueFamilyIgnored,
				.dstQueueFamilyIndex = vk::QueueFamilyIgnored,
				.image            = *m_image,
				.subresourceRange = {
					.aspectMask     = to_vk_image_aspect(format()),
					.baseMipLevel   = 0,
					.levelCount     = 1,
					.baseArrayLayer = 0,
					.layerCount     = 1
				}
			};
			command.pipelineBarrier2(vk::DependencyInfo{
				.imageMemoryBarrierCount = 1,
				.pImageMemoryBarriers    = &to_final
			});
		});
	}

	VulkanTexture::~VulkanTexture()
	{
		if (m_slot_index > 0 && m_bindless_table) {
			m_bindless_table->free_texture_slot(m_slot_index);
		}
	}

	void VulkanTexture::on_zero_refs() const
	{
		auto* self = const_cast<VulkanTexture*>(this);

		// Sacamos el Ref del miembro a un local ANTES de encolar: ese local debe
		// ser lo ultimo que se destruye, porque si era la ultima referencia al
		// device, su destructor vaciara la cola y hara delete de "this".
		Ref<VulkanDevice> device = std::move(self->m_ref_device);
		device->enqueue_destroy(self);
	}

} // namespace luxel::vulkan