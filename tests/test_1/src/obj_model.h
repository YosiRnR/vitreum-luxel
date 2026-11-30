#pragma once

#include <luxel/device.h>
#include <luxel/math/matrix4.h>
#include <luxel/mesh.h>
#include <cstdint>
#include <optional>
#include <string>

// Modelos OBJ de tests/assets para la escena 3D (hito M4).
//
// El núcleo de luxel no lee ficheros: parse_obj recibe el texto. Leer el
// fichero es cosa de la aplicación, y eso es lo que hace esta pieza.

// Lee un fichero entero tal cual (en binario: sin traducir los "\r\n", que
// parse_obj ya sabe quitar). nullopt si no se puede abrir.
[[nodiscard]] std::optional<std::string> read_text_file(const std::string& path);

// Un modelo cargado, o el motivo por el que no se pudo cargar.
struct ObjModel
{
	std::string file_name;                 // como se pidió ("suzanne.obj")
	std::optional<luxel::Mesh> mesh;       // vacío si algo falló
	luxel::math::Matrix4x4 fit;            // fit_model: tamaño y sitio comunes
	uint32_t vertex_count{ 0 };
	uint32_t index_count{ 0 };
	std::string error;                     // si no hay malla: por qué (para el HUD)
};

// Lee tests/assets/<file_name>, hace parse_obj y sube la malla. No lanza: si
// el fichero no está, si parse_obj lanza (el mensaje lleva la línea) o si Mesh
// lo rechaza, devuelve el modelo sin malla y con el error, y lo avisa por la
// consola. `size`: el lado más largo del modelo en la escena (fit_model).
[[nodiscard]] ObjModel load_obj_model(luxel::Device& device, const std::string& file_name, float size);
