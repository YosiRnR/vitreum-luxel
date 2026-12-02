// read_element (GL1), escrita por el usuario. El contrato está en
// gltf_document.h; sus casos, en tests/test_gltf (caso 3).

#include "gltf_document.h"
#include <stdexcept>
#include <algorithm>
#include <cstdint>

namespace luxel::detail
{
	void read_element(std::span<const std::byte> data, size_t stride, ComponentType type,
		bool normalized, size_t index, std::span<float> out)
	{
		const size_t comp_bytes  = component_size(type);
		const size_t elem_size   = out.size() * comp_bytes;
		const size_t elem_offset = index * stride;

		for (size_t i = 0; i < out.size(); ++i)
		{
			const size_t comp_offset = elem_offset + i * comp_bytes;

			if (comp_offset + comp_bytes > data.size()) {
				throw std::out_of_range("read_element: index out of range");
			}

			float value = 0.0f;

			switch (type)
			{
			case ComponentType::Int8:
			{
				int8_t v;
				std::memcpy(&v, &data[comp_offset], sizeof(v));
				value = normalized ? (std::max)(static_cast<float>(v) / 127.0f, -1.0f) : static_cast<float>(v);
			}
			break;
			case ComponentType::Uint8:
			{
				uint8_t v;
				std::memcpy(&v, &data[comp_offset], sizeof(v));
				value = normalized ? static_cast<float>(v) / 255.0f : static_cast<float>(v);
			}
			break;
			case ComponentType::Int16:
			{
				int16_t v;
				std::memcpy(&v, &data[comp_offset], sizeof(v));
				value = normalized ? (std::max)(static_cast<float>(v) / 32767.0f, -1.0f) : static_cast<float>(v);
			}
			break;
			case ComponentType::Uint16:
			{
				uint16_t v;
				std::memcpy(&v, &data[comp_offset], sizeof(v));
				value = normalized ? static_cast<float>(v) / 65535.0f : static_cast<float>(v);
			}
			break;
			case ComponentType::Uint32:
			{
				uint32_t v;
				std::memcpy(&v, &data[comp_offset], sizeof(v));
				value = normalized ? static_cast<float>(v) / 4294967295.0f : static_cast<float>(v);
			}
			break;
			case ComponentType::Float:
			{
				float v;
				std::memcpy(&v, &data[comp_offset], sizeof(v));
				value = v;
			}
			break;
			}

			out[i] = value;
		}
	}
}
