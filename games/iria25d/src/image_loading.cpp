#include "image_loading.h"
#include <cstddef>
#include <format>
#include <iostream>

// La implementación de stb_image va en UN solo .cpp de cada ejecutable (en
// test_1 está en test_1.cpp; el juego es otro ejecutable y necesita la suya).
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace
{
	// Los píxeles RGBA8 ya decodificados -> textura sRGB.
	luxel::Ref<luxel::Texture> upload_rgba(luxel::Device& device, stbi_uc* data, int width, int height, uint32_t mip_levels)
	{
		const size_t byte_count = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
		auto texture = device.create_texture({
			.width        = static_cast<uint32_t>(width),
			.height       = static_cast<uint32_t>(height),
			.format       = luxel::Format::R8G8B8A8_SRGB,
			.usage        = luxel::TextureUsage::Sampled,
			.mip_levels   = mip_levels,
			.initial_data = { reinterpret_cast<const std::byte*>(data), byte_count }
		});
		// create_texture ya ha subido los píxeles (espera a la GPU): se puede liberar.
		stbi_image_free(data);
		return texture;
	}
}

luxel::Ref<luxel::Texture> load_png_texture(luxel::Device& device, const std::string& file_name, uint32_t mip_levels)
{
	// LUXEL_TEST_ASSETS_DIR la define el CMakeLists.txt del juego.
	const std::string path = std::string(LUXEL_TEST_ASSETS_DIR) + "/" + file_name;

	int width = 0;
	int height = 0;
	int channels = 0;
	stbi_set_flip_vertically_on_load(0);   // la primera fila es la de arriba, como la UV de luxel (R1c)
	stbi_uc* data = stbi_load(path.c_str(), &width, &height, &channels, 4);   // 4 = siempre RGBA
	if (data == nullptr) {
		std::cout << std::format("No se pudo leer {}: {}\n", path, stbi_failure_reason());
		return {};
	}
	return upload_rgba(device, data, width, height, mip_levels);
}

luxel::Ref<luxel::Texture> load_texture_from_memory(luxel::Device& device, std::span<const std::byte> encoded,
                                                   const std::string& name, uint32_t mip_levels)
{
	int width = 0;
	int height = 0;
	int channels = 0;
	stbi_set_flip_vertically_on_load(0);   // glTF también tiene la UV (0, 0) arriba a la izquierda
	stbi_uc* data = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(encoded.data()),
	                                      static_cast<int>(encoded.size()), &width, &height, &channels, 4);
	if (data == nullptr) {
		std::cout << std::format("No se pudo decodificar {}: {}\n", name, stbi_failure_reason());
		return {};
	}
	return upload_rgba(device, data, width, height, mip_levels);
}
