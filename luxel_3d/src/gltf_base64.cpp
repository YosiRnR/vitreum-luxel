// decode_base64 (GL1), escrita por el usuario. El contrato está en
// gltf_document.h; sus casos, en tests/test_gltf (caso 2).

#include "gltf_document.h"
#include <stdexcept>
#include <array>

namespace luxel::detail
{
	namespace
	{
		int decode_base64_char(char c)
		{
			if (c >= 'A' && c <= 'Z') return c - 'A';
			if (c >= 'a' && c <= 'z') return c - 'a' + 26;
			if (c >= '0' && c <= '9') return c - '0' + 52;
			if (c == '+') return 62;
			if (c == '/') return 63;
			return -1;
		}

		std::optional<std::array<int, 4>> decode_base64_group(std::string_view text, size_t pos)
		{
			std::array<int, 4> result{};
			for (size_t i = 0; i < 4; ++i)
			{
				if (pos + i >= text.size()) {
					return std::nullopt;
				}
				char c = text[pos + i];
				if (c == '=') {
					result[i] = -2; // marcador de padding
				}
				else {
					int val = decode_base64_char(c);
					if (val == -1) {
						return std::nullopt; // carácter inválido
					}
					result[i] = val;
				}
			}
			return result;
		}
	}

	std::optional<std::vector<std::byte>> decode_base64(std::string_view text)
	{
		if (text.size() % 4 != 0) {
			return std::nullopt;
		}

		std::vector<std::byte> result;

		size_t pos{ 0 };
		while (pos < text.size())
		{
			auto group = decode_base64_group(text, pos);
			pos += 4;

			if (!group) {
				return std::nullopt;
			}

			const auto& g = *group;
			if (g[2] == -2) {
				if (g[0] == -2 || g[1] == -2 || g[3] != -2 || pos < text.size()) {
					return std::nullopt; // padding inválido
				}
				// "xx==": solo un byte
				uint32_t bits = (static_cast<uint32_t>(g[0]) << 18) | (static_cast<uint32_t>(g[1]) << 12);
				result.push_back(static_cast<std::byte>((bits >> 16) & 0xFF));
				break;
			}
			else if (g[3] == -2) {
				if (g[0] == -2 || g[1] == -2 || pos < text.size()) {
					return std::nullopt; // padding inválido
				}
				// "xxx=": dos bytes
				uint32_t bits = (static_cast<uint32_t>(g[0]) << 18) | (static_cast<uint32_t>(g[1]) << 12) | (static_cast<uint32_t>(g[2]) << 6);
				result.push_back(static_cast<std::byte>((bits >> 16) & 0xFF));
				result.push_back(static_cast<std::byte>((bits >> 8) & 0xFF));
				break;
			}
			else {
				// cuatro bytes
				uint32_t bits = (static_cast<uint32_t>(g[0]) << 18) | (static_cast<uint32_t>(g[1]) << 12) | (static_cast<uint32_t>(g[2]) << 6) | static_cast<uint32_t>(g[3]);
				result.push_back(static_cast<std::byte>((bits >> 16) & 0xFF));
				result.push_back(static_cast<std::byte>((bits >> 8) & 0xFF));
				result.push_back(static_cast<std::byte>(bits & 0xFF));
			}
		}

		return result;

	}
}
