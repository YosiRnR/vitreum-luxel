#pragma once

#include <luxel/types.h>
#include <cstdint>

namespace luxel
{
	enum class SamplerFilter { Nearest, Linear };
	enum class SamplerAddressMode { Repeat, ClampToEdge };

	struct SamplerDescriptor
	{
		// mag: la textura se ve más GRANDE que su tamaño (un texel ocupa varios
		// píxeles). min: más pequeña (varios texels caen en un píxel).
		SamplerFilter mag_filter{ SamplerFilter::Linear };
		SamplerFilter min_filter{ SamplerFilter::Linear };
		// Entre niveles de mipmap (hito 9). Linear mezcla los dos más cercanos
		// (no se ve el "escalón" donde cambia el nivel); Nearest usa el más
		// cercano. Sin mipmaps (1 nivel) no tiene efecto.
		SamplerFilter mip_filter{ SamplerFilter::Linear };
		// Filtrado anisotrópico (hito 9c): 1 = desactivado; 2, 4, 8, 16 = hasta
		// cuántas muestras toma a lo largo de la dirección en la que la textura
		// se ve "aplastada" (un suelo mirado de canto). Con mipmaps, el nivel se
		// elige por el lado largo de esa franja y sale borroso; con anisotropía
		// se usa uno más nítido y se promedia a lo largo. Se recorta al máximo de
		// la GPU (normalmente 16). Menor que 1 o NaN: invalid_argument.
		float max_anisotropy{ 1.0f };
		SamplerAddressMode address_mode_u{ SamplerAddressMode::Repeat };
		SamplerAddressMode address_mode_v{ SamplerAddressMode::Repeat };
		SamplerAddressMode address_mode_w{ SamplerAddressMode::Repeat };
	};

	class Sampler : public RefCounted
	{
	public:
		virtual ~Sampler() = default;

		virtual uint32_t bindless_index() const = 0;

		// Accesores públicos
		const SamplerDescriptor& sampler_desc() const { return m_sampler_desc; }

	protected:
		Sampler(const SamplerDescriptor& sampler_desc)
			: m_sampler_desc(sampler_desc)
		{
		}

	private:
		SamplerDescriptor m_sampler_desc;
	};

} // namespace luxel
