#include "texture_validation.h"
#include <luxel/types.h>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace luxel
{
	namespace
	{
		bool is_valid_texture_usage(TextureUsage usage)
		{
			if (TextureUsage::None == usage) return false;
			if (has_flag(usage, TextureUsage::Sampled) && has_flag(usage, TextureUsage::DepthAttachment)) return false;

			return true;
		}

	} // namespace

	void validate_texture_descriptor(const TextureDescriptor& desc)
	{
		// Reglas generales
		if (!is_valid_texture_usage(desc.usage)) {
			throw std::runtime_error("Modo de uso de textura no soportado, solo se soportan el modo de creación de texturas 'Sampled' y 'DepthAttachment' por separado por ahora");
		}

		if (desc.width == 0 || desc.height == 0) {
			throw std::runtime_error("El tamaño de la textura no puede ser cero");
		}

		if (desc.format == Format::Undefined) {
			throw std::runtime_error("El formato de la textura no puede ser Undefined");
		}

		// Mipmaps (hito 9): k_full_mip_chain o de 1 a la cadena completa. Ancho y
		// alto ya son > 0, así que max_mip_levels es al menos 1.
		if (desc.mip_levels > max_mip_levels(desc.width, desc.height)) {
			throw std::runtime_error("Más niveles de mipmap de los que tiene la textura hasta 1x1");
		}
		if (has_flag(desc.usage, TextureUsage::DepthAttachment) && desc.mip_levels != 1) {
			throw std::runtime_error("Una textura de profundidad no lleva mipmaps (mip_levels debe ser 1)");
		}

		// Reglas de DepthAttachment
		if (has_flag(desc.usage, TextureUsage::DepthAttachment))
		{
			if (!is_depth_format(desc.format)) {
				throw std::runtime_error("Formato de profundidad no soportado");
			}
			if (!desc.initial_data.empty()) {
				throw std::runtime_error("La textura para DepthAttachment no debe tener datos inciales (debe estar vacía)");
			}
		}
		// Reglas de Sampled
		else if (has_flag(desc.usage, TextureUsage::Sampled))
		{
			const uint8_t bpp = format_bytes_per_pixel(desc.format);

			if (bpp == 0 || is_depth_format(desc.format)) {
				throw std::runtime_error("La textura Sampled no puede tener bpp = 0 (debe tener un formato de color)");
			}
			if (desc.initial_data.empty() || desc.initial_data.size() != static_cast<size_t>(desc.width) * desc.height * bpp) {
				throw std::runtime_error("El tamaño de la imagen de la textura no coincide con los datos informados");
			}
		}
	}

} // namespace luxel
