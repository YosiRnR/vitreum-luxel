#pragma once

#include <luxel/mesh.h>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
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

	// Un trozo de una malla con un solo material (GL2): una "primitive" de
	// glTF. Como ObjPart, cada una es una malla independiente (sus vértices y
	// sus índices desde 0), lista para luxel::Mesh(device, primitive.mesh).
	//
	// Convenciones: las de luxel tal cual (glTF ya es +Y arriba, mano
	// derecha, triángulos antihorarios vistos desde fuera y la UV (0, 0)
	// arriba a la izquierda): no se voltea nada. Posiciones en el espacio de
	// la malla (la colocación la dan los nodos, GL4).
	//   - Sin NORMAL: normales PLANAS (lo que pide la especificación): cada
	//     triángulo con sus 3 vértices propios y la normal de su plano.
	//   - Sin TEXCOORD_0: UV (0, 0).
	//   - Sin índices: los vértices de 3 en 3.
	struct Primitive
	{
		MeshData mesh;
		std::optional<uint32_t> material;   // número en Model::materials (GL3); sin él, el material por defecto
	};

	// Una "mesh" de glTF: sus primitivas, en el orden del fichero.
	struct Mesh
	{
		std::string name;                   // "" si no tiene
		std::vector<Primitive> primitives;
	};

	// Lo que se ha leído del fichero. Crecerá con los sub-hitos (GL3:
	// materiales, texturas e imágenes; GL4: nodos y escena).
	struct Model
	{
		std::vector<Mesh> meshes;
	};

	// Lee un .gltf (texto JSON) o un .glb (se distinguen por los 4 primeros
	// bytes, "glTF" en el .glb). "load" se llama para cada buffer externo; con
	// un .glb o un .gltf con todo en URI data: puede ser nullptr.
	//
	// Lanza std::runtime_error con el sitio del fallo dentro del fichero:
	//   "gltf: meshes[0].primitives[1]: el índice 30 se sale de los 24 vértices"
	// Lo que no se admite (Draco, meshopt, accessors sparse, primitivas que no
	// son triángulos) también lanza; lo opcional que no se usa (COLOR_0,
	// TEXCOORD_1, TANGENT, animaciones...) se ignora.
	[[nodiscard]] Model load_gltf(std::span<const std::byte> file, const LoadExternal& load);
}
