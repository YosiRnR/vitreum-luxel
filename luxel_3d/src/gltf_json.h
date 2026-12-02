#pragma once

// Ayudantes para leer el JSON de glTF (gltf_json.cpp). Los "optional_*"
// devuelven nullptr/nullopt si la clave no está y LANZAN (gltf_error con
// "where") si está pero es de otro tipo: en glTF, una propiedad con un tipo
// equivocado es un fichero roto, no "que no viene".

#include <luxel/json/json.h>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace luxel::detail
{
	// "accessors" + 3 -> "accessors[3]"
	[[nodiscard]] std::string item(std::string_view array_name, size_t index);
	// texto -> "\"texto\""
	[[nodiscard]] std::string quoted(std::string_view text);

	// Lanza si "value" no es un objeto.
	void require_object(const json::Value& value, std::string_view where);

	[[nodiscard]] const json::Array* optional_array(const json::Value& object, std::string_view key, std::string_view where);
	[[nodiscard]] const json::Value* optional_object(const json::Value& object, std::string_view key, std::string_view where);
	[[nodiscard]] std::optional<std::string_view> optional_string(const json::Value& object, std::string_view key, std::string_view where);
	[[nodiscard]] std::optional<float> optional_float(const json::Value& object, std::string_view key, std::string_view where);
	[[nodiscard]] std::optional<bool> optional_bool(const json::Value& object, std::string_view key, std::string_view where);

	// Enteros >= 0 (tamaños, desplazamientos).
	[[nodiscard]] std::optional<size_t> optional_size(const json::Value& object, std::string_view key, std::string_view where);
	[[nodiscard]] size_t require_size(const json::Value& object, std::string_view key, std::string_view where);

	// Un índice a otro array del fichero: entero >= 0 y menor que "limit".
	[[nodiscard]] std::optional<uint32_t> optional_index(const json::Value& object, std::string_view key, size_t limit, std::string_view where);

	// Tamaño del array "key" de la raíz (0 si no está). Para validar índices
	// a arrays que aún no se han leído (materials en GL2).
	[[nodiscard]] size_t array_size(const json::Value& root, std::string_view key);
}
