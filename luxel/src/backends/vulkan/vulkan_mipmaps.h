#pragma once

#include "vulkan_common.h"
#include <cstdint>

namespace luxel::vulkan
{
	// Generación de mipmaps en la GPU (hito 9b), solo para texturas de COLOR.
	//
	// Cada nivel i se obtiene copiando el i-1 encogido a la mitad con un blit
	// con filtro lineal (que promedia los texels que se juntan). No hay
	// equivalente directo en D3D12 (allí se hace con un compute shader); en
	// OpenGL es glGenerateMipmap. Por eso es cosa del backend y no de la API.

	// Tamaño de un lado en el nivel "level": la mitad cada nivel, sin bajar de 1.
	// mip_extent(300, 3) = 37; mip_extent(7, 3) = 1.
	constexpr uint32_t mip_extent(uint32_t size, uint32_t level)
	{
		const uint32_t half = level < 32 ? (size >> level) : 0;
		return half > 0 ? half : 1;
	}

	// Barrera de UN nivel de mipmap de una imagen de color. Rellena los campos
	// repetitivos (cola, aspecto, capa); lo que importa se pasa explícito.
	vk::ImageMemoryBarrier2 mip_level_barrier(
		vk::Image image, uint32_t level,
		vk::ImageLayout old_layout, vk::ImageLayout new_layout,
		vk::PipelineStageFlags2 src_stage, vk::AccessFlags2 src_access,
		vk::PipelineStageFlags2 dst_stage, vk::AccessFlags2 dst_access);

	// Graba en "command" la generación de los niveles 1..mip_levels-1.
	//
	// Al ENTRAR:
	//  - TODOS los niveles están en eTransferDstOptimal.
	//  - El nivel 0 acaba de recibir sus datos con copyBufferToImage, grabado
	//    justo antes y SIN barrera detrás (una escritura de transferencia).
	//  - Los niveles 1..N-1 tienen contenido indefinido.
	// Al SALIR:
	//  - TODOS los niveles están en eShaderReadOnlyOptimal, y sus escrituras
	//    son visibles para el pixel shader (eFragmentShader / eShaderRead),
	//    como deja la subida de una textura sin mipmaps.
	//
	// width/height son los del nivel 0; mip_levels >= 2.
	void record_mip_generation(const vk::raii::CommandBuffer& command, vk::Image image,
	                           uint32_t width, uint32_t height, uint32_t mip_levels);

} // namespace luxel::vulkan
