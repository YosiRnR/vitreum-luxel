#include "vulkan_mipmaps.h"

namespace luxel::vulkan
{
	vk::ImageMemoryBarrier2 mip_level_barrier(
		vk::Image image, uint32_t level,
		vk::ImageLayout old_layout, vk::ImageLayout new_layout,
		vk::PipelineStageFlags2 src_stage, vk::AccessFlags2 src_access,
		vk::PipelineStageFlags2 dst_stage, vk::AccessFlags2 dst_access)
	{
		return vk::ImageMemoryBarrier2{
			.srcStageMask        = src_stage,
			.srcAccessMask       = src_access,
			.dstStageMask        = dst_stage,
			.dstAccessMask       = dst_access,
			.oldLayout           = old_layout,
			.newLayout           = new_layout,
			.srcQueueFamilyIndex = vk::QueueFamilyIgnored,
			.dstQueueFamilyIndex = vk::QueueFamilyIgnored,
			.image               = image,
			.subresourceRange = {
				.aspectMask     = vk::ImageAspectFlagBits::eColor,
				.baseMipLevel   = level,
				.levelCount     = 1,
				.baseArrayLayer = 0,
				.layerCount     = 1
			}
		};
	}

	void record_mip_generation(const vk::raii::CommandBuffer& command, vk::Image image,
	                           uint32_t width, uint32_t height, uint32_t mip_levels)
	{
		// Cada vuelta, con el nivel i-1 (prev_level) y el i (level):
		//  1. i-1: TransferDst -> TransferSrc, esperando a su ESCRITURA (la copia
		//     o el blit anterior) antes de LEERLO (lectura tras escritura).
		//  2. Blit de i-1 a i, a la mitad (mip_extent), con filtro lineal: el
		//     promedio de los texels que se juntan.
		//  3. i-1 ya no se toca más: a ShaderReadOnly para el PS.
		// El último nivel se escribe pero nunca se lee: su barrera va al final,
		// desde TransferDst. (Mejora posible: la barrera 3 de una vuelta y la 1
		// de la siguiente caen en el mismo sitio y podrían ir en un solo
		// DependencyInfo con dos barreras.)
		for (uint32_t level = 1; level < mip_levels; ++level)
		{
			const uint32_t prev_level = level - 1;

			const vk::ImageMemoryBarrier2 to_src = mip_level_barrier(
				image, prev_level,
				vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eTransferSrcOptimal,
				vk::PipelineStageFlagBits2::eTransfer, vk::AccessFlagBits2::eTransferWrite,
				vk::PipelineStageFlagBits2::eTransfer, vk::AccessFlagBits2::eTransferRead);

			command.pipelineBarrier2(vk::DependencyInfo{
				.imageMemoryBarrierCount = 1,
				.pImageMemoryBarriers = &to_src
			});

			const auto src_w = static_cast<int32_t>(mip_extent(width, prev_level));
			const auto src_h = static_cast<int32_t>(mip_extent(height, prev_level));
			const auto dst_w = static_cast<int32_t>(mip_extent(width, level));
			const auto dst_h = static_cast<int32_t>(mip_extent(height, level));

			const vk::ImageBlit2 region{
				.srcSubresource = {
					.aspectMask = vk::ImageAspectFlagBits::eColor,
					.mipLevel = prev_level,
					.baseArrayLayer = 0,
					.layerCount = 1
				},
				.srcOffsets = { { vk::Offset3D{ 0, 0, 0 }, vk::Offset3D{ src_w, src_h, 1 } } },
				.dstSubresource = {
					.aspectMask = vk::ImageAspectFlagBits::eColor,
					.mipLevel = level,
					.baseArrayLayer = 0,
					.layerCount = 1
				},
				.dstOffsets = { { vk::Offset3D{ 0, 0, 0 }, vk::Offset3D{ dst_w, dst_h, 1 } } }
			};

			command.blitImage2(vk::BlitImageInfo2{
				.srcImage = image,
				.srcImageLayout = vk::ImageLayout::eTransferSrcOptimal,
				.dstImage = image,
				.dstImageLayout = vk::ImageLayout::eTransferDstOptimal,
				.regionCount = 1,
				.pRegions = &region,
				.filter = vk::Filter::eLinear
			});

			const vk::ImageMemoryBarrier2 to_shader_read = mip_level_barrier(
				image, prev_level,
				vk::ImageLayout::eTransferSrcOptimal, vk::ImageLayout::eShaderReadOnlyOptimal,
				vk::PipelineStageFlagBits2::eTransfer, vk::AccessFlagBits2::eTransferRead,
				vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderRead);

			command.pipelineBarrier2(vk::DependencyInfo{
				.imageMemoryBarrierCount = 1,
				.pImageMemoryBarriers = &to_shader_read
			});
		}

		const vk::ImageMemoryBarrier2 last_to_shader_read = mip_level_barrier(
			image, mip_levels - 1,
			vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal,
			vk::PipelineStageFlagBits2::eTransfer, vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderRead);

		command.pipelineBarrier2(vk::DependencyInfo{
			.imageMemoryBarrierCount = 1,
			.pImageMemoryBarriers = &last_to_shader_read
		});
	}

} // namespace luxel::vulkan
