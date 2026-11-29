#pragma once

#include <luxel/texture.h>

namespace luxel
{
	// Comprueba un TextureDescriptor sin saber nada del backend (no conoce
	// Vulkan): solo reglas de la API pública. Lanza std::runtime_error con un
	// mensaje que diga QUÉ está mal si el descriptor no vale.
	//
	// Lo que el hardware soporte o no (p. ej. D24_UNorm_S8_UInt en AMD) no se
	// mira aquí: eso lo comprueba cada backend en su create_texture.
	//
	// Reglas (R5a):
	//  - ancho y alto > 0; formato distinto de Undefined; mip_levels == 1.
	//  - usage es EXACTAMENTE uno de estos dos (por ahora no se combinan):
	//      * Sampled: formato de color, initial_data obligatorio y del tamaño
	//        exacto ancho * alto * format_bytes_per_pixel(formato).
	//      * DepthAttachment: formato de profundidad (is_depth_format) y
	//        initial_data vacío.
	//  - Cualquier otra cosa (None, Sampled | DepthAttachment...) se rechaza.
	void validate_texture_descriptor(const TextureDescriptor& desc);

} // namespace luxel
