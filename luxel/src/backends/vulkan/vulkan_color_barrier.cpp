#include "vulkan_color_barrier.h"

namespace luxel::vulkan
{
	// R5d (escrita por el usuario): espera a las escrituras de color de las
	// pasadas anteriores antes de cargar/escribir; el layout no cambia (con
	// Undefined el driver podría tirar lo que dibujó la pasada 3D).
	vk::ImageMemoryBarrier2 color_attachment_barrier(vk::Image image)
	{
		using enum vk::PipelineStageFlagBits2;

		return vk::ImageMemoryBarrier2{
			.srcStageMask  = eColorAttachmentOutput,
			.srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
			.dstStageMask  = eColorAttachmentOutput,
			.dstAccessMask = vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite,
			.oldLayout     = vk::ImageLayout::eColorAttachmentOptimal,
			.newLayout     = vk::ImageLayout::eColorAttachmentOptimal,
			.srcQueueFamilyIndex = vk::QueueFamilyIgnored,
			.dstQueueFamilyIndex = vk::QueueFamilyIgnored,
			.image            = image,
			.subresourceRange = { vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1 }
		};
	}

} // namespace luxel::vulkan
