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

		if (desc.mip_levels != 1) {
			throw std::runtime_error("Solo soportado número de mip levels a 1 por ahora");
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
