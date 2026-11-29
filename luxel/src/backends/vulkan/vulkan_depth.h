#pragma once

#include <luxel/types.h>
#include <luxel/graphics_pipeline.h>
#include "vulkan_common.h"

namespace luxel::vulkan
{
	// R5b: las dos piezas de la profundidad que dependen de entender Vulkan.

	// Layout de la textura durante la pasada (lo usa begin_rendering en el
	// adjunto; la barrera debe dejarla justo en este).
	inline vk::ImageLayout depth_attachment_layout(Format format)
	{
		return has_stencil(format) ? vk::ImageLayout::eDepthStencilAttachmentOptimal
		                           : vk::ImageLayout::eDepthAttachmentOptimal;
	}

	// Estado de profundidad del pipeline a partir del descriptor (ya validado).
	//  - depth_test  -> depthTestEnable;  depth_write -> depthWriteEnable;
	//  - depth_compare -> depthCompareOp (traducir CompareOp a vk::CompareOp);
	//  - sin "depth bounds" ni stencil.
	// Con depth_test a false da igual lo que valga la comparación, pero OJO:
	// ¿escribe Vulkan la profundidad si el test está apagado? (busca en la
	// especificación qué pasa con depthWriteEnable cuando depthTestEnable es
	// false; la validación de create_graphics_pipeline ya rechaza ese caso).
	vk::PipelineDepthStencilStateCreateInfo to_vk_depth_stencil_state(const GraphicsPipelineDescriptor& desc);

	// Barrera que deja la textura de profundidad lista para la pasada:
	// layout de adjunto de profundidad y la memoria sincronizada.
	//
	// El acertijo: hay UNA textura de profundidad y DOS frames en vuelo. Cuando
	// el frame N empieza a limpiarla, el frame N-1 puede seguir en la GPU
	// escribiendo en ella. ¿Qué etapas y qué accesos del frame anterior hay que
	// esperar (src) antes de las etapas y accesos de esta pasada (dst)?
	// Pistas:
	//  - La profundidad se lee y escribe en eEarlyFragmentTests y en
	//    eLateFragmentTests (el "clear" del loadOp cuenta como escritura).
	//  - oldLayout puede ser Undefined: no conservamos el contenido (se limpia),
	//    y eso deja al driver tirar lo anterior.
	//  - newLayout = depth_attachment_layout(format).
	//  - El aspecto, con to_vk_image_aspect(format) (D24S8 = los dos).
	vk::ImageMemoryBarrier2 depth_attachment_barrier(vk::Image image, Format format);

} // namespace luxel::vulkan
