// Ayudantes para leer el JSON de glTF (los usan el documento, las mallas,
// los materiales y los nodos). Todos lanzan con gltf_error y la ruta.

#include "gltf_json.h"
#include "gltf_document.h"

namespace luxel::detail
{
	std::string item(std::string_view array_name, size_t index)
	{
		return std::string(array_name) + "[" + std::to_string(index) + "]";
	}

	std::string quoted(std::string_view text)
	{
		return "\"" + std::string(text) + "\"";
	}

	// Una propiedad opcional que, si viene, tiene que ser un array.
	const json::Array* optional_array(const json::Value& object, std::string_view key, std::string_view where)
	{
		const json::Value* value = object.find(key);
		if (!value) { return nullptr; }
		const json::Array* array = value->as_array();
		if (!array) { gltf_error(where, quoted(key) + " no es un array"); }
		return array;
	}

	// Un entero >= 0 opcional (los índices y los tamaños de glTF).
	std::optional<size_t> optional_size(const json::Value& object, std::string_view key, std::string_view where)
	{
		const json::Value* value = object.find(key);
		if (!value) { return std::nullopt; }
		const std::optional<size_t> number = value->as_int<size_t>();
		if (!number) { gltf_error(where, quoted(key) + " no es un entero >= 0"); }
		return number;
	}

	size_t require_size(const json::Value& object, std::string_view key, std::string_view where)
	{
		const std::optional<size_t> number = optional_size(object, key, where);
		if (!number) { gltf_error(where, "falta " + quoted(key)); }
		return *number;
	}

	// Un índice a otro array del fichero (bufferView, buffer...): entero
	// >= 0 y menor que "limit".
	std::optional<uint32_t> optional_index(const json::Value& object, std::string_view key, size_t limit, std::string_view where)
	{
		const std::optional<size_t> index = optional_size(object, key, where);
		if (!index) { return std::nullopt; }
		if (*index >= limit) {
			gltf_error(where, quoted(key) + " = " + std::to_string(*index) + " no existe (hay " + std::to_string(limit) + ")");
		}
		return static_cast<uint32_t>(*index);
	}

	std::optional<std::string_view> optional_string(const json::Value& object, std::string_view key, std::string_view where)
	{
		const json::Value* value = object.find(key);
		if (!value) { return std::nullopt; }
		const std::optional<std::string_view> text = value->as_string();
		if (!text) { gltf_error(where, quoted(key) + " no es una cadena"); }
		return text;
	}

	void require_object(const json::Value& value, std::string_view where)
	{
		if (!value.is_object()) { gltf_error(where, "no es un objeto"); }
	}

	std::optional<float> optional_float(const json::Value& object, std::string_view key, std::string_view where)
	{
		const json::Value* value = object.find(key);
		if (!value) { return std::nullopt; }
		const std::optional<double> number = value->as_number();
		if (!number) { gltf_error(where, quoted(key) + " no es un n\xC3\xBAmero"); }
		return static_cast<float>(*number);
	}

	std::optional<bool> optional_bool(const json::Value& object, std::string_view key, std::string_view where)
	{
		const json::Value* value = object.find(key);
		if (!value) { return std::nullopt; }
		const std::optional<bool> flag = value->as_bool();
		if (!flag) { gltf_error(where, quoted(key) + " no es true/false"); }
		return flag;
	}

	const json::Value* optional_object(const json::Value& object, std::string_view key, std::string_view where)
	{
		const json::Value* value = object.find(key);
		if (value && !value->is_object()) { gltf_error(where, quoted(key) + " no es un objeto"); }
		return value;
	}

	size_t array_size(const json::Value& root, std::string_view key)
	{
		const json::Value* value = root.find(key);
		const json::Array* array = value ? value->as_array() : nullptr;
		return array ? array->size() : 0;
	}
}
