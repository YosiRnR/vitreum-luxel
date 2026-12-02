// Lectura de accessors de glTF (GL1). El elemento suelto lo lee read_element
// (gltf_element.cpp); aquí se recorre el accessor entero.

#include "gltf_document.h"
#include <cstring>
#include <string>

namespace luxel::detail
{
	namespace
	{
		const Accessor& get_accessor(const GltfDocument& doc, uint32_t index, std::string_view where)
		{
			if (index >= doc.accessors.size()) {
				gltf_error(where, "el accessor " + std::to_string(index) + " no existe (hay " +
					std::to_string(doc.accessors.size()) + ")");
			}
			return doc.accessors[index];
		}

		// Los bytes del bufferView desde el byteOffset del accessor: el
		// elemento 0 empieza en el byte 0. El documento ya comprobó que todos
		// los elementos caben.
		std::span<const std::byte> accessor_bytes(const GltfDocument& doc, const Accessor& accessor)
		{
			const BufferView& view = doc.buffer_views[*accessor.buffer_view];
			const std::vector<std::byte>& buffer = doc.buffers[view.buffer];
			return std::span<const std::byte>(buffer).subspan(view.byte_offset + accessor.byte_offset,
				view.byte_length - accessor.byte_offset);
		}
	}

	std::vector<float> read_accessor_floats(const GltfDocument& doc, uint32_t index, std::string_view where)
	{
		const Accessor& accessor = get_accessor(doc, index, where);
		if (accessor.is_matrix) {
			gltf_error(where, "el accessor " + std::to_string(index) + " es una matriz");
		}

		const size_t components = accessor.components;
		std::vector<float> values(accessor.count * components, 0.0f);
		if (!accessor.buffer_view) {
			return values;   // sin bufferView: todo ceros
		}

		const std::span<const std::byte> data = accessor_bytes(doc, accessor);
		const std::span<float> out(values);
		for (size_t i = 0; i < accessor.count; ++i) {
			read_element(data, accessor.stride, accessor.component_type, accessor.normalized, i,
				out.subspan(i * components, components));
		}
		return values;
	}

	std::vector<uint32_t> read_accessor_indices(const GltfDocument& doc, uint32_t index, std::string_view where)
	{
		const Accessor& accessor = get_accessor(doc, index, where);
		const bool unsigned_int = accessor.component_type == ComponentType::Uint8
			|| accessor.component_type == ComponentType::Uint16
			|| accessor.component_type == ComponentType::Uint32;
		if (accessor.components != 1 || accessor.is_matrix || !unsigned_int || accessor.normalized) {
			gltf_error(where, "el accessor " + std::to_string(index) +
				" no sirve de \xC3\xADndices (tiene que ser SCALAR de u8, u16 o u32 sin normalized)");
		}

		std::vector<uint32_t> indices(accessor.count, 0);
		if (!accessor.buffer_view) {
			return indices;
		}

		const std::span<const std::byte> data = accessor_bytes(doc, accessor);
		for (size_t i = 0; i < accessor.count; ++i)
		{
			const std::byte* element = data.data() + i * accessor.stride;
			switch (accessor.component_type)
			{
			case ComponentType::Uint8:
				indices[i] = static_cast<uint32_t>(element[0]);
				break;
			case ComponentType::Uint16: {
				// Little-endian, como todo glTF (y como x86/ARM): memcpy vale.
				uint16_t value;
				std::memcpy(&value, element, sizeof(value));
				indices[i] = value;
				break;
			}
			default: {
				uint32_t value;
				std::memcpy(&value, element, sizeof(value));
				indices[i] = value;
				break;
			}
			}
		}
		return indices;
	}
}
