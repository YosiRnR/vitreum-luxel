#pragma once

#include <luxel/mesh.h>
#include <string>
#include <string_view>
#include <vector>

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
	// Se ignoran: comentarios (#), o, g, s, mtllib, l, p y vp.
	// usemtl reparte las caras en partes (parse_obj_parts); parse_obj las junta.
	//
	// Convenciones: OBJ ya es +Y arriba y antihorario visto desde fuera (como
	// luxel); su V crece hacia arriba y la de luxel hacia abajo, así que la UV
	// sale con v' = 1 - v. Sin normales en el fichero, se calculan suavizadas.
	//
	// Lanza std::runtime_error con el número de línea si algo está mal
	// ("obj línea 12: índice 9 fuera de rango (hay 8 posiciones)").
	[[nodiscard]] MeshData parse_obj(std::string_view text);

	// Un trozo del modelo con un solo material (M5a): todas las caras que van
	// tras un "usemtl <material>" (estén donde estén en el fichero). Las caras
	// de antes del primer "usemtl" forman la parte de material "".
	struct ObjPart
	{
		std::string material;
		MeshData mesh;
	};

	// Como parse_obj, pero una malla por material, en el orden en que aparece
	// cada material por primera vez (sin partes vacías). Cada parte es una
	// malla independiente: sus vértices, sus índices desde 0 y sus normales
	// calculadas solo con sus caras. Así cada parte puede ir con su material
	// (la corteza opaca, las hojas recortadas por alfa y por las dos caras).
	// Mismos errores que parse_obj.
	// Con varios errores, puede no salir el primero del fichero
	[[nodiscard]] std::vector<ObjPart> parse_obj_parts(std::string_view text);
}
