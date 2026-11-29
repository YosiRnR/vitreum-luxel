#pragma once

// La fuente del HUD hecha con el rasterizador propio (T5c): .ttf del disco ->
// luxel_ttf (bytes -> atlas de cobertura) -> BitmapFont por glifo (luxel_2d).
//
// Es código de la APLICACIÓN, igual que gdi_font_atlas: luxel_ttf no lee ficheros
// y luxel_2d no sabe de TrueType. Esta es la única pieza que conoce a los dos.

#include <luxel/bitmap_font.h>
#include <luxel/ttf/atlas.h>
#include <filesystem>
#include <memory>

// Escrita por el usuario (ttf_font.cpp): el FontAtlas de luxel_ttf convertido en una BitmapFont
// por glifo.
std::unique_ptr<luxel::BitmapFont> make_ttf_bitmap_font(luxel::Device& device, const luxel::ttf::FontAtlas& atlas);

// Lee el .ttf, monta el atlas de Latin-1 (32-255) a pixels_per_em y crea la fuente.
// nullptr si el fichero no existe (el HUD se dibuja sin ella); lanza si está roto.
std::unique_ptr<luxel::BitmapFont> load_ttf_font(luxel::Device& device, const std::filesystem::path& path,
                                                 float pixels_per_em);
