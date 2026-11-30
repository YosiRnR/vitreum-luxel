#pragma once

#include <luxel/mesh.h>
#include <string_view>

namespace luxel
{
	// Lector de mallas en formato Wavefront OBJ (hito M). Recibe el TEXTO del
	// fichero, no una ruta: el núcleo de luxel no lee ficheros. La aplicación
	// lo lee y hace
	//
	//     luxel::Mesh mesh(device, luxel::parse_obj(texto));
	//
	// Lo que entiende:
	//   v x y z      posición (un cuarto número o un color detrás se ignoran)
	//   vt u [v]     coordenada de textura
	//   vn x y z     normal
	//   f a b c ...  cara de 3 o más esquinas; cada esquina es "p", "p/t",
	//                "p//n" o "p/t/n". Índices desde 1; los negativos cuentan
	//                hacia atrás desde lo definido hasta esa línea (-1 = el
	//                último). Las de más de 3 lados se parten en abanico.
	// Se ignoran: comentarios (#), o, g, s, usemtl, mtllib, l, p y vp.
	//
	// Convenciones: OBJ ya es +Y arriba y antihorario visto desde fuera (como
	// luxel); su V crece hacia arriba y la de luxel hacia abajo, así que la UV
	// sale con v' = 1 - v. Sin normales en el fichero, se calculan suavizadas.
	//
	// Lanza std::runtime_error con el número de línea si algo está mal
	// ("obj línea 12: índice 9 fuera de rango (hay 8 posiciones)").
	[[nodiscard]] MeshData parse_obj(std::string_view text);
}
