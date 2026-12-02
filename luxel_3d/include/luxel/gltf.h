#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace luxel::gltf
{
	// Lector de glTF 2.0 (hito GL, docs/gltf-design.md). Como el de OBJ, el
	// núcleo NO lee ficheros: recibe los bytes del .gltf o del .glb, y lo que
	// esté en otro fichero (los .bin de un .gltf) se lo pide a la aplicación
	// con este callback.
	//
	// Recibe la URI tal cual viene en el JSON pero ya sin escapes %XX
	// ("Box%200.bin" -> "Box 0.bin"), relativa a la carpeta del .gltf. Devuelve
	// los bytes del fichero, o nullopt si no existe (el lector lanza entonces
	// runtime_error con el nombre). Las URI "data:...;base64,..." las resuelve
	// el propio lector, sin llamar al callback.
	//
	// Ejemplo (la aplicación sabe dónde está el .gltf):
	//
	//     auto load = [&](std::string_view uri) { return read_binary_file(folder / uri); };
	using LoadExternal = std::function<std::optional<std::vector<std::byte>>(std::string_view uri)>;
}
