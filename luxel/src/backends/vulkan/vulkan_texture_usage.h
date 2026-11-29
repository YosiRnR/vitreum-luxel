#pragma once

#include <luxel/types.h>
#include <luxel/texture.h>
#include "vulkan_common.h"

namespace luxel::vulkan
{
	// Traducciones de una textura de luxel a Vulkan. Reciben un descriptor YA
	// validado (validate_texture_descriptor), así que no comprueban nada.

	// Para qué se va a usar la VkImage (VkImageCreateInfo::usage). Vulkan solo
	// deja hacer con la imagen lo que se declaró aquí al crearla:
	//  - Sampled         -> leerla desde un shader, y copiarle los datos
	//                       iniciales desde el staging (¿qué bit es ese?).
	//  - DepthAttachment -> escribir en ella como adjunto de profundidad.
	vk::ImageUsageFlags to_vk_image_usage(TextureUsage usage);

	// Qué "partes" de la imagen ven la vista y las barreras (aspectMask):
	// color, profundidad o profundidad + stencil (has_stencil). Con un formato
	// combinado como D24S8, una barrera tiene que cubrir los DOS aspectos.
	vk::ImageAspectFlags to_vk_image_aspect(Format format);

} // namespace luxel::vulkan
