#pragma once

#include <luxel/device.h>
#include <luxel/texture.h>
#include <cstdint>
#include <string>

// Carga de imágenes del juego. El núcleo de luxel no lee ficheros ni sabe de
// PNG: esto es de la aplicación (con stb_image, la excepción razonada de
// CLAUDE.md, mientras el PNG a mano siga pendiente).

// Lee tests/assets/<file_name> y crea una textura RGBA8 sRGB (los colores de
// un PNG están en sRGB; la GPU los pasa a lineal al muestrear).
// Si no se puede leer, lo avisa por la consola y devuelve un Ref vacío.
// mip_levels: 1 (por defecto) o luxel::k_full_mip_chain para lo que se ve
// pequeño o muy de lado (el suelo): la GPU genera los niveles al subirla.
// (Admite también JPG y los demás formatos de stb_image.)
[[nodiscard]] luxel::Ref<luxel::Texture> load_png_texture(luxel::Device& device, const std::string& file_name,
                                                         uint32_t mip_levels = 1);
