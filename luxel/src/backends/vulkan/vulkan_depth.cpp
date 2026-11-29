#include "vulkan_depth.h"
#include "vulkan_texture_usage.h"

namespace luxel::vulkan
{
	namespace
	{
		vk::CompareOp to_vk_compare_op(CompareOp compare_op)
		{
			switch (compare_op)
			{
			case CompareOp::Never:        return vk::CompareOp::eNever;
			case CompareOp::Always:       return vk::CompareOp::eAlways;
			case CompareOp::Equal:        return vk::CompareOp::eEqual;
			case CompareOp::NotEqual:     return vk::CompareOp::eNotEqual;
			case CompareOp::Less:         return vk::CompareOp::eLess;
			case CompareOp::LessEqual:    return vk::CompareOp::eLessOrEqual;
			case CompareOp::Greater:      return vk::CompareOp::eGreater;
			case CompareOp::GreaterEqual: return vk::CompareOp::eGreaterOrEqual;
			}

			return vk::CompareOp::eNever;
		}

	} // namespace

	// R5b, POR ESCRIBIR (usuario). Hasta entonces: profundidad apagada y una
	// barrera que no hace nada (la validación se quejará en cuanto se use).

	vk::PipelineDepthStencilStateCreateInfo to_vk_depth_stencil_state(const GraphicsPipelineDescriptor& desc)
	{
		return vk::PipelineDepthStencilStateCreateInfo{
			.depthTestEnable  = desc.depth_test  ? vk::True : vk::False,
			.depthWriteEnable = desc.depth_write ? vk::True : vk::False,
			.depthCompareOp   = to_vk_compare_op(desc.depth_compare)
		};
	}

	vk::ImageMemoryBarrier2 depth_attachment_barrier(vk::Image image, Format format)
	{
		using enum vk::PipelineStageFlagBits2;

		// La prueba de profundidad ocurre en los estados eEarlyFragmentTests y eLateFragmentTests creo
		// No conservamos el contenido previo porque se limpia la empezar la pasada
		return vk::ImageMemoryBarrier2{
			.srcStageMask     = eEarlyFragmentTests | eLateFragmentTests,
			.srcAccessMask    = vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
			.dstStageMask     = eEarlyFragmentTests | eLateFragmentTests,
			.dstAccessMask    = vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
			.oldLayout        = vk::ImageLayout::eUndefined,
			.newLayout        = depth_attachment_layout(format),
			.srcQueueFamilyIndex = vk::QueueFamilyIgnored,
			.dstQueueFamilyIndex = vk::QueueFamilyIgnored,
			.image            = image,
			.subresourceRange = { to_vk_image_aspect(format), 0, 1, 0, 1 }
		};
	}

} // namespace luxel::vulkan
