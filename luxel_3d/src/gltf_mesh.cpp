// Mallas de glTF (GL2): cada "primitive" -> un MeshData con su material.
// Reglas en docs/gltf-design.md.

#include "gltf_document.h"
#include "gltf_json.h"
#include <cmath>
#include <string>

namespace luxel::detail
{
	namespace
	{
		// Qué formatos admite la especificación para cada atributo que usamos
		// (los demás tipos son un fichero roto, no "algo que ignorar").
		void check_attribute(const Accessor& accessor, std::string_view name, std::string_view where)
		{
			const auto fail = [&](std::string_view expected) {
				gltf_error(where, std::string(name) + " tiene que ser " + std::string(expected));
			};
			if (name == "POSITION" || name == "NORMAL")
			{
				if (accessor.components != 3 || accessor.is_matrix || accessor.component_type != ComponentType::Float) {
					fail("VEC3 de float");
				}
			}
			else // TEXCOORD_0
			{
				const bool float_uv = accessor.component_type == ComponentType::Float;
				const bool normalized_uv = accessor.normalized
					&& (accessor.component_type == ComponentType::Uint8 || accessor.component_type == ComponentType::Uint16);
				if (accessor.components != 2 || accessor.is_matrix || !(float_uv || normalized_uv)) {
					fail("VEC2 de float o de u8/u16 normalizados");
				}
			}
		}

		// Lee un atributo opcional; nullopt si la primitiva no lo trae.
		std::optional<std::vector<float>> read_attribute(const GltfDocument& doc, const json::Value& attributes,
			std::string_view name, size_t vertex_count, const std::string& where)
		{
			const std::optional<uint32_t> index = optional_index(attributes, name, doc.accessors.size(), where + ".attributes");
			if (!index) { return std::nullopt; }
			const std::string attribute_where = where + ".attributes." + std::string(name);
			check_attribute(doc.accessors[*index], name, attribute_where);
			if (vertex_count != 0 && doc.accessors[*index].count != vertex_count) {
				gltf_error(attribute_where, "tiene " + std::to_string(doc.accessors[*index].count) +
					" elementos y POSITION " + std::to_string(vertex_count));
			}
			return read_accessor_floats(doc, *index, attribute_where);
		}

		gltf::Primitive read_primitive(const GltfDocument& doc, const json::Value& object, const std::string& where)
		{
			require_object(object, where);

			// mode 4 = TRIANGLES (por defecto). Tiras y abanicos (5, 6) se
			// podrían convertir; puntos y líneas no son para Renderer3D.
			const size_t mode = optional_size(object, "mode", where).value_or(4);
			if (mode != 4) {
				gltf_error(where, "mode " + std::to_string(mode) + " (solo se admiten triángulos, mode 4)");
			}

			const json::Value* attributes = optional_object(object, "attributes", where);
			if (!attributes) { gltf_error(where, "falta \"attributes\""); }

			gltf::Primitive primitive;
			primitive.material = optional_index(object, "material", array_size(doc.root, "materials"), where);

			const std::optional<std::vector<float>> positions = read_attribute(doc, *attributes, "POSITION", 0, where);
			if (!positions) { gltf_error(where + ".attributes", "falta POSITION"); }
			const size_t vertex_count = positions->size() / 3;
			const std::optional<std::vector<float>> normals = read_attribute(doc, *attributes, "NORMAL", vertex_count, where);
			const std::optional<std::vector<float>> uvs = read_attribute(doc, *attributes, "TEXCOORD_0", vertex_count, where);

			MeshData& mesh = primitive.mesh;
			mesh.vertices.resize(vertex_count);
			for (size_t v = 0; v < vertex_count; ++v)
			{
				Vertex3D& vertex = mesh.vertices[v];
				for (int k = 0; k < 3; ++k) {
					vertex.position[k] = (*positions)[v * 3 + k];
					vertex.normal[k] = normals ? (*normals)[v * 3 + k] : 0.0f;
				}
				// La UV de glTF ya tiene la (0, 0) arriba a la izquierda: tal cual.
				vertex.uv[0] = uvs ? (*uvs)[v * 2] : 0.0f;
				vertex.uv[1] = uvs ? (*uvs)[v * 2 + 1] : 0.0f;
			}

			if (const std::optional<uint32_t> indices = optional_index(object, "indices", doc.accessors.size(), where))
			{
				const std::string indices_where = where + ".indices";
				mesh.indices = read_accessor_indices(doc, *indices, indices_where);
				if (mesh.indices.size() % 3 != 0) {
					gltf_error(indices_where, std::to_string(mesh.indices.size()) + " \xC3\xADndices no son triángulos (m\xC3\xBAltiplo de 3)");
				}
				for (const uint32_t index : mesh.indices) {
					if (index >= vertex_count) {
						gltf_error(indices_where, "el \xC3\xADndice " + std::to_string(index) + " se sale de los " +
							std::to_string(vertex_count) + " v\xC3\xA9rtices");
					}
				}
			}
			else
			{
				if (vertex_count % 3 != 0) {
					gltf_error(where, "sin \xC3\xADndices, " + std::to_string(vertex_count) + " v\xC3\xA9rtices no son triángulos (m\xC3\xBAltiplo de 3)");
				}
				mesh.indices.resize(vertex_count);
				for (size_t i = 0; i < vertex_count; ++i) { mesh.indices[i] = static_cast<uint32_t>(i); }
			}

			if (!normals) {
				mesh = make_flat_shaded(mesh);
			}
			return primitive;
		}
	}

	MeshData make_flat_shaded(const MeshData& mesh)
	{
		MeshData flat;
		flat.vertices.reserve(mesh.indices.size());
		flat.indices.reserve(mesh.indices.size());
		for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
		{
			const Vertex3D& a = mesh.vertices[mesh.indices[t]];
			const Vertex3D& b = mesh.vertices[mesh.indices[t + 1]];
			const Vertex3D& c = mesh.vertices[mesh.indices[t + 2]];

			// (b - a) x (c - a), en double: un triángulo diminuto no debe
			// quedarse en 0 por redondeo.
			const double ab[3] = { double(b.position[0]) - a.position[0], double(b.position[1]) - a.position[1], double(b.position[2]) - a.position[2] };
			const double ac[3] = { double(c.position[0]) - a.position[0], double(c.position[1]) - a.position[1], double(c.position[2]) - a.position[2] };
			double n[3] = {
				ab[1] * ac[2] - ab[2] * ac[1],
				ab[2] * ac[0] - ab[0] * ac[2],
				ab[0] * ac[1] - ab[1] * ac[0],
			};
			const double length_squared = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
			if (length_squared > 0.0) {
				const double inverse = 1.0 / std::sqrt(length_squared);
				for (double& component : n) { component *= inverse; }
			}
			else {
				n[0] = 0.0; n[1] = 1.0; n[2] = 0.0;
			}

			for (const Vertex3D* corner : { &a, &b, &c })
			{
				Vertex3D vertex = *corner;
				for (int k = 0; k < 3; ++k) { vertex.normal[k] = static_cast<float>(n[k]); }
				flat.indices.push_back(static_cast<uint32_t>(flat.vertices.size()));
				flat.vertices.push_back(vertex);
			}
		}
		return flat;
	}

	std::vector<gltf::Mesh> read_meshes(const GltfDocument& doc)
	{
		std::vector<gltf::Mesh> meshes;
		const json::Array* array = optional_array(doc.root, "meshes", "meshes");
		if (!array) { return meshes; }

		meshes.reserve(array->size());
		for (size_t m = 0; m < array->size(); ++m)
		{
			const std::string where = item("meshes", m);
			const json::Value& object = (*array)[m];
			require_object(object, where);

			gltf::Mesh mesh;
			mesh.name = std::string(optional_string(object, "name", where).value_or(""));
			const json::Array* primitives = optional_array(object, "primitives", where);
			if (!primitives || primitives->empty()) { gltf_error(where, "sin \"primitives\""); }
			for (size_t p = 0; p < primitives->size(); ++p) {
				mesh.primitives.push_back(read_primitive(doc, (*primitives)[p], where + "." + item("primitives", p)));
			}
			meshes.push_back(std::move(mesh));
		}
		return meshes;
	}
}

namespace luxel::gltf
{
	Model load_gltf(std::span<const std::byte> file, const LoadExternal& load)
	{
		const detail::GltfDocument doc = detail::read_gltf_document(file, load);
		Model model;
		model.meshes = detail::read_meshes(doc);
		return model;
	}
}
