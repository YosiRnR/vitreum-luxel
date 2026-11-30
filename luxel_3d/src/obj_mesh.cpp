#include "obj_reader.h"

#include <stdexcept>
#include <unordered_map>

// Paso 2 del lector de OBJ: ObjData (en crudo) -> MeshData.
//
//   M2 (TUYO): resolver índices, juntar esquinas repetidas, abanico y V.
//   M3 (TUYO, después): normales que faltan.
//
// Los tests ya están escritos en tests/test_renderer3d (casos 9 a 12): pon
// k_obj_m2_done a true en el test cuando quieras que se ejecuten.

namespace luxel::detail
{
	namespace
	{
		// --------------------------------------------------------------------
		// M2.1: resolver UN índice del fichero a base 0.
		//
		//   raw:   el índice tal cual (ObjCorner): > 0, < 0, o 0 = no viene.
		//   count: cuántos había definidos antes de la línea (ObjFace::*_count).
		//   what:  "posiciones", "UV" o "normales", para el mensaje.
		//
		// Ejemplos con count = 8:
		//   raw = 1  -> 0        raw = 8  -> 7        raw = 9 -> error
		//   raw = -1 -> 7        raw = -8 -> 0        raw = -9 -> error
		//   raw = 0  -> -1 (ausente; decide tú qué valor usar de marca)
		//
		// Mensaje de error (obj_error ya pone "obj línea N: "):
		//   "índice 9 fuera de rango (hay 8 posiciones)"
		//
		// Pistas:
		//   - ¿De qué tipo devuelves? Los válidos van de 0 a count - 1 y te
		//     hace falta una marca para "no viene".
		//   - Cuidado con mezclar int32_t y uint32_t en las comparaciones: si
		//     comparas -1 con un uint32_t, el -1 se convierte en 4.294.967.295.
		//     Pásalo todo a un entero con signo de 64 bits antes de comparar.
		//   - El 0 no puede llegar con "viene" (read_obj ya lo rechaza).
		// --------------------------------------------------------------------

		// --------------------------------------------------------------------
		// M2.2: la clave de una esquina YA resuelta, para juntar repetidas.
		//
		// Un vértice de luxel es (posición, normal, UV) juntos. En OBJ cada
		// cosa tiene su lista y una esquina las combina: en un cubo, la
		// posición 1 aparece con 3 normales distintas (una por cara) -> son 3
		// vértices; pero las 2 esquinas "1//1" de los dos triángulos de la
		// misma cara son el MISMO vértice y deben dar el mismo índice.
		//
		// unordered_map<Clave, uint32_t>: clave -> índice en MeshData::vertices.
		//
		// Pistas:
		//   - La clave son tres enteros (pos, uv, normal) y necesita operator==
		//     (en C++20: "bool operator==(const Clave&) const = default;").
		//   - Y un hash: una struct con "size_t operator()(const Clave&) const"
		//     que se pasa como tercer parámetro de plantilla del mapa. ¿Cómo
		//     mezclas tres números en uno de forma que (1, 2, 3) y (3, 2, 1) no
		//     den lo mismo? Piensa en por qué "a ^ b ^ c" es mala idea.
		//   - Los ausentes: ¿qué valor tiene la uv/normal en la clave cuando no
		//     viene? Tiene que ser el mismo siempre, para que dos "5//2"
		//     coincidan.
		// --------------------------------------------------------------------
	}

	MeshData build_obj_mesh(const ObjData& obj)
	{
		// --------------------------------------------------------------------
		// M2.3: recorrer las caras.
		//
		// Por cada cara (sus esquinas: obj.corners[first_corner + i]):
		//   1. Resolver los 3 índices de cada esquina con su *_count de la cara.
		//   2. Buscar la clave en el mapa; si no está, crear el Vertex3D:
		//        position = obj.positions[p]
		//        uv       = (u, 1 - v) de obj.uvs[t], o (0, 0) si no viene
		//                   (en OBJ la V crece hacia ARRIBA; en luxel la (0,0)
		//                   es la esquina de arriba: R1c)
		//        normal   = obj.normals[n], o (0, 0, 0) si no viene (M3)
		//      y apuntar su índice en el mapa.
		//   3. Abanico: una cara de k esquinas da k - 2 triángulos
		//        (0, 1, 2), (0, 2, 3), (0, 3, 4)...
		//      sin cambiar el orden: OBJ ya es antihorario visto desde fuera.
		//
		// Para pensar: ¿te conviene resolver primero TODAS las esquinas de la
		// cara a índices de vértice (un vector pequeño reutilizado) y luego
		// hacer el abanico, o hacerlo a la vez?
		//
		// M3, más adelante: las esquinas sin normal se calcularán sumando el
		// producto vectorial de cada cara. Déjalo en (0, 0, 0) por ahora; el
		// test 12 solo mira las caras que traen "vn".
		// --------------------------------------------------------------------
		(void)obj;
		throw std::logic_error("build_obj_mesh: pendiente (hito M2)");
	}
}
