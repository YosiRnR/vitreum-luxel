// Contenedor de glTF (GL1): el .glb por trozos y las URI ("data:" y %XX).
// Reglas en docs/gltf-design.md.

#include "gltf_document.h"
#include <stdexcept>
#include <string>

namespace luxel::detail
{
	void gltf_error(std::string_view where, std::string_view message)
	{
		std::string text = "gltf: ";
		text += where;
		text += ": ";
		text += message;
		throw std::runtime_error(text);
	}

	namespace
	{
		constexpr uint32_t k_glb_magic = 0x46546C67;       // "glTF" en little-endian
		constexpr uint32_t k_chunk_json = 0x4E4F534A;      // "JSON"
		constexpr uint32_t k_chunk_bin = 0x004E4942;       // "BIN\0"
		constexpr size_t k_header_size = 12;               // magic, version, length
		constexpr size_t k_chunk_header_size = 8;          // length, type

		// Un uint32 little-endian en bytes[offset..offset + 4). Quien llama ya
		// ha comprobado que cabe. Byte a byte: no depende de la alineación ni
		// del orden de bytes de la máquina.
		uint32_t read_u32(std::span<const std::byte> bytes, size_t offset) noexcept
		{
			return static_cast<uint32_t>(bytes[offset])
				| static_cast<uint32_t>(bytes[offset + 1]) << 8
				| static_cast<uint32_t>(bytes[offset + 2]) << 16
				| static_cast<uint32_t>(bytes[offset + 3]) << 24;
		}

		int hex_value(char c) noexcept
		{
			if (c >= '0' && c <= '9') return c - '0';
			if (c >= 'a' && c <= 'f') return c - 'a' + 10;
			if (c >= 'A' && c <= 'F') return c - 'A' + 10;
			return -1;
		}
	}

	bool is_glb(std::span<const std::byte> file) noexcept
	{
		return file.size() >= 4 && read_u32(file, 0) == k_glb_magic;
	}

	GlbParts split_glb(std::span<const std::byte> file)
	{
		if (file.size() < k_header_size) {
			gltf_error("glb", "fichero demasiado corto para la cabecera");
		}
		if (read_u32(file, 0) != k_glb_magic) {
			gltf_error("glb", "no empieza por \"glTF\"");
		}
		const uint32_t version = read_u32(file, 4);
		if (version != 2) {
			gltf_error("glb", "versi\xC3\xB3n " + std::to_string(version) + " (solo se admite la 2)");
		}
		const uint32_t length = read_u32(file, 8);
		if (length < k_header_size || length > file.size()) {
			gltf_error("glb", "la longitud de la cabecera (" + std::to_string(length) +
				") no casa con el fichero (" + std::to_string(file.size()) + " bytes)");
		}
		// Solo vale lo que dice la cabecera (lo que haya detrás no es del .glb).
		file = file.first(length);

		GlbParts parts;
		bool has_json = false;
		size_t offset = k_header_size;
		size_t chunk_number = 0;
		while (offset < file.size())
		{
			const std::string where = "glb: trozo " + std::to_string(chunk_number);
			if (file.size() - offset < k_chunk_header_size) {
				gltf_error(where, "cabecera de trozo cortada");
			}
			const uint32_t chunk_length = read_u32(file, offset);
			const uint32_t chunk_type = read_u32(file, offset + 4);
			offset += k_chunk_header_size;
			// Restando, no sumando: offset + chunk_length podría desbordar.
			if (chunk_length > file.size() - offset) {
				gltf_error(where, "se sale del fichero");
			}
			const std::span<const std::byte> data = file.subspan(offset, chunk_length);

			if (chunk_number == 0)
			{
				if (chunk_type != k_chunk_json) {
					gltf_error(where, "el primer trozo tiene que ser JSON");
				}
				parts.json = std::string_view(reinterpret_cast<const char*>(data.data()), data.size());
				has_json = true;
			}
			else if (chunk_number == 1 && chunk_type == k_chunk_bin)
			{
				parts.bin = data;
			}
			else if (chunk_type == k_chunk_json || chunk_type == k_chunk_bin)
			{
				gltf_error(where, "trozo JSON o BIN repetido o fuera de su sitio");
			}
			// Otros tipos (extensiones): se saltan.

			// Los trozos van alineados a 4 (el escritor rellena; si el último
			// no llega, el bucle termina igual).
			offset += chunk_length;
			offset = (offset + 3) & ~size_t{ 3 };
			++chunk_number;
		}
		if (!has_json) {
			gltf_error("glb", "no tiene trozo JSON");
		}
		return parts;
	}

	std::optional<std::vector<std::byte>> decode_data_uri(std::string_view uri, std::string_view where)
	{
		constexpr std::string_view k_data = "data:";
		if (!uri.starts_with(k_data)) {
			return std::nullopt;
		}
		// "data:[<tipo>][;parámetros];base64,<datos>"
		const size_t comma = uri.find(',');
		if (comma == std::string_view::npos) {
			gltf_error(where, "URI data: sin coma");
		}
		const std::string_view header = uri.substr(0, comma);
		if (!header.ends_with(";base64")) {
			gltf_error(where, "URI data: que no est\xC3\xA1 en base64");
		}
		std::optional<std::vector<std::byte>> bytes = decode_base64(uri.substr(comma + 1));
		if (!bytes) {
			gltf_error(where, "base64 mal formado en la URI data:");
		}
		return bytes;
	}

	std::string decode_uri_percent(std::string_view uri)
	{
		std::string result;
		result.reserve(uri.size());
		for (size_t i = 0; i < uri.size(); ++i)
		{
			if (uri[i] == '%' && i + 2 < uri.size())
			{
				const int high = hex_value(uri[i + 1]);
				const int low = hex_value(uri[i + 2]);
				if (high >= 0 && low >= 0) {
					result += static_cast<char>(high * 16 + low);
					i += 2;
					continue;
				}
			}
			result += uri[i];
		}
		return result;
	}
}
