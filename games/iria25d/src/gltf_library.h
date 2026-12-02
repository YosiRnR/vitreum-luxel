#pragma once

#include <luxel/device.h>
#include <luxel/gltf.h>
#include <luxel/math/matrix4.h>
#include <luxel/math/vectors.h>
#include <luxel/mesh.h>
#include <luxel/renderer3d.h>
#include <luxel/sampler.h>
#include <luxel/texture.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Modelos glTF 2.0 en el juego (hito GL, GL5). El lector de luxel_3d
// (luxel::gltf::load_gltf) solo hace la parte de CPU y no lee ficheros: aquí
// se leen el .gltf/.glb y sus .bin, se decodifican las imágenes con stb_image
// y se crean en la GPU las mallas, las texturas, los samplers y los materiales
// del Renderer3D. Como NatureLibrary (M5c) para los OBJ de Quaternius.

// Una primitiva de glTF ya en la GPU: su malla y su material.
struct GltfPart
{
	luxel::Mesh mesh;
	luxel::MaterialHandle material;
};

struct GltfModel
{
	std::string name;                          // la ruta con la que se cargó
	std::vector<std::vector<GltfPart>> meshes; // por cada "mesh" del fichero, sus primitivas
	std::vector<luxel::gltf::Instance> instances;   // la escena aplanada (malla + matriz del mundo)
	// Caja de toda la escena (con las matrices de los nodos aplicadas), para
	// colocarlo: centrarlo, apoyarlo en el suelo y darle un tamaño.
	luxel::math::Vector3f min;
	luxel::math::Vector3f max;
	uint32_t vertex_count{ 0 };
	uint32_t primitive_count{ 0 };
};

class GltfLibrary
{
public:
	// Los materiales se crean en "renderer", que tiene que vivir más que la
	// biblioteca (los handles son suyos).
	GltfLibrary(luxel::Device& device, luxel::Renderer3D& renderer);

	// Carga tests/assets/<relative_path> (.gltf o .glb) una sola vez (la
	// segunda devuelve el mismo). No lanza: si falta o está mal, lo avisa por
	// la consola y devuelve nullptr. El puntero vale mientras viva la biblioteca.
	const GltfModel* load(const std::string& relative_path);

	// Envía toda la escena del modelo con "transform" por delante (dentro de un
	// lote abierto).
	static void submit(luxel::Renderer3D& renderer, const GltfModel& model, const luxel::math::Matrix4x4& transform);

	// La matriz que deja el modelo con su lado más largo igual a "size",
	// centrado en X/Z y apoyado en y = 0 (como fit_model con los OBJ).
	static luxel::math::Matrix4x4 fit(const GltfModel& model, float size);

	size_t model_count() const noexcept { return m_models.size(); }

private:
	luxel::Device& m_device;
	luxel::Renderer3D& m_renderer;

	// Lo que tiene que vivir tanto como los materiales que lo usan.
	std::vector<luxel::Ref<luxel::Texture>> m_textures;
	std::vector<luxel::Ref<luxel::Sampler>> m_samplers;
	// unique_ptr: el puntero que devuelve load() no cambia aunque el mapa crezca.
	// nullptr = ya se intentó y falló (no se vuelve a intentar ni a avisar).
	std::map<std::string, std::unique_ptr<GltfModel>> m_models;
};
