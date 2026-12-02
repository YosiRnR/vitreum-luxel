#pragma once

#include <luxel/device.h>
#include <luxel/math/matrix4.h>
#include <luxel/mesh.h>
#include <luxel/renderer3d.h>
#include <luxel/sampler.h>
#include <luxel/texture.h>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Vegetación del "Ultimate Stylized Nature Pack" de Quaternius (CC0), M5c.
//
// Un modelo del pack tiene VARIAS partes, una por material ("usemtl"): un
// árbol es corteza + hojas, un arbusto con flores es hojas + flores. Cada parte
// es una luxel::Mesh con su propio material del Renderer3D (parse_obj_parts,
// M5a), porque necesitan cosas distintas:
//   - corteza, tronco, roca: opacos, culling normal;
//   - hojas y flores: tarjetas planas con alfa -> recorte por alfa
//     (alpha_cutoff) y por las dos caras (two_sided, M5b);
//   - hierba: briznas planas -> por las dos caras.
//
// El .mtl del pack no nombra texturas (solo un Kd gris): la textura se deduce
// del nombre del material, Textures/<material>.png. Las reglas de cada material
// están en material_style() (nature.cpp).
//
// Los modelos ya vienen en metros y apoyados en y = 0 con el tronco en el
// origen: se dibujan con su escala real (multiplicada por la que se pida al
// colocarlos). No hace falta fit_model.

// Un trozo de un modelo: su malla y el material con el que se dibuja.
struct ModelPart
{
	std::string material_name;           // el del "usemtl" (para el HUD y los avisos)
	luxel::Mesh mesh;
	luxel::MaterialHandle material;
};

struct PartedModel
{
	std::string name;                    // "MapleTree_1"
	std::vector<ModelPart> parts;
	uint32_t vertex_count{ 0 };          // de todas las partes
};

class NatureLibrary
{
public:
	// directory: la carpeta del pack dentro de tests/assets, con '/' al final
	// (dentro: OBJ/ y Textures/). Los materiales se crean en `renderer`, que
	// tiene que vivir más que la biblioteca (los handles son suyos).
	NatureLibrary(luxel::Device& device, luxel::Renderer3D& renderer, std::string directory);

	// Carga OBJ/<name>.obj (una sola vez: la segunda devuelve el mismo). No
	// lanza: si falta o está mal, lo avisa por la consola y devuelve nullptr.
	// El puntero vale mientras viva la biblioteca.
	const PartedModel* load(const std::string& name);

	// Envía todas las partes con la misma matriz (dentro de un lote abierto).
	static void submit(luxel::Renderer3D& renderer, const PartedModel& model, const luxel::math::Matrix4x4& transform);

	size_t model_count() const noexcept { return m_models.size(); }
	size_t material_count() const noexcept { return m_materials.size(); }

private:
	luxel::MaterialHandle material_for(const std::string& material_name);

	luxel::Device& m_device;
	luxel::Renderer3D& m_renderer;
	std::string m_directory;

	luxel::Ref<luxel::Sampler> m_sampler;                       // lineal, Repeat, anisotropía
	std::vector<luxel::Ref<luxel::Texture>> m_textures;         // las que usan los materiales
	std::unordered_map<std::string, luxel::MaterialHandle> m_materials;   // uno por nombre del pack
	// unique_ptr: el puntero que devuelve load() no cambia aunque el mapa crezca.
	// nullptr = ya se intentó y falló (no se vuelve a intentar ni a avisar).
	std::map<std::string, std::unique_ptr<PartedModel>> m_models;
};
