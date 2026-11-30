#pragma once

#include <luxel/types.h>
#include <luxel/flags.h>
#include <cstdint>
#include <cstddef>
#include <span>

#include <bit>

namespace luxel
{
	enum class TextureUsage : uint32_t
	{
		None            = 0,
		Sampled         = 1 << 0,   // se lee desde los shaders (con hueco bindless)
		DepthAttachment = 1 << 1    // adjunto de profundidad en begin_rendering (sin hueco)
	};

	template<>
	inline constexpr bool enable_bitmask_operators<TextureUsage> = true;

	// ------------------------------------------------------------------------
	// Mipmaps (hito 9 del RHI)
	// ------------------------------------------------------------------------
	//
	// Un mipmap es una copia de la textura a la mitad de tamaño, ya promediada:
	// nivel 0 = la imagen, nivel 1 = mitad de ancho y de alto, ... hasta 1x1.
	// Cada lado se divide entre 2 por separado (redondeando hacia abajo) y no
	// baja de 1: una de 8x2 tiene los niveles 8x2, 4x1, 2x1 y 1x1.

	// Cuántos niveles tiene la cadena completa de una textura de ese tamaño
	// (el nivel 0 incluido), es decir, cuántas veces hay que dividir hasta que
	// los DOS lados valgan 1. Ejemplos: 1x1 -> 1, 2x2 -> 2, 64x64 -> 7,
	// 300x7 -> 9 (manda el lado largo). Con un lado 0 devuelve 0.
	constexpr uint32_t max_mip_levels(uint32_t width, uint32_t height)
	{
		// Solo cuenta el lado largo (el corto llega antes a 1 y se queda ahí).
		// Dividir entre 2 es quitar el último bit: de n se puede dividir
		// bit_width(n) - 1 veces hasta 1; con el nivel 0, bit_width(n) niveles
		// (255 = 8 bits -> 8, 256 = 9 bits -> 9, UINT32_MAX -> 32). Ternario y no
		// std::max: en una cabecera pública, la macro max de <windows.h> (sin
		// NOMINMAX) la rompería.
		if (width == 0u || height == 0u) {
			return 0u;
		}
		return static_cast<uint32_t>(std::bit_width(width > height ? width : height));
	}

	// mip_levels = k_full_mip_chain pide la cadena completa (max_mip_levels).
	inline constexpr uint32_t k_full_mip_chain = 0;

	struct TextureDescriptor
	{
		uint32_t width{};
		uint32_t height{};
		Format format{ Format::Undefined };
		TextureUsage usage{ TextureUsage::Sampled };

		// 1 = sin mipmaps. Con Sampled, cualquier número entre 1 y
		// max_mip_levels(width, height), o k_full_mip_chain. Los niveles 1..N-1
		// los genera la GPU a partir de initial_data (que es solo el nivel 0).
		// Con DepthAttachment, siempre 1.
		uint32_t mip_levels{ 1 };

		// Con Sampled es obligatorio (ancho * alto * bytes por píxel exactos).
		// Con DepthAttachment va vacío: la GPU la limpia al empezar cada pasada.
		std::span<const std::byte> initial_data;
	};

	class Texture : public RefCounted
	{
	public:
		virtual uint32_t bindless_index() const = 0;

		// Accesores públicos
		uint32_t width() const { return m_width; }
		uint32_t height() const { return m_height; }
		Format format() const { return m_format; }
		// Niveles REALES (con k_full_mip_chain ya viene resuelto: nunca es 0).
		uint32_t mip_levels() const { return m_mip_levels; }
		TextureUsage usage() const { return m_usage; }

	protected:
		Texture(uint32_t width, uint32_t height, Format format, uint32_t mip_levels, TextureUsage usage)
			: m_width(width)
			, m_height(height)
			, m_format(format)
			, m_mip_levels(mip_levels)
			, m_usage(usage)
		{
		}

	private:
		uint32_t m_width{};
		uint32_t m_height{};
		Format m_format{ Format::Undefined };
		uint32_t m_mip_levels{};
		TextureUsage m_usage{ TextureUsage::None };
	};

} // namespace luxel