#pragma once

// Lector de OBJ (hito M), por dentro. Solo std: se prueba sin GPU en
// tests/test_renderer3d.
//
// Va en dos pasos:
//   1. read_obj (M1, obj_reader.cpp): el texto -> ObjData, "en crudo". Lee
//      líneas y palabras, convierte los números y comprueba la SINTAXIS, pero
//      los índices de las caras quedan tal cual vienen en el fichero.
//   2. build_obj_mesh (M2/M3, obj_mesh.cpp): ObjData -> MeshData. Resuelve los
//      índices, junta las esquinas repetidas, triangula y calcula normales.

#include <luxel/mesh.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <span>

namespace luxel::detail
{
	// Una esquina de una cara, con los índices TAL CUAL en el fichero:
	// desde 1, negativos = contando hacia atrás, y 0 = no viene (OBJ nunca usa
	// el 0, así que sirve de marca). Ejemplos:
	//   "7"      -> { 7, 0, 0 }
	//   "7/3"    -> { 7, 3, 0 }
	//   "7//2"   -> { 7, 0, 2 }
	//   "-1/-1/-1" -> { -1, -1, -1 }
	struct ObjCorner
	{
		int32_t position = 0;
		int32_t uv = 0;
		int32_t normal = 0;
	};

	// Una cara: sus esquinas son corners[first_corner .. first_corner + corner_count)
	// de ObjData (todas en un solo vector: un modelo tiene decenas de miles de
	// caras y un vector por cara serían otras tantas reservas de memoria).
	//
	// Los *_count dicen cuántas posiciones, UV y normales había definidas
	// ANTES de esta línea: es lo que hace falta para resolver los negativos
	// (-1 = la última de esas) y para comprobar el rango de los positivos.
	struct ObjFace
	{
		size_t line = 0;               // para los mensajes de error
		uint32_t material = 0;         // número en ObjData::materials (M5a)
		uint32_t first_corner = 0;
		uint32_t corner_count = 0;     // 3 o más
		uint32_t position_count = 0;
		uint32_t uv_count = 0;
		uint32_t normal_count = 0;
	};

	struct ObjData
	{
		std::vector<std::array<float, 3>> positions;
		std::vector<std::array<float, 2>> uvs;     // (u, v) del fichero: V SIN voltear
		std::vector<std::array<float, 3>> normals; // tal cual (puede que sin normalizar)
		std::vector<ObjCorner> corners;
		std::vector<ObjFace> faces;
		// Nombres de material (los de "usemtl"; "" = las caras de antes del primero),
		// sin repetir y en el orden en que los usa la primera cara. Solo están los
		// que usa alguna cara: un "usemtl" sin caras detrás no se apunta.
		std::vector<std::string> materials;
	};

	// Lanza std::runtime_error("obj línea <line>: <message>"). La usan los dos
	// pasos, para que todos los errores digan lo mismo.
	[[noreturn]] void obj_error(size_t line, std::string_view message);

	// Paso 1 (M1). Lanza obj_error si una línea está mal escrita: palabra clave
	// desconocida, número que no lo es o le faltan, índice 0, esquina con más
	// de 3 partes o sin posición, cara de menos de 3 esquinas...
	[[nodiscard]] ObjData read_obj(std::string_view text);

	// Paso 2 (M2 y M3). Lanza obj_error si un índice se sale de lo definido.
	[[nodiscard]] MeshData build_obj_mesh(const ObjData& obj, std::span<const ObjFace> faces);
}
