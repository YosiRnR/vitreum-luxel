#pragma once

#include <luxel/mesh.h>
#include <array>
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

	// ------------------------------------------------------------------
	// Materiales, texturas, imágenes y samplers (GL3)
	// ------------------------------------------------------------------
	//
	// Solo lo que encaja con Renderer3D (MaterialDescriptor): color base,
	// textura base, recorte por alfa y dos caras. Lo demás del PBR de glTF
	// (metálico, rugosidad, normal map, oclusión, emisivo) se ignora.
	// Convertirlo a un material del renderer es cosa de la aplicación, que es
	// la que crea las texturas (el núcleo no decodifica PNG).

	enum class AlphaMode
	{
		Opaque,   // "OPAQUE" (por defecto): el alfa se ignora
		Mask,     // "MASK": recortado por alpha_cutoff (-> MaterialDescriptor::alpha_cutoff)
		Blend,    // "BLEND": transparencia. Renderer3D aún no la tiene: se avisa en Model::warnings
	};

	struct Material
	{
		std::string name;
		// baseColorFactor tal cual: en LINEAL (glTF lo define así), RGBA.
		// MaterialDescriptor::base_color es sRGB: usar srgb_base_color().
		std::array<float, 4> base_color{ 1.0f, 1.0f, 1.0f, 1.0f };
		// baseColorTexture: número en Model::textures (su imagen va en sRGB).
		// Si el fichero la ponía con otro juego de UV (texCoord != 0), aquí
		// no está y hay un aviso: solo se lee TEXCOORD_0.
		std::optional<uint32_t> base_texture;
		AlphaMode alpha_mode{ AlphaMode::Opaque };
		float alpha_cutoff{ 0.5f };   // solo cuenta con Mask (0,5 es el valor por defecto de glTF)
		bool double_sided{ false };   // -> MaterialDescriptor::two_sided
	};

	// El color base pasado a sRGB para MaterialDescriptor::base_color (el
	// alfa no cambia). Es la inversa EXACTA de la conversión que hace
	// Renderer3D (pow(c, 2,2), no la curva sRGB por tramos): así el renderer
	// recupera el mismo color lineal que trae el fichero.
	[[nodiscard]] std::array<float, 4> srgb_base_color(const Material& material);

	struct Texture
	{
		std::optional<uint32_t> image;     // "source": número en Model::images (puede faltar)
		std::optional<uint32_t> sampler;   // número en Model::samplers; sin él, repetir y filtrar como quiera la aplicación
	};

	// Una imagen SIN decodificar (el núcleo no sabe de PNG ni de JPEG). Una
	// de dos:
	//   - uri no vacía: es un fichero aparte, relativo al .gltf (ya sin %XX);
	//     la aplicación lo lee y lo decodifica;
	//   - si no, "data" tiene los bytes del fichero de imagen (venía en un
	//     bufferView, típico del .glb, o en una URI data:).
	struct Image
	{
		std::string name;
		std::string uri;
		std::string mime_type;          // "image/png", "image/jpeg"... ("" si el fichero no lo dice)
		std::vector<std::byte> data;
	};

	enum class Filter { Nearest, Linear };
	enum class MipFilter { None, Nearest, Linear };   // None = sin mipmaps (minFilter NEAREST o LINEAR)
	enum class Wrap { Repeat, ClampToEdge, MirroredRepeat };

	// Los filtros pueden no venir: entonces decide la aplicación (nullopt).
	struct Sampler
	{
		std::optional<Filter> mag_filter;
		std::optional<Filter> min_filter;
		std::optional<MipFilter> mip_filter;   // viene con minFilter
		Wrap wrap_s{ Wrap::Repeat };            // U
		Wrap wrap_t{ Wrap::Repeat };            // V
	};

	// Lo que se ha leído del fichero. Crecerá con los sub-hitos (GL4: nodos
	// y escena).
	struct Model
	{
		std::vector<Mesh> meshes;
		std::vector<Material> materials;
		std::vector<Texture> textures;
		std::vector<Image> images;
		std::vector<Sampler> samplers;
		// Lo que se ha leído pero no se dibujará como dice el fichero
		// ("materials[1]: alphaMode BLEND se dibuja opaco"...). Para la
		// consola de la aplicación; nunca impide cargar.
		std::vector<std::string> warnings;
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
