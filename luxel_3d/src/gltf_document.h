#pragma once

// Lector de glTF (hito GL), por dentro. Solo std + luxel_json: se prueba sin
// GPU en tests/test_gltf. Diseño y reglas en docs/gltf-design.md.
//
// GL1 = el "contenedor": de los bytes del fichero a un GltfDocument con el
// árbol JSON, los buffers ya cargados y los bufferViews y accessors validados.
// Lo de encima (mallas, materiales, nodos) lee el árbol JSON y los accessors.

#include <luxel/gltf.h>
#include <luxel/json/json.h>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace luxel::detail
{
	// Lanza std::runtime_error("gltf: <where>: <message>"). "where" es la ruta
	// dentro del JSON ("accessors[3]") o el trozo del fichero ("glb").
	[[noreturn]] void gltf_error(std::string_view where, std::string_view message);

	// ------------------------------------------------------------------
	// Contenedor (gltf_container.cpp, gltf_base64.cpp)
	// ------------------------------------------------------------------

	// Los dos trozos de un .glb: el JSON y, si lo hay, el binario (el buffer 0
	// sin uri). Los span apuntan DENTRO de los bytes recibidos.
	struct GlbParts
	{
		std::string_view json;
		std::optional<std::span<const std::byte>> bin;
	};

	// true si los bytes empiezan por el número mágico "glTF" del .glb.
	[[nodiscard]] bool is_glb(std::span<const std::byte> file) noexcept;

	// Separa un .glb en sus trozos (reglas en docs/gltf-design.md). Lanza
	// runtime_error ("gltf: glb: ...") si la cabecera o los trozos están mal.
	[[nodiscard]] GlbParts split_glb(std::span<const std::byte> file);

	// Base64 estándar (RFC 4648): alfabeto A-Z a-z 0-9 + /, en grupos de 4
	// caracteres que dan 3 bytes; el último grupo puede acabar en "=" (2 bytes)
	// o "==" (1 byte). Devuelve nullopt si la longitud no es múltiplo de 4, si
	// hay un carácter fuera del alfabeto o si un '=' no está al final.
	// "" -> vector vacío. Escrita por el usuario (gltf_base64.cpp).
	[[nodiscard]] std::optional<std::vector<std::byte>> decode_base64(std::string_view text);

	// Si la URI es "data:<lo que sea>;base64,<datos>", devuelve los datos
	// decodificados; si es "data:" pero no en base64 o el base64 está roto,
	// lanza (con "where" en el mensaje). Si no empieza por "data:", nullopt.
	[[nodiscard]] std::optional<std::vector<std::byte>> decode_data_uri(std::string_view uri, std::string_view where);

	// Quita los escapes %XX de una URI relativa ("a%20b.bin" -> "a b.bin").
	// Un '%' sin dos cifras hexadecimales detrás se deja tal cual.
	[[nodiscard]] std::string decode_uri_percent(std::string_view uri);

	// ------------------------------------------------------------------
	// Documento (gltf_document.cpp)
	// ------------------------------------------------------------------

	// Tipo de componente de un accessor; el valor es el número del JSON (son
	// las constantes de OpenGL: GL_BYTE, GL_UNSIGNED_BYTE...).
	enum class ComponentType : uint32_t
	{
		Int8 = 5120,
		Uint8 = 5121,
		Int16 = 5122,
		Uint16 = 5123,
		Uint32 = 5125,
		Float = 5126,
	};

	// Bytes de UNA componente (1, 2 o 4).
	[[nodiscard]] size_t component_size(ComponentType type) noexcept;

	struct BufferView
	{
		uint32_t buffer = 0;
		size_t byte_offset = 0;
		size_t byte_length = 0;
		size_t byte_stride = 0;   // 0 = no viene: elementos seguidos
	};

	struct Accessor
	{
		std::optional<uint32_t> buffer_view;   // sin él, el accessor es todo ceros
		size_t byte_offset = 0;                // dentro del bufferView
		ComponentType component_type = ComponentType::Float;
		bool normalized = false;
		size_t count = 0;                      // número de elementos (>= 1)
		uint32_t components = 1;               // 1 SCALAR, 2 VEC2, 3 VEC3, 4 VEC4, 4 MAT2, 9 MAT3, 16 MAT4
		bool is_matrix = false;
		size_t stride = 0;                     // ya resuelto: byteStride del view o el tamaño del elemento
	};

	struct GltfDocument
	{
		json::Value root;                               // el JSON entero, para mallas, materiales y nodos
		std::vector<std::vector<std::byte>> buffers;    // cada uno de exactamente byteLength bytes
		std::vector<BufferView> buffer_views;
		std::vector<Accessor> accessors;
	};

	// Bytes de un .gltf (texto JSON) o de un .glb -> documento validado. Los
	// buffers externos se piden a "load"; los "data:" se decodifican aquí.
	// Lanza runtime_error ("gltf: ...") si algo no cumple las reglas.
	[[nodiscard]] GltfDocument read_gltf_document(std::span<const std::byte> file, const gltf::LoadExternal& load);

	// ------------------------------------------------------------------
	// Accessors (gltf_accessor.cpp, gltf_element.cpp)
	// ------------------------------------------------------------------

	// Lee el elemento número "index" de un accessor y deja sus componentes en
	// "out" como float (out.size() = número de componentes).
	//   data:   los bytes del bufferView desde el byteOffset del accessor (el
	//           elemento 0 empieza en data[0]);
	//   stride: bytes de un elemento al siguiente (ya resuelto);
	// Componentes float: tal cual. Enteros con "normalized": u8 -> c / 255,
	// u16 -> c / 65535, i8 -> max(c / 127, -1), i16 -> max(c / 32767, -1).
	// Enteros sin "normalized": su valor convertido a float.
	// Los bytes están en little-endian y pueden no estar alineados (leer con
	// memcpy, no con un reinterpret_cast a float*).
	// Precondición (la comprueba quien llama): el elemento cabe en "data".
	// Escrita por el usuario (gltf_element.cpp).
	void read_element(std::span<const std::byte> data, size_t stride, ComponentType type,
		bool normalized, size_t index, std::span<float> out);

	// El accessor entero como float: count * components valores seguidos
	// (elemento 0, componentes 0..n-1; elemento 1...). Lanza si es una matriz.
	// "where" es para los mensajes ("meshes[0].primitives[1].attributes.POSITION").
	[[nodiscard]] std::vector<float> read_accessor_floats(const GltfDocument& doc, uint32_t accessor, std::string_view where);

	// El accessor como índices: tiene que ser SCALAR, u8/u16/u32 y sin
	// "normalized". Se leen los enteros directamente.
	[[nodiscard]] std::vector<uint32_t> read_accessor_indices(const GltfDocument& doc, uint32_t accessor, std::string_view where);

	// ------------------------------------------------------------------
	// Mallas (GL2, gltf_mesh.cpp)
	// ------------------------------------------------------------------

	// Normales planas para una malla que no las trae: cada triángulo pasa a
	// tener sus 3 vértices propios (copias de los suyos, misma posición y
	// UV) con la normal de su plano, normalize((b - a) x (c - a)); los
	// índices quedan 0, 1, 2, 3... (3 por triángulo) y el orden de las
	// esquinas no cambia. Un triángulo sin área da (0, 1, 0), como en OBJ.
	// Precondición: índices válidos y en múltiplos de 3.
	[[nodiscard]] MeshData make_flat_shaded(const MeshData& mesh);

	// Todas las "meshes" del fichero, validadas (reglas en docs/gltf-design.md).
	[[nodiscard]] std::vector<gltf::Mesh> read_meshes(const GltfDocument& doc);

	// ------------------------------------------------------------------
	// Materiales, texturas, imágenes y samplers (GL3, gltf_material.cpp)
	// ------------------------------------------------------------------
	// Lo que se lee pero no se dibujará como dice el fichero se apunta en
	// "warnings" (no lanza).
	[[nodiscard]] std::vector<gltf::Material> read_materials(const GltfDocument& doc, std::vector<std::string>& warnings);
	[[nodiscard]] std::vector<gltf::Texture> read_textures(const GltfDocument& doc, std::vector<std::string>& warnings);
	[[nodiscard]] std::vector<gltf::Image> read_images(const GltfDocument& doc);
	[[nodiscard]] std::vector<gltf::Sampler> read_samplers(const GltfDocument& doc);

	// ------------------------------------------------------------------
	// Nodos y escenas (GL4, gltf_node.cpp)
	// ------------------------------------------------------------------
	// Los nodos, con la matriz local ya calculada, y comprobado que forman
	// árboles (un padre como mucho, sin ciclos).
	[[nodiscard]] std::vector<gltf::Node> read_nodes(const GltfDocument& doc);
	// Las escenas (sus nodos tienen que ser raíces) y la escena por defecto.
	void read_scenes(const GltfDocument& doc, gltf::Model& model);
}
