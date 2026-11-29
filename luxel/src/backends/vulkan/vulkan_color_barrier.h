#pragma once

#include "vulkan_common.h"

namespace luxel::vulkan
{
	// R5d: barrera de la imagen de color de la swapchain al empezar CADA pasada
	// (begin_rendering la pone siempre; en la primera del frame sobra, pero es
	// barata y así no hay que llevar la cuenta).
	//
	// El acertijo, parecido al de la profundidad pero DENTRO del mismo command
	// buffer: la pasada 3D limpia y dibuja el color; justo después, la pasada del
	// HUD lo carga (loadOp = Load) y dibuja encima. Entre dos pasadas de dynamic
	// rendering Vulkan NO garantiza ningún orden: sin barrera, la carga de la
	// segunda podría leer antes de que la primera acabe de escribir.
	// Pistas:
	//  - Las escrituras de color (y el clear del loadOp) ocurren en la etapa
	//    eColorAttachmentOutput; la carga (loadOp = Load) lee en esa misma etapa.
	//  - ¿Qué accesos hay que hacer visibles (src) y cuáles esperan (dst)? La
	//    segunda pasada lee (Load) Y escribe.
	//  - Layout: la imagen ya está en eColorAttachmentOptimal (begin_frame) y se
	//    queda en él. OJO con poner oldLayout = Undefined como en la profundidad:
	//    ¿qué le permite eso hacer al driver con lo que dibujó la pasada 3D?
	//  - Aspecto eColor, 1 mip, 1 capa.
	// Ojo: la validación de sincronización (capa 1.4.359) NO avisa si falta esta
	// barrera entre dos pasadas del mismo command buffer (comprobado quitándola
	// entera), aunque sí caza la de profundidad entre frames. Aquí manda la
	// especificación, no la capa: hay que razonarla.
	vk::ImageMemoryBarrier2 color_attachment_barrier(vk::Image image);

} // namespace luxel::vulkan
