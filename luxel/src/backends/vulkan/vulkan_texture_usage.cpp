#include "vulkan_texture_usage.h"

namespace luxel::vulkan
{
	vk::ImageUsageFlags to_vk_image_usage(TextureUsage usage)
	{
		vk::ImageUsageFlags flags{};

		if (has_flag(usage, TextureUsage::Sampled)) {
			flags |= vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst;
		}

		if (has_flag(usage, TextureUsage::DepthAttachment)) {
			flags |= vk::ImageUsageFlagBits::eDepthStencilAttachment;
		}

		return flags;
	}

	vk::ImageAspectFlags to_vk_image_aspect(Format format)
	{
		vk::ImageAspectFlags flags{};

		if (Format::B8G8R8A8_UNorm == format ||
			Format::B8G8R8A8_SRGB  == format ||
			Format::R8G8B8A8_UNorm == format ||
			Format::R8G8B8A8_SRGB  == format)
		{
			flags |= vk::ImageAspectFlagBits::eColor;
		}

		if (Format::D24_UNorm_S8_UInt == format ||
			Format::D32_Float         == format)
		{
			flags |= vk::ImageAspectFlagBits::eDepth;

			if (has_stencil(format)) {
				flags |= vk::ImageAspectFlagBits::eStencil;
			}
		}

		return flags;
	}

} // namespace luxel::vulkan
