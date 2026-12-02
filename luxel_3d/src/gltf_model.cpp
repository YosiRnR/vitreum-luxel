// gltf::load_gltf (hito GL): junta los pasos. Primero el documento (GL1:
// JSON, buffers, bufferViews y accessors validados) y luego cada parte del
// modelo, que lee el árbol JSON y los accessors.

#include "gltf_document.h"

namespace luxel::gltf
{
	Model load_gltf(std::span<const std::byte> file, const LoadExternal& load)
	{
		const detail::GltfDocument doc = detail::read_gltf_document(file, load);
		Model model;
		model.meshes = detail::read_meshes(doc);                        // GL2
		model.materials = detail::read_materials(doc, model.warnings);  // GL3
		model.textures = detail::read_textures(doc, model.warnings);
		model.images = detail::read_images(doc);
		model.samplers = detail::read_samplers(doc);
		model.nodes = detail::read_nodes(doc);                          // GL4
		detail::read_scenes(doc, model);
		return model;
	}
}
