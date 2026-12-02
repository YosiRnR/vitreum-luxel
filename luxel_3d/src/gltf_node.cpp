// Nodos y escenas de glTF (GL4). Reglas en docs/gltf-design.md.

#include "gltf_document.h"
#include "gltf_json.h"
#include <cmath>
#include <string>

namespace luxel::detail
{
	namespace
	{
		// "translation", "rotation", "scale" o "matrix": un array de n números.
		std::optional<std::vector<float>> read_numbers(const json::Value& object, std::string_view key, size_t n, std::string_view where)
		{
			const json::Array* array = optional_array(object, key, where);
			if (!array) { return std::nullopt; }
			if (array->size() != n) {
				gltf_error(where, quoted(key) + " tiene que tener " + std::to_string(n) + " n\xC3\xBA" "meros");
			}
			std::vector<float> numbers(n);
			for (size_t i = 0; i < n; ++i)
			{
				const std::optional<double> value = (*array)[i].as_number();
				if (!value) { gltf_error(where, quoted(key) + " tiene algo que no es un n\xC3\xBA" "mero"); }
				numbers[i] = static_cast<float>(*value);
			}
			return numbers;
		}

		math::Matrix4x4 read_local_matrix(const json::Value& object, std::string_view where)
		{
			const std::optional<std::vector<float>> matrix = read_numbers(object, "matrix", 16, where);
			const std::optional<std::vector<float>> translation = read_numbers(object, "translation", 3, where);
			const std::optional<std::vector<float>> rotation = read_numbers(object, "rotation", 4, where);
			const std::optional<std::vector<float>> scale = read_numbers(object, "scale", 3, where);

			if (matrix)
			{
				// La especificación no deja mezclar las dos formas.
				if (translation || rotation || scale) {
					gltf_error(where, "\"matrix\" junto con translation/rotation/scale");
				}
				// Por columnas, como luxel: se copia tal cual.
				std::array<float, 16> values{};
				for (size_t i = 0; i < 16; ++i) { values[i] = (*matrix)[i]; }
				return math::Matrix4x4(values);
			}

			math::Matrix4x4 local = math::Matrix4x4::Identity();
			if (translation) {
				local = math::Matrix4x4::translate({ (*translation)[0], (*translation)[1], (*translation)[2] });
			}
			if (rotation)
			{
				// glTF exige un cuaternión unitario; los exportadores lo dejan
				// "casi" unitario (floats), así que se normaliza. De longitud 0
				// no es un giro.
				const std::vector<float>& q = *rotation;
				const double length = std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3]);
				if (!(length > 1e-6)) { gltf_error(where, "\"rotation\" no es un cuaterni\xC3\xB3n v\xC3\xA1lido (longitud 0)"); }
				const float inverse = static_cast<float>(1.0 / length);
				local = local * gltf::rotation_from_quaternion(q[0] * inverse, q[1] * inverse, q[2] * inverse, q[3] * inverse);
			}
			if (scale) {
				local = local * math::Matrix4x4::scale({ (*scale)[0], (*scale)[1], (*scale)[2] });
			}
			return local;
		}
	}

	std::vector<gltf::Node> read_nodes(const GltfDocument& doc)
	{
		std::vector<gltf::Node> nodes;
		const json::Array* array = optional_array(doc.root, "nodes", "nodes");
		if (!array) { return nodes; }
		const size_t mesh_count = array_size(doc.root, "meshes");

		nodes.reserve(array->size());
		for (size_t i = 0; i < array->size(); ++i)
		{
			const std::string where = item("nodes", i);
			const json::Value& object = (*array)[i];
			require_object(object, where);

			gltf::Node node;
			node.name = std::string(optional_string(object, "name", where).value_or(""));
			node.mesh = optional_index(object, "mesh", mesh_count, where);
			node.local = read_local_matrix(object, where);
			if (const json::Array* children = optional_array(object, "children", where))
			{
				for (size_t c = 0; c < children->size(); ++c)
				{
					const std::optional<size_t> child = (*children)[c].as_int<size_t>();
					if (!child || *child >= array->size()) {
						gltf_error(where, "children[" + std::to_string(c) + "] no es un nodo que exista");
					}
					node.children.push_back(static_cast<uint32_t>(*child));
				}
			}
			nodes.push_back(std::move(node));
		}

		// Árboles: cada nodo, como mucho un padre (también evita que un nodo
		// salga dos veces en la lista de hijos del mismo padre)...
		constexpr uint32_t k_no_parent = ~0u;
		std::vector<uint32_t> parent(nodes.size(), k_no_parent);
		for (uint32_t i = 0; i < nodes.size(); ++i)
		{
			for (const uint32_t child : nodes[i].children)
			{
				if (parent[child] != k_no_parent) {
					gltf_error(item("nodes", child), "es hijo de dos nodos (" + std::to_string(parent[child]) +
						" y " + std::to_string(i) + ") o est\xC3\xA1 repetido");
				}
				parent[child] = i;
			}
		}
		// ... y sin ciclos. Con un padre como mucho, subir de padre en padre
		// tiene que acabar en una raíz; si se vuelve a un nodo del camino que
		// se está subiendo, hay un ciclo (un nodo que es su propio hijo cae en
		// el primer paso). Cada nodo que llega a una raíz se marca, y el
		// siguiente camino se para al tocarlo: así cada nodo se visita UNA vez.
		// (Subir hasta arriba desde cada nodo sin marcar es O(N²): con una
		// cadena de 100.000 nodos, 5.000 millones de pasos.)
		enum class Visit : uint8_t { Unknown, OnPath, ReachesRoot };
		std::vector<Visit> visit(nodes.size(), Visit::Unknown);
		std::vector<uint32_t> path;
		for (uint32_t i = 0; i < nodes.size(); ++i)
		{
			path.clear();
			uint32_t current = i;
			while (current != k_no_parent && visit[current] == Visit::Unknown)
			{
				visit[current] = Visit::OnPath;
				path.push_back(current);
				current = parent[current];
			}
			if (current != k_no_parent && visit[current] == Visit::OnPath) {
				gltf_error(item("nodes", current), "est\xC3\xA1 en un ciclo de nodos");
			}
			for (const uint32_t node : path) { visit[node] = Visit::ReachesRoot; }
		}
		return nodes;
	}

	void read_scenes(const GltfDocument& doc, gltf::Model& model)
	{
		const size_t node_count = model.nodes.size();
		std::vector<bool> is_child(node_count, false);
		for (const gltf::Node& node : model.nodes) {
			for (const uint32_t child : node.children) { is_child[child] = true; }
		}

		if (const json::Array* array = optional_array(doc.root, "scenes", "scenes"))
		{
			for (size_t i = 0; i < array->size(); ++i)
			{
				const std::string where = item("scenes", i);
				const json::Value& object = (*array)[i];
				require_object(object, where);

				gltf::Scene scene;
				scene.name = std::string(optional_string(object, "name", where).value_or(""));
				if (const json::Array* nodes = optional_array(object, "nodes", where))
				{
					for (size_t n = 0; n < nodes->size(); ++n)
					{
						const std::optional<size_t> node = (*nodes)[n].as_int<size_t>();
						const std::string node_where = where + ".nodes[" + std::to_string(n) + "]";
						if (!node || *node >= node_count) { gltf_error(node_where, "no es un nodo que exista"); }
						if (is_child[*node]) { gltf_error(node_where, "el nodo " + std::to_string(*node) + " no es ra\xC3\xADz (tiene padre)"); }
						scene.nodes.push_back(static_cast<uint32_t>(*node));
					}
				}
				model.scenes.push_back(std::move(scene));
			}
		}
		model.scene = optional_index(doc.root, "scene", model.scenes.size(), "scene");
	}
}

namespace luxel::gltf
{
	math::Matrix4x4 rotation_from_quaternion(float x, float y, float z, float w)
	{
		// La fórmula de siempre para un cuaternión unitario, escrita por
		// columnas (m[columna * 4 + fila]).
		math::Matrix4x4 r = math::Matrix4x4::Identity();
		r.m[0] = 1 - 2 * (y * y + z * z);   // columna 0: adónde va +X
		r.m[1] = 2 * (x * y + z * w);
		r.m[2] = 2 * (x * z - y * w);
		r.m[4] = 2 * (x * y - z * w);       // columna 1: adónde va +Y
		r.m[5] = 1 - 2 * (x * x + z * z);
		r.m[6] = 2 * (y * z + x * w);
		r.m[8] = 2 * (x * z + y * w);       // columna 2: adónde va +Z
		r.m[9] = 2 * (y * z - x * w);
		r.m[10] = 1 - 2 * (x * x + y * y);
		return r;
	}

	std::vector<Instance> instances(const Model& model, const math::Matrix4x4& root)
	{
		std::vector<Instance> result;

		// Sin nodos: cada malla en el origen.
		if (model.nodes.empty())
		{
			for (uint32_t m = 0; m < model.meshes.size(); ++m) {
				result.push_back({ m, root, 0 });
			}
			return result;
		}

		// Las raíces de la escena elegida.
		std::vector<uint32_t> roots;
		if (!model.scenes.empty()) {
			roots = model.scenes[model.scene.value_or(0)].nodes;
		}
		else {
			std::vector<bool> is_child(model.nodes.size(), false);
			for (const Node& node : model.nodes) {
				for (const uint32_t child : node.children) { is_child[child] = true; }
			}
			for (uint32_t i = 0; i < model.nodes.size(); ++i) {
				if (!is_child[i]) { roots.push_back(i); }
			}
		}

		// Recorrido en profundidad con una pila propia (sin recursión: un
		// fichero con una cadena de 100.000 nodos no desborda la pila). Se
		// meten en orden inverso para sacarlos en el del fichero. Los nodos ya
		// se comprobaron (árboles, sin ciclos).
		struct Pending { uint32_t node; math::Matrix4x4 parent_world; };
		std::vector<Pending> stack;
		for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
			stack.push_back({ *it, root });
		}
		while (!stack.empty())
		{
			const Pending pending = stack.back();
			stack.pop_back();
			const Node& node = model.nodes[pending.node];
			const math::Matrix4x4 world = pending.parent_world * node.local;
			if (node.mesh) {
				result.push_back({ *node.mesh, world, pending.node });
			}
			for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
				stack.push_back({ *it, world });
			}
		}
		return result;
	}
}
