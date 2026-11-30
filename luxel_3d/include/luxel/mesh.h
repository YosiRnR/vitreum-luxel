#pragma once

#include <luxel/buffer.h>
#include <luxel/device.h>
#include <cstdint>
#include <span>
#include <vector>

namespace luxel
{
	// Vértice de luxel_3d (R5f). Hay UN solo formato para todas las mallas: con
	// vertex pulling no hay "vertex input layout" en el pipeline, así que es el
	// shader quien sabe cómo leer los bytes, y lo más sencillo es que siempre
	// sean estos 32. Arrays de float (no Vector3f) para que el formato en GPU no
	// dependa de cómo estén hechas las matemáticas.
	//
	//   position: en el espacio del objeto.
	//   normal:   de longitud 1, hacia FUERA de la superficie.
	//   uv:       (0,0) arriba a la izquierda de la textura (convención de R1c).
	struct Vertex3D
	{
		float position[3];
		float normal[3];
		float uv[2];
	};
	static_assert(sizeof(Vertex3D) == 32, "los shaders de luxel_3d leen los vértices de 32 en 32 bytes");

	// Una malla en la CPU: lo que sale de un generador (make_cube, make_sphere)
	// o, más adelante, de un cargador de ficheros. Se puede inspeccionar y
	// probar sin GPU; Mesh la sube.
	//
	// Contrato: cada 3 índices son un triángulo ANTIHORARIO visto desde fuera
	// (la cara frontal de luxel; con CullMode::Back se ve la de fuera).
	struct MeshData
	{
		std::vector<Vertex3D> vertices;
		std::vector<uint32_t> indices;
	};

	// Una malla en la GPU: buffer de vértices (Storage, para leerlo por vertex
	// pulling con su hueco bindless) + buffer de índices (uint32: un modelo de
	// verdad pasa enseguida de 65.536 vértices).
	//
	// Solo movible (como los Ref que guarda, copiarla no tendría sentido: dos
	// Mesh compartirían buffers sin saberlo). Los buffers se destruyen con la
	// destrucción diferida, así que se puede soltar una malla en mitad de un
	// frame aunque la GPU aún la esté usando.
	class Mesh
	{
	public:
		// Lanza invalid_argument si no hay vértices o índices, si el número de
		// índices no es múltiplo de 3 o si algún índice se sale de los vértices.
		Mesh(Device& device, std::span<const Vertex3D> vertices, std::span<const uint32_t> indices);
		Mesh(Device& device, const MeshData& data) : Mesh(device, data.vertices, data.indices) {}

		Mesh(Mesh&&) noexcept = default;
		Mesh& operator=(Mesh&&) noexcept = default;
		Mesh(const Mesh&) = delete;
		Mesh& operator=(const Mesh&) = delete;

		[[nodiscard]] Buffer& vertices() const noexcept { return *m_vertices; }
		[[nodiscard]] Buffer& indices() const noexcept { return *m_indices; }
		[[nodiscard]] uint32_t vertex_count() const noexcept { return m_vertex_count; }
		[[nodiscard]] uint32_t index_count() const noexcept { return m_index_count; }

	private:
		Ref<Buffer> m_vertices;
		Ref<Buffer> m_indices;
		uint32_t m_vertex_count{ 0 };
		uint32_t m_index_count{ 0 };
	};

	// Generadores (solo CPU). Centrados en el origen.

	// Cubo de lado `size`: 24 vértices (cada esquina repetida en sus 3 caras,
	// porque la normal es distinta en cada una) y 36 índices. Caras en el orden
	// +Z, -Z, +X, -X, +Y, -Y; cada cara lleva la textura entera (UV 0..1).
	[[nodiscard]] MeshData make_cube(float size = 1.0f);

	// Esfera UV de radio `radius`: `rings` franjas de polo a polo (latitud) y
	// `sectors` gajos alrededor del eje Y (longitud). Lanza invalid_argument si
	// rings < 2, sectors < 3 o radius <= 0. Detalles en primitives.cpp.
	[[nodiscard]] MeshData make_sphere(float radius = 0.5f, uint32_t rings = 16, uint32_t sectors = 32);

	// Rectángulo de width x height en el plano XY, mirando a +Z (su cara de
	// delante se ve desde +Z, que es donde está una cámara sin girar): 4
	// vértices y 6 índices (2 triángulos antihorarios vistos desde +Z), normal
	// (0, 0, 1) y la textura derecha: UV (0, 0) en la esquina de arriba a la
	// izquierda (-w/2, +h/2) y (1, 1) en la de abajo a la derecha (+w/2, -h/2).
	// Para sprites en el mundo 3D (G2). Lanza invalid_argument si width o
	// height no son positivos.
	[[nodiscard]] MeshData make_quad(float width = 1.0f, float height = 1.0f);
}
