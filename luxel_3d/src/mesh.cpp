#include <luxel/mesh.h>

#include <stdexcept>
#include <string>

namespace luxel
{
	Mesh::Mesh(Device& device, std::span<const Vertex3D> vertices, std::span<const uint32_t> indices)
	{
		// Todo se comprueba ANTES de crear nada: si algo no vale, no se queda un
		// buffer a medio subir.
		if (vertices.empty() || indices.empty()) {
			throw std::invalid_argument("Mesh: hacen falta vértices e índices");
		}
		if (indices.size() % 3 != 0) {
			throw std::invalid_argument("Mesh: el número de índices debe ser múltiplo de 3 (triángulos)");
		}
		for (size_t i = 0; i < indices.size(); ++i)
		{
			// Un índice fuera de rango haría que el shader leyera fuera del
			// buffer de vértices: en la GPU eso no avisa, pinta basura.
			if (indices[i] >= vertices.size()) {
				throw std::invalid_argument("Mesh: el índice " + std::to_string(i) + " vale "
					+ std::to_string(indices[i]) + " y solo hay " + std::to_string(vertices.size()) + " vértices");
			}
		}

		m_vertices     = device.create_buffer(BufferDescriptor::from_data(vertices, BufferUsage::Storage));
		m_indices      = device.create_buffer(BufferDescriptor::from_data(indices, BufferUsage::Index));
		m_vertex_count = static_cast<uint32_t>(vertices.size());
		m_index_count  = static_cast<uint32_t>(indices.size());
	}
}
