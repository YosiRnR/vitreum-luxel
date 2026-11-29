#include "vulkan_graphics_pipeline.h"
#include "vulkan_format.h"
#include "vulkan_depth.h"
#include <luxel/device.h>
#include <utility>
#include <cstdint>
#include <cassert>
#include <string>
#include <array>
#include <span>

namespace luxel::vulkan
{
	namespace
	{
		vk::PrimitiveTopology to_vk_topology(PrimitiveTopology topology)
		{
			switch (topology)
			{
			case PrimitiveTopology::TriangleStrip: return vk::PrimitiveTopology::eTriangleStrip;
			case PrimitiveTopology::LineList:      return vk::PrimitiveTopology::eLineList;
			case PrimitiveTopology::LineStrip:     return vk::PrimitiveTopology::eLineStrip;
			case PrimitiveTopology::PointList:     return vk::PrimitiveTopology::ePointList;
			case PrimitiveTopology::TriangleList:
			default:                               return vk::PrimitiveTopology::eTriangleList;
			}
		}

		vk::raii::ShaderModule build_shader_module(const Ref<VulkanDevice>& vk_device, std::span<const uint32_t> byte_code)
		{
			vk::ShaderModuleCreateInfo vs_shader_info{
				.codeSize = byte_code.size() * 4, // Tamaño en bytes
				.pCode    = byte_code.data()
			};
			return vk::raii::ShaderModule(vk_device->logical_device(), vs_shader_info);
		}

		vk::PipelineColorBlendAttachmentState to_vk_blend(BlendMode blend_mode)
		{
			vk::PipelineColorBlendAttachmentState result{
				.blendEnable    = blend_mode != BlendMode::Opaque ? vk::True : vk::False,
				.colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
				                  vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
			};
			switch (blend_mode)
			{
			case BlendMode::Alpha:
				result.srcColorBlendFactor = vk::BlendFactor::eSrcAlpha;
				result.dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
				result.colorBlendOp        = vk::BlendOp::eAdd;
				result.srcAlphaBlendFactor = vk::BlendFactor::eOne;
				result.dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
				result.alphaBlendOp        = vk::BlendOp::eAdd;
				return result;

			case BlendMode::PremultipliedAlpha:
				result.srcColorBlendFactor = vk::BlendFactor::eOne;
				result.dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
				result.colorBlendOp        = vk::BlendOp::eAdd;
				result.srcAlphaBlendFactor = vk::BlendFactor::eOne;
				result.dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
				result.alphaBlendOp        = vk::BlendOp::eAdd;
				return result;

			case BlendMode::Additive:
				result.srcColorBlendFactor = vk::BlendFactor::eSrcAlpha;
				result.dstColorBlendFactor = vk::BlendFactor::eOne;
				result.colorBlendOp        = vk::BlendOp::eAdd;
				result.srcAlphaBlendFactor = vk::BlendFactor::eOne;
				result.dstAlphaBlendFactor = vk::BlendFactor::eOne;
				result.alphaBlendOp        = vk::BlendOp::eAdd;
				return result;

			case BlendMode::Opaque:
				return result;
			}

			assert(false && "¡¡Warning!! Valor de enumeración de BlendMode no válido");
			return result;
		}

		vk::CullModeFlags to_vk_cull_mode(CullMode cull_mode)
		{
			switch (cull_mode)
			{
			case CullMode::None:  return vk::CullModeFlagBits::eNone;
			case CullMode::Back:  return vk::CullModeFlagBits::eBack;
			case CullMode::Front: return vk::CullModeFlagBits::eFront;
			}

			assert(false && "Valor de CullMode no válido");
			return vk::CullModeFlagBits::eNone;
		}

	} // namespace

	VulkanGraphicsPipeline::VulkanGraphicsPipeline(const Ref<VulkanDevice>& vk_device, const GraphicsPipelineDescriptor& desc)
		: m_ref_device(vk_device)
		, m_depth_format(desc.depth_format)
	{
		// Shader Modules
		auto vs_module = build_shader_module(vk_device, desc.vs_byte_code);
		auto ps_module = build_shader_module(vk_device, desc.ps_byte_code);
		std::string vs_entry_name{ desc.vs_entry_name };
		std::string ps_entry_name{ desc.ps_entry_name };

		// Shader Stages
		const vk::PipelineShaderStageCreateInfo stages[] = {
			vk::PipelineShaderStageCreateInfo{
				.stage = vk::ShaderStageFlagBits::eVertex,
				.module = vs_module,
				.pName  = vs_entry_name.c_str()
			},
			vk::PipelineShaderStageCreateInfo{
				.stage = vk::ShaderStageFlagBits::eFragment,
				.module = ps_module,
				.pName  = ps_entry_name.c_str()
			}
		};

		// Vertex State
		vk::PipelineVertexInputStateCreateInfo vertex_input_info{
		};

		// Input Assembly
		vk::PipelineInputAssemblyStateCreateInfo input_assembly{
			.topology               = to_vk_topology(desc.topology),
			.primitiveRestartEnable = vk::False
		};

		// Viewport, scissor y dinámicos: no dependen del tamaño del swapchain.
		vk::PipelineViewportStateCreateInfo viewport_state{
			.viewportCount = 1,
			.scissorCount  = 1
		};
		const std::array dynamic_states{
			vk::DynamicState::eViewport,
			vk::DynamicState::eScissor
		};
		vk::PipelineDynamicStateCreateInfo dynamic_state{
			.dynamicStateCount = static_cast<uint32_t>(dynamic_states.size()),
			.pDynamicStates    = dynamic_states.data()
		};

		// Rasterización
		vk::PipelineRasterizationStateCreateInfo rasterization{
			.depthClampEnable        = vk::False,
			.rasterizerDiscardEnable = vk::False,
			.polygonMode             = vk::PolygonMode::eFill,
			.cullMode                = to_vk_cull_mode(desc.cull_mode),
			// Contrato de luxel: cara frontal = antihoraria vista en pantalla
			// (NDC con +Y arriba). Vulkan calcula el sentido en coordenadas del
			// framebuffer, DESPUÉS del viewport invertido, que ya pone la imagen
			// derecha en pantalla; así que "antihorario en pantalla" es
			// eCounterClockwise. Se comprueba con un cubo en R5d.
			.frontFace               = vk::FrontFace::eCounterClockwise,
			.depthBiasEnable         = vk::False,
			.lineWidth               = 1.0f
		};
		
		// Multisampling
		vk::PipelineMultisampleStateCreateInfo multisampling{
			.sampleShadingEnable = vk::False
		};

		// Color blend
		vk::PipelineColorBlendAttachmentState color_blend_attachment{ to_vk_blend(desc.blend_mode) };

		vk::PipelineColorBlendStateCreateInfo color_blend{
			.logicOpEnable   = vk::False,
			.attachmentCount = 1,
			.pAttachments    = &color_blend_attachment
		};

		// Pipeline Rendering
		// Profundidad (con depth_format Undefined, el estado queda apagado)
		const vk::PipelineDepthStencilStateCreateInfo depth_stencil = to_vk_depth_stencil_state(desc);

		const vk::Format color_format = to_vk_format(desc.format);
		const vk::Format depth_format = to_vk_format(desc.depth_format);   // Undefined -> eUndefined
		vk::PipelineRenderingCreateInfo rendering_info{
			.colorAttachmentCount    = 1,
			.pColorAttachmentFormats = &color_format,
			.depthAttachmentFormat   = depth_format,
			.stencilAttachmentFormat = has_stencil(desc.depth_format) ? depth_format : vk::Format::eUndefined
		};

		// Graphics Pipeline
		vk::GraphicsPipelineCreateInfo pipeline_info{
			.pNext      = &rendering_info,
			.stageCount = 2,
			.pStages    = stages,
			.pVertexInputState   = &vertex_input_info,
			.pInputAssemblyState = &input_assembly,
			.pViewportState      = &viewport_state,
			.pRasterizationState = &rasterization,
			.pMultisampleState   = &multisampling,
			.pDepthStencilState  = &depth_stencil,
			.pColorBlendState    = &color_blend,
			.pDynamicState       = &dynamic_state,
			.layout              = *m_ref_device->bindless_table().pipeline_layout()
		};
		m_pipeline = vk::raii::Pipeline(m_ref_device->logical_device(), nullptr, pipeline_info);
	}

	void VulkanGraphicsPipeline::on_zero_refs() const
	{
		auto* self = const_cast<VulkanGraphicsPipeline*>(this);

		// Sacamos el Ref del miembro a un local ANTES de encolar: ese local debe
		// ser lo ultimo que se destruye, porque si era la ultima referencia al
		// device, su destructor vaciara la cola y hara delete de "this".
		luxel::Ref<luxel::Device> device = std::move(self->m_ref_device);
		static_cast<luxel::vulkan::VulkanDevice*>(device.get())->enqueue_destroy(self);
	}

} // namespace luxel::vulkan
