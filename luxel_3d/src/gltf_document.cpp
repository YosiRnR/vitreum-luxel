// Documento glTF (GL1): JSON, asset, extensionsRequired, buffers, bufferViews
// y accessors, validados con las reglas de docs/gltf-design.md.

#include "gltf_document.h"
#include <string>

namespace luxel::detail
{
	namespace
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

		void read_asset(const json::Value& root)
		{
			const json::Value* asset = root.find("asset");
			if (!asset) { gltf_error("asset", "falta (es obligatorio)"); }
			require_object(*asset, "asset");
			const std::optional<std::string_view> version = optional_string(*asset, "version", "asset");
			if (!version) { gltf_error("asset", "falta \"version\""); }
			if (!version->starts_with("2.")) {
				gltf_error("asset", "versi\xC3\xB3n " + quoted(*version) + " (solo se admite glTF 2)");
			}
			const std::optional<std::string_view> min_version = optional_string(*asset, "minVersion", "asset");
			if (min_version && *min_version != "2.0") {
				gltf_error("asset", "minVersion " + quoted(*min_version) + " (solo se admite 2.0)");
			}
		}

		// Las extensiones de "extensionsRequired" cambian cómo se leen los
		// datos (Draco comprime las mallas, meshopt los buffers...): si no las
		// entendemos no hay forma de leer bien el fichero. Hoy no admitimos
		// ninguna.
		void check_required_extensions(const json::Value& root)
		{
			const json::Array* required = optional_array(root, "extensionsRequired", "extensionsRequired");
			if (!required || required->empty()) { return; }
			std::string names;
			for (const json::Value& name : *required) {
				if (!names.empty()) { names += ", "; }
				names += std::string(name.as_string().value_or("?"));
			}
			gltf_error("extensionsRequired", "extensiones no admitidas: " + names);
		}

		std::vector<std::vector<std::byte>> read_buffers(const json::Value& root,
			const std::optional<std::span<const std::byte>>& glb_bin, const gltf::LoadExternal& load)
		{
			std::vector<std::vector<std::byte>> buffers;
			const json::Array* array = optional_array(root, "buffers", "buffers");
			if (!array) { return buffers; }

			for (size_t i = 0; i < array->size(); ++i)
			{
				const std::string where = item("buffers", i);
				const json::Value& object = (*array)[i];
				require_object(object, where);
				const size_t byte_length = require_size(object, "byteLength", where);
				if (byte_length == 0) { gltf_error(where, "byteLength = 0"); }

				std::vector<std::byte> bytes;
				const std::optional<std::string_view> uri = optional_string(object, "uri", where);
				if (!uri)
				{
					// Sin uri: el trozo BIN del .glb, y solo para el buffer 0.
					if (i != 0 || !glb_bin) {
						gltf_error(where, "sin \"uri\" (solo el buffer 0 de un .glb con trozo BIN puede no tenerla)");
					}
					// El trozo puede traer hasta 3 bytes de relleno de más.
					if (glb_bin->size() < byte_length || glb_bin->size() - byte_length > 3) {
						gltf_error(where, "el trozo BIN tiene " + std::to_string(glb_bin->size()) +
							" bytes y byteLength dice " + std::to_string(byte_length));
					}
					bytes.assign(glb_bin->begin(), glb_bin->end());
				}
				else if (std::optional<std::vector<std::byte>> data = decode_data_uri(*uri, where))
				{
					bytes = std::move(*data);
				}
				else
				{
					const std::string file = decode_uri_percent(*uri);
					std::optional<std::vector<std::byte>> loaded;
					if (load) { loaded = load(file); }
					if (!loaded) { gltf_error(where, "no se encontr\xC3\xB3 " + quoted(file)); }
					bytes = std::move(*loaded);
				}

				if (bytes.size() < byte_length) {
					gltf_error(where, "tiene " + std::to_string(bytes.size()) + " bytes y byteLength dice " +
						std::to_string(byte_length));
				}
				bytes.resize(byte_length);
				buffers.push_back(std::move(bytes));
			}
			return buffers;
		}

		std::vector<BufferView> read_buffer_views(const json::Value& root, const std::vector<std::vector<std::byte>>& buffers)
		{
			std::vector<BufferView> views;
			const json::Array* array = optional_array(root, "bufferViews", "bufferViews");
			if (!array) { return views; }

			for (size_t i = 0; i < array->size(); ++i)
			{
				const std::string where = item("bufferViews", i);
				const json::Value& object = (*array)[i];
				require_object(object, where);

				BufferView view;
				const std::optional<uint32_t> buffer = optional_index(object, "buffer", buffers.size(), where);
				if (!buffer) { gltf_error(where, "falta \"buffer\""); }
				view.buffer = *buffer;
				view.byte_offset = optional_size(object, "byteOffset", where).value_or(0);
				view.byte_length = require_size(object, "byteLength", where);
				view.byte_stride = optional_size(object, "byteStride", where).value_or(0);

				const size_t buffer_size = buffers[view.buffer].size();
				if (view.byte_length == 0) { gltf_error(where, "byteLength = 0"); }
				// Restando: offset + length podría desbordar.
				if (view.byte_offset > buffer_size || view.byte_length > buffer_size - view.byte_offset) {
					gltf_error(where, "se sale de su buffer (" + std::to_string(view.byte_offset) + " + " +
						std::to_string(view.byte_length) + " > " + std::to_string(buffer_size) + ")");
				}
				if (object.find("byteStride") && (view.byte_stride < 4 || view.byte_stride > 252 || view.byte_stride % 4 != 0)) {
					gltf_error(where, "byteStride = " + std::to_string(view.byte_stride) + " (tiene que ir de 4 a 252, de 4 en 4)");
				}
				views.push_back(view);
			}
			return views;
		}

		std::optional<ComponentType> to_component_type(size_t value) noexcept
		{
			switch (value)
			{
			case 5120: return ComponentType::Int8;
			case 5121: return ComponentType::Uint8;
			case 5122: return ComponentType::Int16;
			case 5123: return ComponentType::Uint16;
			case 5125: return ComponentType::Uint32;
			case 5126: return ComponentType::Float;
			default: return std::nullopt;
			}
		}

		struct ElementType { std::string_view name; uint32_t components; uint32_t columns; };
		constexpr ElementType k_element_types[] = {
			{ "SCALAR", 1, 0 }, { "VEC2", 2, 0 }, { "VEC3", 3, 0 }, { "VEC4", 4, 0 },
			{ "MAT2", 4, 2 }, { "MAT3", 9, 3 }, { "MAT4", 16, 4 },
		};

		std::vector<Accessor> read_accessors(const json::Value& root, const std::vector<BufferView>& views)
		{
			std::vector<Accessor> accessors;
			const json::Array* array = optional_array(root, "accessors", "accessors");
			if (!array) { return accessors; }

			for (size_t i = 0; i < array->size(); ++i)
			{
				const std::string where = item("accessors", i);
				const json::Value& object = (*array)[i];
				require_object(object, where);

				Accessor accessor;
				accessor.buffer_view = optional_index(object, "bufferView", views.size(), where);
				accessor.byte_offset = optional_size(object, "byteOffset", where).value_or(0);

				const size_t component_value = require_size(object, "componentType", where);
				const std::optional<ComponentType> component_type = to_component_type(component_value);
				if (!component_type) { gltf_error(where, "componentType " + std::to_string(component_value) + " desconocido"); }
				accessor.component_type = *component_type;

				if (const json::Value* normalized = object.find("normalized")) {
					const std::optional<bool> flag = normalized->as_bool();
					if (!flag) { gltf_error(where, "\"normalized\" no es true/false"); }
					accessor.normalized = *flag;
				}
				if (accessor.normalized && (accessor.component_type == ComponentType::Uint32 || accessor.component_type == ComponentType::Float)) {
					gltf_error(where, "\"normalized\" solo vale con enteros de 8 o 16 bits");
				}

				accessor.count = require_size(object, "count", where);
				if (accessor.count == 0) { gltf_error(where, "count = 0"); }

				const std::optional<std::string_view> type = optional_string(object, "type", where);
				if (!type) { gltf_error(where, "falta \"type\""); }
				uint32_t columns = 0;
				bool known_type = false;
				for (const ElementType& t : k_element_types) {
					if (t.name == *type) {
						accessor.components = t.components;
						columns = t.columns;
						known_type = true;
					}
				}
				if (!known_type) { gltf_error(where, "type " + quoted(*type) + " desconocido"); }
				accessor.is_matrix = columns != 0;

				if (object.find("sparse")) { gltf_error(where, "accessors \"sparse\" no admitidos"); }

				// Tamaño de un elemento. En las matrices cada columna empieza
				// alineada a 4 bytes: una MAT3 de bytes son 3 columnas de 3 + 1
				// de relleno = 12 bytes, no 9.
				const size_t component_bytes = component_size(accessor.component_type);
				size_t element_size = accessor.components * component_bytes;
				if (accessor.is_matrix) {
					const size_t column_bytes = (accessor.components / columns) * component_bytes;
					element_size = columns * ((column_bytes + 3) & ~size_t{ 3 });
				}
				accessor.stride = element_size;

				if (accessor.buffer_view)
				{
					const BufferView& view = views[*accessor.buffer_view];
					if (view.byte_stride != 0)
					{
						if (view.byte_stride < element_size) {
							gltf_error(where, "byteStride " + std::to_string(view.byte_stride) +
								" del bufferView menor que el elemento (" + std::to_string(element_size) + " bytes)");
						}
						accessor.stride = view.byte_stride;
					}
					if ((view.byte_offset + accessor.byte_offset) % component_bytes != 0) {
						gltf_error(where, "byteOffset no alineado al tama\xC3\xB1o de la componente");
					}
					// El último elemento tiene que acabar dentro del view:
					//   byteOffset + stride * (count - 1) + element_size <= byteLength
					// comprobado restando y dividiendo para no desbordar.
					const bool fits = accessor.byte_offset <= view.byte_length
						&& element_size <= view.byte_length - accessor.byte_offset
						&& accessor.count - 1 <= (view.byte_length - accessor.byte_offset - element_size) / accessor.stride;
					if (!fits) {
						gltf_error(where, "se sale de su bufferView (" + std::to_string(accessor.count) + " elementos de " +
							std::to_string(element_size) + " bytes cada " + std::to_string(accessor.stride) + " desde " +
							std::to_string(accessor.byte_offset) + "; el view tiene " + std::to_string(view.byte_length) + ")");
					}
				}
				accessors.push_back(accessor);
			}
			return accessors;
		}
	}

	size_t component_size(ComponentType type) noexcept
	{
		switch (type)
		{
		case ComponentType::Int8:
		case ComponentType::Uint8: return 1;
		case ComponentType::Int16:
		case ComponentType::Uint16: return 2;
		case ComponentType::Uint32:
		case ComponentType::Float: return 4;
		}
		return 4;
	}

	GltfDocument read_gltf_document(std::span<const std::byte> file, const gltf::LoadExternal& load)
	{
		std::string_view json_text;
		std::optional<std::span<const std::byte>> glb_bin;
		if (is_glb(file)) {
			const GlbParts parts = split_glb(file);
			json_text = parts.json;
			glb_bin = parts.bin;
		}
		else {
			json_text = std::string_view(reinterpret_cast<const char*>(file.data()), file.size());
		}

		json::ParseResult parsed = json::parse(json_text);
		if (!parsed) {
			const json::ParseError& e = *parsed.error;
			gltf_error("json", e.message + " (l\xC3\xADnea " + std::to_string(e.line) + ", columna " + std::to_string(e.column) + ")");
		}

		GltfDocument doc;
		doc.root = std::move(*parsed.value);
		require_object(doc.root, "json");
		read_asset(doc.root);
		check_required_extensions(doc.root);
		doc.buffers = read_buffers(doc.root, glb_bin, load);
		doc.buffer_views = read_buffer_views(doc.root, doc.buffers);
		doc.accessors = read_accessors(doc.root, doc.buffer_views);
		return doc;
	}
}
