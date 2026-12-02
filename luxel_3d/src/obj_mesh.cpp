#include "obj_reader.h"

#include <luxel/math/vectors.h>
#include <luxel/obj.h>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <utility>
#include <span>
#include <algorithm>

// Paso 2 del lector de OBJ: ObjData (en crudo) -> MeshData.
//
//   M2: resolver índices, juntar esquinas repetidas, abanico y V volteada.
//   M3: normales que faltan, suavizadas por posición y ponderadas por área.
//
// Probado en tests/test_renderer3d (casos 9 a 18).

namespace luxel::detail
{
	namespace
	{
		// Marca de "no viene" (uv o normal ausentes). Nunca es un índice
		// válido: el más alto posible es count - 1, y count es uint32_t.
		constexpr uint32_t kMissingIndex = std::numeric_limits<uint32_t>::max();

		// Un índice del fichero a base 0, o kMissingIndex si no viene (raw = 0).
		//   count: cuántos había definidos antes de la línea (ObjFace::*_count).
		//   what:  "posiciones", "UV" o "normales", para el mensaje.
		// Con count = 8: 1 -> 0, 8 -> 7, -1 -> 7, -8 -> 0; 9 y -9 -> obj_error
		// ("índice 9 fuera de rango (hay 8 posiciones)"). Las cuentas van en
		// 64 bits con signo: mezclar int32_t y uint32_t convertiría el -1 en
		// 4.294.967.295.
		uint32_t resolve_index(int32_t raw, uint32_t count, size_t line, std::string_view what)
		{
			if (raw == 0)
			{
				return kMissingIndex;
			}

			const int64_t r = static_cast<int64_t>(raw);
			const int64_t c = static_cast<int64_t>(count);
			const int64_t idx = (r > 0) ? (r - 1) : (c + r);

			if (idx < 0 || idx >= c)
			{
				obj_error(
					line,
					"índice " + std::to_string(raw) + " fuera de rango (hay " +
					std::to_string(count) + " " + std::string(what) + ")");
			}

			return static_cast<uint32_t>(idx);
		}

		// Una esquina ya resuelta. Un vértice de luxel es (posición, UV,
		// normal) juntos: en un cubo, la posición 1 va con 3 normales (una por
		// cara) y son 3 vértices, pero las dos esquinas "1//1" de los dos
		// triángulos de una misma cara son el MISMO vértice.
		struct CornerKey
		{
			uint32_t    pos{ kMissingIndex };
			uint32_t     uv{ kMissingIndex };
			uint32_t normal{ kMissingIndex };

			bool operator==(const CornerKey&) const = default;
		};

		// h = (pos * 31 + uv) * 31 + normal: cada campo pesa distinto, como
		// los dígitos de un número, así (1, 2, 3) y (3, 2, 1) no coinciden (con
		// XOR sí). size_t es sin signo: desbordar da la vuelta, sin problema.
		struct CornerKeyHash
		{
			size_t operator()(const CornerKey& key) const
			{
				size_t h = std::hash<uint32_t>{}(key.pos);
				h = h * 31 + std::hash<uint32_t>{}(key.uv);
				h = h * 31 + std::hash<uint32_t>{}(key.normal);
				return h;
			}
		};

	} // namespace

	MeshData build_obj_mesh(const ObjData& obj, std::span<const ObjFace> faces)
	{
		MeshData mesh;
		// Esquina -> índice en mesh.vertices.
		std::unordered_map<CornerKey, uint32_t, CornerKeyHash> cache;

		// Índices de vértice de las esquinas de la cara actual (reutilizado:
		// solo reserva memoria en las primeras caras).
		std::vector<uint32_t> face_indices;

		// Paralelos a mesh.vertices (para el M3): si el vértice vino sin "vn"
		// y de qué posición del fichero sale.
		std::vector<uint8_t> needs_normal;
		std::vector<uint32_t> pos_indices;

		for (const auto& face : faces)
		{
			face_indices.clear();

			for (uint32_t i = 0; i < face.corner_count; ++i)
			{
				const auto& corner = obj.corners[face.first_corner + i];

				const CornerKey key{
					.pos    = resolve_index(corner.position, face.position_count, face.line, "posiciones"),
					.uv     = resolve_index(corner.uv, face.uv_count, face.line, "UV"),
					.normal = resolve_index(corner.normal, face.normal_count, face.line, "normales"),
				};
				
				// Nuevo: su índice es el tamaño de vertices ANTES del push_back.
				// UV con v' = 1 - v (en OBJ la V crece hacia arriba; en luxel la
				// (0,0) es la esquina de arriba, R1c). Sin normal, se calcula al final (M3).
				const auto [it, inserted] = cache.try_emplace(key, static_cast<uint32_t>(mesh.vertices.size()));
				if (inserted)
				{
					Vertex3D v{};

					const auto& p = obj.positions[key.pos];
					v.position[0] = p[0];
					v.position[1] = p[1];
					v.position[2] = p[2];

					if (key.uv != kMissingIndex)
					{
						const auto& t = obj.uvs[key.uv];
						v.uv[0] = t[0];
						v.uv[1] = 1.0f - t[1];
					}

					if (key.normal != kMissingIndex)
					{
						const auto& n = obj.normals[key.normal];
						v.normal[0] = n[0];
						v.normal[1] = n[1];
						v.normal[2] = n[2];
					}

					pos_indices.push_back(key.pos);
					needs_normal.push_back(key.normal == kMissingIndex ? 1 : 0);

					mesh.vertices.push_back(v);
				}

				face_indices.push_back(it->second);
			}

			// Abanico: k esquinas = k - 2 triángulos (0,1,2), (0,2,3)... sin
			// cambiar el orden (OBJ ya es antihorario visto desde fuera).
			for (size_t i = 1; i + 1 < face_indices.size(); ++i)
			{
				mesh.indices.push_back(face_indices[0]);
				mesh.indices.push_back(face_indices[i]);
				mesh.indices.push_back(face_indices[i + 1]);
			}
		}

		// M3: normales de los vértices que vinieron sin "vn".
		//   - Se suman POR POSICIÓN, no por vértice: en una costura de la UV la
		//     misma posición da dos vértices, y sumando por vértice cada lado se
		//     quedaría con sus triángulos y se vería una línea en la luz.
		//   - Cada triángulo suma (b - a) x (c - a) SIN normalizar: su longitud
		//     es el doble de su área, así que pondera por área (cómo esté
		//     triangulada una zona plana no cambia lo que pesa).
		//   - Los triángulos cuyos vértices traen todos "vn" no suman: una
		//     normal del fichero no se mezcla con las calculadas.
		//   - Al normalizar no se usa Vector3f::normalized(): su umbral es
		//     absoluto (1e-6) y un modelo diminuto pero válido caería en él.
		//     Solo una suma exactamente nula usa la normal de repuesto (0, 1, 0).

		std::vector<luxel::math::Vector3f> pos_normals(obj.positions.size());

		for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
		{
			uint32_t a = mesh.indices[i + 0];
			uint32_t b = mesh.indices[i + 1];
			uint32_t c = mesh.indices[i + 2];

			if (!needs_normal[a] && !needs_normal[b] && !needs_normal[c]) {
				continue;
			}

			const auto& pos_a = mesh.vertices[a].position;
			const auto& pos_b = mesh.vertices[b].position;
			const auto& pos_c = mesh.vertices[c].position;

			const luxel::math::Vector3f vec_a{ pos_a[0], pos_a[1], pos_a[2] };
			const luxel::math::Vector3f vec_b{ pos_b[0], pos_b[1], pos_b[2] };
			const luxel::math::Vector3f vec_c{ pos_c[0], pos_c[1], pos_c[2] };

			const luxel::math::Vector3f face_normal = cross(vec_b - vec_a, vec_c - vec_a);

			auto add_to_pos_normal = [&](uint32_t vertex_idx)
				{
					if (needs_normal[vertex_idx]) {
						pos_normals[pos_indices[vertex_idx]] += face_normal;
					}
				};

			add_to_pos_normal(a);
			add_to_pos_normal(b);
			add_to_pos_normal(c);
		}

		// Normalizar
		for (auto& pn : pos_normals)
		{
			const float len_sq = pn.lengthSquared();

			if (len_sq > 0.0f) {
				pn *= (1.0f / std::sqrt(len_sq));
			}
			else {
				pn = luxel::math::Vector3f{ 0.0f, 1.0f, 0.0f };
			}
		}

		for (size_t i = 0; i < mesh.vertices.size(); ++i)
		{
			if (!needs_normal[i]) {
				continue;
			}

			const auto& n = pos_normals[pos_indices[i]];
			mesh.vertices[i].normal[0] = n.x;
			mesh.vertices[i].normal[1] = n.y;
			mesh.vertices[i].normal[2] = n.z;
		}

		return mesh;
	}

} // namespace luxel::detail

namespace luxel
{
	std::vector<ObjPart> parse_obj_parts(std::string_view text)
	{
		auto obj_data = detail::read_obj(text);

		std::stable_sort(obj_data.faces.begin(), obj_data.faces.end(),
			[](const detail::ObjFace& a, const detail::ObjFace& b) {
				return a.material < b.material;
			});

		std::vector<ObjPart> parts;
		parts.reserve(obj_data.materials.size());

		size_t i = 0;
		while (i < obj_data.faces.size())
		{
			const auto material_index   = obj_data.faces[i].material;
			const std::string& material = obj_data.materials[material_index];
			size_t j = i + 1;
			while (j < obj_data.faces.size() && obj_data.faces[j].material == material_index) {
				++j;
			}
			std::span<const detail::ObjFace> faces_span(obj_data.faces.data() + i, j - i);
			i = j;
			auto mesh_part = detail::build_obj_mesh(obj_data, faces_span);
			parts.push_back({ material, std::move(mesh_part) });
		}

		return parts;
	}

} // namespace luxel
