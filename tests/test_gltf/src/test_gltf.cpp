// Pruebas del lector de glTF de luxel_3d (hito GL, docs/gltf-design.md), sin
// GPU ni ventana. Caja blanca: ve las funciones de luxel_3d/src/gltf_*.
//
// GL1 (contenedor y datos):
//   1 .glb por trozos          2 base64, URI data: y %XX     3 read_element
//   4 documento a mano (.gltf y .glb) y lectura de accessors
//   5 errores del documento    6 buffers externos por callback
//   7 modelos de Khronos en tests/assets/gltf (si están)

#include "gltf_document.h"
#include <luxel/json/json.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using luxel::detail::ComponentType;

namespace
{
	int g_failures = 0;

	void check(bool condition, const char* what, int line)
	{
		if (!condition) {
			++g_failures;
			std::cout << "  FALLO (linea " << line << "): " << what << "\n";
		}
	}

	bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }

	std::vector<std::byte> bytes_of(std::string_view text)
	{
		std::vector<std::byte> bytes(text.size());
		std::memcpy(bytes.data(), text.data(), text.size());
		return bytes;
	}

	void put_u32(std::vector<std::byte>& out, uint32_t value)
	{
		for (int i = 0; i < 4; ++i) { out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFF)); }
	}

	template <typename T>
	void put(std::vector<std::byte>& out, T value)
	{
		std::byte raw[sizeof(T)];
		std::memcpy(raw, &value, sizeof(T));
		out.insert(out.end(), raw, raw + sizeof(T));
	}

	// Un .glb hecho a mano: cabecera + trozo JSON (relleno con espacios) + trozo
	// BIN (relleno con ceros) si "bin" no está vacío.
	std::vector<std::byte> make_glb(std::string_view json, const std::vector<std::byte>& bin)
	{
		std::vector<std::byte> json_chunk = bytes_of(json);
		while (json_chunk.size() % 4 != 0) { json_chunk.push_back(std::byte{ ' ' }); }
		std::vector<std::byte> bin_chunk = bin;
		while (bin_chunk.size() % 4 != 0) { bin_chunk.push_back(std::byte{ 0 }); }

		std::vector<std::byte> out;
		put_u32(out, 0x46546C67);
		put_u32(out, 2);
		const size_t total = 12 + 8 + json_chunk.size() + (bin.empty() ? 0 : 8 + bin_chunk.size());
		put_u32(out, static_cast<uint32_t>(total));
		put_u32(out, static_cast<uint32_t>(json_chunk.size()));
		put_u32(out, 0x4E4F534A);
		out.insert(out.end(), json_chunk.begin(), json_chunk.end());
		if (!bin.empty()) {
			put_u32(out, static_cast<uint32_t>(bin_chunk.size()));
			put_u32(out, 0x004E4942);
			out.insert(out.end(), bin_chunk.begin(), bin_chunk.end());
		}
		return out;
	}

	// Codificador base64 de referencia (el de verdad solo decodifica).
	std::string to_base64(const std::vector<std::byte>& bytes)
	{
		static constexpr char k_alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		for (size_t i = 0; i < bytes.size(); i += 3)
		{
			const size_t n = std::min<size_t>(3, bytes.size() - i);
			uint32_t bits = 0;
			for (size_t k = 0; k < 3; ++k) {
				bits = bits << 8 | (k < n ? static_cast<uint32_t>(bytes[i + k]) : 0u);
			}
			out += k_alphabet[(bits >> 18) & 63];
			out += k_alphabet[(bits >> 12) & 63];
			out += n > 1 ? k_alphabet[(bits >> 6) & 63] : '=';
			out += n > 2 ? k_alphabet[bits & 63] : '=';
		}
		return out;
	}

	// Ejecuta un caso; una excepción que se escapa cuenta como fallo y no
	// detiene los demás (las funciones pendientes lanzan logic_error).
	void run(const char* name, const std::function<void()>& test)
	{
		std::cout << name << "\n";
		try {
			test();
		}
		catch (const std::exception& e) {
			++g_failures;
			std::cout << "  FALLO: excepcion inesperada: " << e.what() << "\n";
		}
	}

	// Comprueba que "action" lanza runtime_error con un mensaje que empieza
	// por "gltf: <where>: " y contiene "fragment".
	void expect_error(const std::function<void()>& action, std::string_view where, std::string_view fragment, int line)
	{
		try {
			action();
			check(false, "deberia lanzar runtime_error", line);
		}
		catch (const std::runtime_error& e) {
			const std::string message = e.what();
			const std::string prefix = "gltf: " + std::string(where) + ": ";
			const bool ok = message.rfind(prefix, 0) == 0 && message.find(fragment) != std::string::npos;
			if (!ok) { std::cout << "  mensaje: " << message << "\n"; }
			check(ok, "mensaje de error con su sitio", line);
		}
	}

	std::optional<std::vector<std::byte>> read_file(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file) { return std::nullopt; }
		std::vector<char> chars((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		std::vector<std::byte> bytes(chars.size());
		std::memcpy(bytes.data(), chars.data(), chars.size());
		return bytes;
	}
}

#define CHECK(cond) check((cond), #cond, __LINE__)

// ----------------------------------------------------------------------------
// 1) .glb por trozos
// ----------------------------------------------------------------------------
static void test_glb()
{
	using namespace luxel::detail;
	const std::vector<std::byte> bin = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 } };
	const std::vector<std::byte> glb = make_glb(R"({"a":1})", bin);

	CHECK(is_glb(glb));
	CHECK(!is_glb(bytes_of("{\"asset\":{}}")));
	CHECK(!is_glb(bytes_of("gl")));

	const GlbParts parts = split_glb(glb);
	CHECK(parts.json == R"({"a":1} )");               // con su relleno de espacios
	CHECK(parts.bin.has_value() && parts.bin->size() == 4);   // 3 + 1 de relleno
	CHECK(parts.bin.has_value() && (*parts.bin)[2] == std::byte{ 3 });

	// Sin trozo BIN.
	// (el .glb tiene que seguir vivo: los span apuntan dentro de él)
	const std::vector<std::byte> glb_only_json = make_glb("{}  ", {});
	const GlbParts only_json = split_glb(glb_only_json);
	CHECK(only_json.json == "{}  ");
	CHECK(!only_json.bin.has_value());

	// Un trozo de tipo desconocido tras el BIN se salta. Y bytes de más
	// detrás de "length" no son del .glb.
	{
		std::vector<std::byte> extra = glb;
		put_u32(extra, 4);
		put_u32(extra, 0x12345678);
		put_u32(extra, 0);
		const uint32_t total = static_cast<uint32_t>(extra.size());
		std::memcpy(extra.data() + 8, &total, 4);
		extra.push_back(std::byte{ 0xAA });   // basura detrás
		const GlbParts p = split_glb(extra);
		CHECK(p.bin.has_value() && p.bin->size() == 4);
	}

	auto with_header = [&](uint32_t offset, uint32_t value) {
		std::vector<std::byte> copy = glb;
		std::memcpy(copy.data() + offset, &value, 4);
		return copy;
	};
	expect_error([&] { (void)split_glb(std::span(glb).first(10)); }, "glb", "corto", __LINE__);
	expect_error([&] { (void)split_glb(with_header(0, 0x12345678)); }, "glb", "glTF", __LINE__);
	expect_error([&] { (void)split_glb(with_header(4, 1)); }, "glb", "versi", __LINE__);
	expect_error([&] { (void)split_glb(with_header(8, static_cast<uint32_t>(glb.size() + 1))); }, "glb", "longitud", __LINE__);
	expect_error([&] { (void)split_glb(with_header(12, 1000)); }, "glb: trozo 0", "se sale", __LINE__);
	expect_error([&] { (void)split_glb(with_header(16, 0x004E4942)); }, "glb: trozo 0", "JSON", __LINE__);
	{
		// Cabecera de trozo cortada al final.
		std::vector<std::byte> cut = glb;
		put_u32(cut, 4);
		const uint32_t total = static_cast<uint32_t>(cut.size());
		std::memcpy(cut.data() + 8, &total, 4);
		expect_error([&] { (void)split_glb(cut); }, "glb: trozo 2", "cortada", __LINE__);
	}
}

// ----------------------------------------------------------------------------
// 2) base64, URI data: y %XX
// ----------------------------------------------------------------------------
static void test_base64()
{
	using namespace luxel::detail;
	auto decoded = [](std::string_view text) -> std::optional<std::string> {
		const std::optional<std::vector<std::byte>> bytes = decode_base64(text);
		if (!bytes) { return std::nullopt; }
		return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
	};

	CHECK(decoded("") == std::string());
	CHECK(decoded("TWFu") == std::string("Man"));
	CHECK(decoded("TWE=") == std::string("Ma"));
	CHECK(decoded("TQ==") == std::string("M"));
	CHECK(decoded("aGVsbG8gd29ybGQ=") == std::string("hello world"));
	CHECK(decoded("+/+/") == std::string("\xFB\xFF\xBF"));

	// Los 256 valores de byte, con 0, 1 y 2 bytes de más (los tres finales).
	for (size_t extra = 0; extra < 3; ++extra)
	{
		std::vector<std::byte> all;
		for (int i = 0; i < 256 + static_cast<int>(extra); ++i) { all.push_back(static_cast<std::byte>(i & 0xFF)); }
		const std::optional<std::vector<std::byte>> back = decode_base64(to_base64(all));
		CHECK(back.has_value() && *back == all);
	}

	CHECK(!decode_base64("TWF"));        // longitud que no es múltiplo de 4
	CHECK(!decode_base64("TWFuT"));
	CHECK(!decode_base64("TW u"));       // espacio
	CHECK(!decode_base64("TW-u"));       // base64url no
	CHECK(!decode_base64("TW\x80u"));    // byte no ASCII
	CHECK(!decode_base64("T==="));       // tres '='
	CHECK(!decode_base64("TW=u"));       // '=' antes de un carácter
	CHECK(!decode_base64("TQ==TWFu"));   // '=' en un grupo que no es el último
	CHECK(!decode_base64("===="));

	// URI data:
	const std::optional<std::vector<std::byte>> man = decode_data_uri("data:application/octet-stream;base64,TWFu", "x");
	CHECK(man.has_value() && man->size() == 3 && (*man)[0] == std::byte{ 'M' });
	const std::optional<std::vector<std::byte>> gltf_buffer = decode_data_uri("data:application/gltf-buffer;base64,", "x");
	CHECK(gltf_buffer.has_value() && gltf_buffer->empty());
	CHECK(!decode_data_uri("Box0.bin", "x").has_value());
	expect_error([] { (void)decode_data_uri("data:text/plain,hola", "buffers[0]"); }, "buffers[0]", "base64", __LINE__);
	expect_error([] { (void)decode_data_uri("data:;base64", "buffers[0]"); }, "buffers[0]", "coma", __LINE__);
	expect_error([] { (void)decode_data_uri("data:;base64,TWF", "images[2]"); }, "images[2]", "base64", __LINE__);

	// %XX
	CHECK(decode_uri_percent("Box0.bin") == "Box0.bin");
	CHECK(decode_uri_percent("Box%200.bin") == "Box 0.bin");
	CHECK(decode_uri_percent("%C3%A1rbol.bin") == "\xC3\xA1rbol.bin");
	CHECK(decode_uri_percent("100%") == "100%");
	CHECK(decode_uri_percent("a%2") == "a%2");
	CHECK(decode_uri_percent("a%zz") == "a%zz");
	CHECK(decode_uri_percent("%2f%2F") == "//");
}

// ----------------------------------------------------------------------------
// 3) read_element
// ----------------------------------------------------------------------------
static void test_read_element()
{
	using namespace luxel::detail;
	float out[4] = {};

	// Floats seguidos (stride = tamaño del elemento).
	{
		std::vector<std::byte> data;
		for (float f : { 1.0f, 2.0f, 3.0f, -4.5f, 5.25f, 6.0f }) { put(data, f); }
		read_element(data, 12, ComponentType::Float, false, 1, std::span(out, 3));
		CHECK(out[0] == -4.5f && out[1] == 5.25f && out[2] == 6.0f);
	}
	// Intercalados: posición (12 bytes) + relleno, stride 16; y empezando en un
	// byte impar (sin alinear).
	{
		std::vector<std::byte> data;
		data.push_back(std::byte{ 0xEE });   // el span empieza detrás de este byte
		for (int v = 0; v < 3; ++v) {
			put(data, 10.0f * v); put(data, 10.0f * v + 1); put(data, 10.0f * v + 2); put(data, -1.0f);
		}
		const std::span<const std::byte> unaligned = std::span<const std::byte>(data).subspan(1);
		read_element(unaligned, 16, ComponentType::Float, false, 2, std::span(out, 3));
		CHECK(out[0] == 20.0f && out[1] == 21.0f && out[2] == 22.0f);
	}
	// u8 normalizado: 0, 255, 51 -> 0, 1, 0,2.
	{
		const std::vector<std::byte> data = { std::byte{ 0 }, std::byte{ 255 }, std::byte{ 51 }, std::byte{ 9 } };
		read_element(data, 4, ComponentType::Uint8, true, 0, std::span(out, 3));
		CHECK(out[0] == 0.0f && out[1] == 1.0f && near(out[2], 0.2));
		read_element(data, 4, ComponentType::Uint8, false, 0, std::span(out, 4));
		CHECK(out[1] == 255.0f && out[3] == 9.0f);
	}
	// i8 normalizado: -128 y -127 -> -1; 0 -> 0; 127 -> 1.
	{
		const std::vector<std::byte> data = { std::byte{ 0x80 }, std::byte{ 0x81 }, std::byte{ 0 }, std::byte{ 0x7F } };
		read_element(data, 4, ComponentType::Int8, true, 0, std::span(out, 4));
		CHECK(out[0] == -1.0f && out[1] == -1.0f && out[2] == 0.0f && out[3] == 1.0f);
		read_element(data, 4, ComponentType::Int8, false, 0, std::span(out, 2));
		CHECK(out[0] == -128.0f && out[1] == -127.0f);
	}
	// 16 bits, con stride 8 (dos elementos VEC2 de 4 bytes + 4 de relleno).
	{
		std::vector<std::byte> data;
		put<uint16_t>(data, 0); put<uint16_t>(data, 0); put<uint32_t>(data, 0);
		put<uint16_t>(data, 65535); put<uint16_t>(data, 1000); put<uint32_t>(data, 0);
		read_element(data, 8, ComponentType::Uint16, true, 1, std::span(out, 2));
		CHECK(out[0] == 1.0f && near(out[1], 1000.0 / 65535.0));
		read_element(data, 8, ComponentType::Uint16, false, 1, std::span(out, 2));
		CHECK(out[0] == 65535.0f && out[1] == 1000.0f);
	}
	{
		std::vector<std::byte> data;
		put<int16_t>(data, -32768); put<int16_t>(data, 32767); put<int16_t>(data, -16384);
		read_element(data, 6, ComponentType::Int16, true, 0, std::span(out, 3));
		CHECK(out[0] == -1.0f && out[1] == 1.0f && near(out[2], -16384.0 / 32767.0));
	}
	// u32 sin normalizar (no se puede normalizar) y SCALAR.
	{
		std::vector<std::byte> data;
		put<uint32_t>(data, 7); put<uint32_t>(data, 123456);
		read_element(data, 4, ComponentType::Uint32, false, 1, std::span(out, 1));
		CHECK(out[0] == 123456.0f);
	}
}

// ----------------------------------------------------------------------------
// 4) Documento hecho a mano
// ----------------------------------------------------------------------------

// Buffer de 48 bytes:
//   0..35  3 posiciones VEC3 float
//   36..41 índices u16 2, 0, 1 (+2 de relleno)
//   44..47 2 UV VEC2 u8 normalizados (255, 0) y (0, 51)
static std::vector<std::byte> sample_buffer()
{
	std::vector<std::byte> bin;
	for (float f : { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f }) { put(bin, f); }
	put<uint16_t>(bin, 2); put<uint16_t>(bin, 0); put<uint16_t>(bin, 1); put<uint16_t>(bin, 0);
	for (int v : { 255, 0, 0, 51 }) { bin.push_back(static_cast<std::byte>(v)); }
	return bin;
}

static std::string sample_json(std::string_view buffer)
{
	return std::string(R"({"asset":{"version":"2.0","generator":"a mano"},"buffers":[)") + std::string(buffer) + R"(],
		"bufferViews":[{"buffer":0,"byteLength":36},
		               {"buffer":0,"byteOffset":36,"byteLength":6},
		               {"buffer":0,"byteOffset":44,"byteLength":4}],
		"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
		             {"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"},
		             {"bufferView":2,"componentType":5121,"normalized":true,"count":2,"type":"VEC2"},
		             {"componentType":5126,"count":2,"type":"VEC2"},
		             {"bufferView":0,"byteOffset":12,"componentType":5126,"count":2,"type":"VEC3"}]})";
}

static void check_sample_document(const luxel::detail::GltfDocument& doc)
{
	using namespace luxel::detail;
	CHECK(doc.buffers.size() == 1 && doc.buffers[0].size() == 48);
	CHECK(doc.buffer_views.size() == 3 && doc.buffer_views[1].byte_offset == 36);
	CHECK(doc.accessors.size() == 5);
	CHECK(doc.accessors[0].components == 3 && doc.accessors[0].stride == 12);
	CHECK(doc.accessors[2].normalized && doc.accessors[2].component_type == ComponentType::Uint8);
	CHECK(!doc.accessors[3].buffer_view.has_value());
	CHECK(doc.root.find("asset") != nullptr);

	const std::vector<float> positions = read_accessor_floats(doc, 0, "test");
	CHECK(positions.size() == 9 && positions[3] == 1.0f && positions[8] == 0.5f);
	const std::vector<uint32_t> indices = read_accessor_indices(doc, 1, "test");
	CHECK((indices == std::vector<uint32_t>{ 2, 0, 1 }));
	const std::vector<float> uvs = read_accessor_floats(doc, 2, "test");
	CHECK(uvs.size() == 4 && uvs[0] == 1.0f && uvs[1] == 0.0f && near(uvs[3], 0.2));
	const std::vector<float> zeros = read_accessor_floats(doc, 3, "test");
	CHECK((zeros == std::vector<float>{ 0, 0, 0, 0 }));
	// byteOffset del accessor dentro del view: empieza en la segunda posición.
	const std::vector<float> tail = read_accessor_floats(doc, 4, "test");
	CHECK(tail.size() == 6 && tail[0] == 1.0f && tail[4] == 1.0f && tail[5] == 0.5f);

	expect_error([&] { (void)read_accessor_floats(doc, 9, "meshes[0]"); }, "meshes[0]", "no existe", __LINE__);
	expect_error([&] { (void)read_accessor_indices(doc, 0, "meshes[0].indices"); }, "meshes[0].indices", "SCALAR", __LINE__);
	expect_error([&] { (void)read_accessor_indices(doc, 2, "x"); }, "x", "normalized", __LINE__);
}

static void test_document()
{
	using namespace luxel::detail;
	const std::vector<std::byte> bin = sample_buffer();

	// .gltf con el buffer en una URI data: (no llama al callback).
	{
		int calls = 0;
		const luxel::gltf::LoadExternal load = [&](std::string_view) { ++calls; return std::optional<std::vector<std::byte>>(); };
		const std::string json = sample_json(R"({"byteLength":48,"uri":"data:application/octet-stream;base64,)" + to_base64(bin) + "\"}");
		check_sample_document(read_gltf_document(bytes_of(json), load));
		CHECK(calls == 0);
	}
	// .glb con el buffer 0 en el trozo BIN (sin uri). Sin callback.
	{
		const std::vector<std::byte> glb = make_glb(sample_json(R"({"byteLength":48})"), bin);
		check_sample_document(read_gltf_document(glb, nullptr));
	}
	// BOM UTF-8 delante del JSON (lo admite luxel_json).
	{
		const std::string json = "\xEF\xBB\xBF" + sample_json(R"({"byteLength":48,"uri":"b.bin"})");
		const luxel::gltf::LoadExternal load = [&](std::string_view) { return std::optional(bin); };
		check_sample_document(read_gltf_document(bytes_of(json), load));
	}
	// Un .gltf sin buffers ni nada (solo asset) es válido.
	{
		const GltfDocument empty = read_gltf_document(bytes_of(R"({"asset":{"version":"2.1"}})"), nullptr);
		CHECK(empty.buffers.empty() && empty.accessors.empty());
	}
}

// ----------------------------------------------------------------------------
// 5) Errores del documento
// ----------------------------------------------------------------------------
static void test_document_errors()
{
	using namespace luxel::detail;
	// Un buffer externo "b.bin" de 16 bytes a cero (para no depender del
	// base64 en estos casos).
	const luxel::gltf::LoadExternal load = [](std::string_view uri) -> std::optional<std::vector<std::byte>> {
		if (uri == "b.bin") { return std::vector<std::byte>(16); }
		return std::nullopt;
	};
	auto fails = [&](const std::string& json, std::string_view where, std::string_view fragment, int line) {
		expect_error([&] { (void)read_gltf_document(bytes_of(json), load); }, where, fragment, line);
	};
	const std::string asset = R"("asset":{"version":"2.0"})";
	const std::string buffer = R"("buffers":[{"byteLength":16,"uri":"b.bin"}])";
	const std::string view = R"("bufferViews":[{"buffer":0,"byteLength":16}])";
	auto with = [&](const std::string& rest) { return "{" + asset + "," + buffer + "," + view + "," + rest + "}"; };

	fails("{\"asset\":", "json", "l\xC3\xADnea 1", __LINE__);
	fails("[1, 2]", "json", "objeto", __LINE__);
	fails("{}", "asset", "falta", __LINE__);
	fails(R"({"asset":{}})", "asset", "version", __LINE__);
	fails(R"({"asset":{"version":"1.0"}})", "asset", "1.0", __LINE__);
	fails(R"({"asset":{"version":"2.0","minVersion":"2.1"}})", "asset", "minVersion", __LINE__);
	fails("{" + asset + R"(,"extensionsRequired":["KHR_draco_mesh_compression","EXT_meshopt_compression"]})",
		"extensionsRequired", "KHR_draco_mesh_compression, EXT_meshopt_compression", __LINE__);

	fails("{" + asset + R"(,"buffers":{}})", "buffers", "array", __LINE__);
	fails("{" + asset + R"(,"buffers":[{"uri":"b.bin"}]})", "buffers[0]", "byteLength", __LINE__);
	fails("{" + asset + R"(,"buffers":[{"byteLength":0,"uri":"b.bin"}]})", "buffers[0]", "byteLength = 0", __LINE__);
	fails("{" + asset + R"(,"buffers":[{"byteLength":4}]})", "buffers[0]", "sin \"uri\"", __LINE__);
	fails("{" + asset + R"(,"buffers":[{"byteLength":4,"uri":"otro.bin"}]})", "buffers[0]", "otro.bin", __LINE__);
	fails("{" + asset + R"(,"buffers":[{"byteLength":17,"uri":"b.bin"}]})", "buffers[0]", "16 bytes", __LINE__);
	fails("{" + asset + R"(,"buffers":[{"byteLength":4,"uri":7}]})", "buffers[0]", "cadena", __LINE__);
	fails("{" + asset + R"(,"buffers":[{"byteLength":-1,"uri":"b.bin"}]})", "buffers[0]", "entero", __LINE__);

	fails("{" + asset + "," + buffer + R"(,"bufferViews":[{"buffer":1,"byteLength":4}]})", "bufferViews[0]", "no existe", __LINE__);
	fails("{" + asset + "," + buffer + R"(,"bufferViews":[{"byteLength":4}]})", "bufferViews[0]", "buffer", __LINE__);
	fails("{" + asset + "," + buffer + R"(,"bufferViews":[{"buffer":0,"byteOffset":8,"byteLength":9}]})", "bufferViews[0]", "se sale", __LINE__);
	fails("{" + asset + "," + buffer + R"(,"bufferViews":[{"buffer":0,"byteLength":16,"byteStride":6}]})", "bufferViews[0]", "byteStride", __LINE__);
	fails("{" + asset + "," + buffer + R"(,"bufferViews":[{"buffer":0,"byteLength":16,"byteStride":256}]})", "bufferViews[0]", "byteStride", __LINE__);

	fails(with(R"("accessors":[{"bufferView":0,"componentType":5124,"count":1,"type":"SCALAR"}])"), "accessors[0]", "5124", __LINE__);
	fails(with(R"("accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"VEC5"}])"), "accessors[0]", "VEC5", __LINE__);
	fails(with(R"("accessors":[{"bufferView":0,"componentType":5126,"count":0,"type":"SCALAR"}])"), "accessors[0]", "count", __LINE__);
	fails(with(R"("accessors":[{"bufferView":0,"componentType":5126,"type":"SCALAR"}])"), "accessors[0]", "count", __LINE__);
	fails(with(R"("accessors":[{"bufferView":3,"componentType":5126,"count":1,"type":"SCALAR"}])"), "accessors[0]", "no existe", __LINE__);
	fails(with(R"("accessors":[{"bufferView":0,"componentType":5126,"normalized":true,"count":1,"type":"SCALAR"}])"), "accessors[0]", "normalized", __LINE__);
	fails(with(R"("accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"SCALAR","sparse":{}}])"), "accessors[0]", "sparse", __LINE__);
	fails(with(R"("accessors":[{"bufferView":0,"byteOffset":2,"componentType":5126,"count":1,"type":"SCALAR"}])"), "accessors[0]", "alineado", __LINE__);
	// 2 VEC3 float = 24 bytes en un view de 16.
	fails(with(R"("accessors":[{"bufferView":0,"componentType":5126,"count":2,"type":"VEC3"}])"), "accessors[0]", "se sale", __LINE__);
	// Uno solo cabe (12), pero no desde el byte 8.
	fails(with(R"("accessors":[{"bufferView":0,"byteOffset":8,"componentType":5126,"count":1,"type":"VEC3"}])"), "accessors[0]", "se sale", __LINE__);
	// Un MAT4 de float (64 bytes) no cabe en 16.
	fails(with(R"("accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"MAT4"}])"), "accessors[0]", "se sale", __LINE__);
	fails("{" + asset + "," + buffer + R"(,"bufferViews":[{"buffer":0,"byteLength":16,"byteStride":4}],)" +
		R"("accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"VEC2"}]})", "accessors[0]", "byteStride", __LINE__);

	// Los que sí valen en el límite: 4 floats seguidos llenan los 16 bytes;
	// con stride 12, 2 VEC2 = 12 + 8 = 20 > 16 no, pero 1 sí; un MAT2 de bytes
	// son 2 columnas de 2 + 2 de relleno = 8 bytes.
	{
		const GltfDocument doc = read_gltf_document(bytes_of(with(
			R"("accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"SCALAR"},
			                {"bufferView":0,"byteOffset":12,"componentType":5126,"count":1,"type":"SCALAR"},
			                {"bufferView":0,"componentType":5121,"count":2,"type":"MAT2"}])")), load);
		CHECK(doc.accessors.size() == 3 && doc.accessors[2].stride == 8 && doc.accessors[2].is_matrix);
		expect_error([&] { (void)read_accessor_floats(doc, 2, "nodes[0]"); }, "nodes[0]", "matriz", __LINE__);
	}
}

// ----------------------------------------------------------------------------
// 6) Buffers externos por callback
// ----------------------------------------------------------------------------
static void test_external_buffers()
{
	using namespace luxel::detail;
	std::vector<std::string> asked;
	const luxel::gltf::LoadExternal load = [&](std::string_view uri) -> std::optional<std::vector<std::byte>> {
		asked.emplace_back(uri);
		// 3 bytes más de los que dice byteLength: se recortan.
		return std::vector<std::byte>(uri == "dos partes.bin" ? 11 : 4, std::byte{ 7 });
	};
	const std::string json = R"({"asset":{"version":"2.0"},"buffers":[
		{"byteLength":8,"uri":"dos%20partes.bin"},{"byteLength":4,"uri":"sub/b.bin"}]})";
	const GltfDocument doc = read_gltf_document(bytes_of(json), load);
	CHECK((asked == std::vector<std::string>{ "dos partes.bin", "sub/b.bin" }));
	CHECK(doc.buffers.size() == 2 && doc.buffers[0].size() == 8 && doc.buffers[1].size() == 4);

	// Sin callback, un buffer externo es "no se encontró".
	expect_error([&] { (void)read_gltf_document(bytes_of(json), nullptr); }, "buffers[0]", "dos partes.bin", __LINE__);
	// Un .glb cuyo buffer 0 no tiene uri pero el fichero no trae trozo BIN.
	expect_error([&] { (void)read_gltf_document(make_glb(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4}]})", {}), nullptr); },
		"buffers[0]", "BIN", __LINE__);
	// El trozo BIN puede tener hasta 3 bytes de relleno, no más.
	expect_error([&] { (void)read_gltf_document(make_glb(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4}]})",
		std::vector<std::byte>(8)), nullptr); }, "buffers[0]", "BIN", __LINE__);
}

// ----------------------------------------------------------------------------
// 7) Modelos de Khronos (tests/assets/gltf, sin versionar)
// ----------------------------------------------------------------------------

// Todo lo que se puede comprobar sin saber qué hay en cada modelo: cada
// accessor que no es matriz se lee y respeta su "min"/"max" (si los trae), y
// los índices de cada primitiva caben en su POSITION.
static void check_model(const std::filesystem::path& path)
{
	using namespace luxel::detail;
	const std::optional<std::vector<std::byte>> file = read_file(path);
	if (!file) { std::cout << "  (no esta " << path.filename().string() << ": se salta)\n"; return; }

	const std::filesystem::path folder = path.parent_path();
	const luxel::gltf::LoadExternal load = [&](std::string_view uri) { return read_file(folder / std::filesystem::path(std::u8string(uri.begin(), uri.end()))); };
	const GltfDocument doc = read_gltf_document(*file, load);
	std::cout << "  " << path.parent_path().filename().string() << "/" << path.filename().string() << ": "
		<< doc.buffers.size() << " buffers, " << doc.buffer_views.size() << " views, " << doc.accessors.size() << " accessors\n";

	const luxel::json::Array* accessors = doc.root.find("accessors")->as_array();
	bool all_in_range = true;
	for (uint32_t i = 0; i < doc.accessors.size(); ++i)
	{
		if (doc.accessors[i].is_matrix) { continue; }
		const std::vector<float> values = read_accessor_floats(doc, i, "test");
		const luxel::json::Value& object = (*accessors)[i];
		const luxel::json::Array* min = object.find("min") ? object.find("min")->as_array() : nullptr;
		const luxel::json::Array* max = object.find("max") ? object.find("max")->as_array() : nullptr;
		const uint32_t n = doc.accessors[i].components;
		for (size_t k = 0; k < values.size(); ++k)
		{
			const double eps = 1e-4 * (1.0 + std::abs(values[k]));
			if (min && values[k] < (*min)[k % n].as_number().value_or(-1e30) - eps) { all_in_range = false; }
			if (max && values[k] > (*max)[k % n].as_number().value_or(1e30) + eps) { all_in_range = false; }
		}
	}
	CHECK(all_in_range);

	bool indices_ok = true;
	if (const luxel::json::Value* meshes = doc.root.find("meshes")) {
		for (const luxel::json::Value& mesh : *meshes->as_array()) {
			for (const luxel::json::Value& primitive : *mesh.find("primitives")->as_array()) {
				const uint32_t position = *primitive.find("attributes")->find("POSITION")->as_int<uint32_t>();
				const luxel::json::Value* index_value = primitive.find("indices");
				if (!index_value) { continue; }
				for (const uint32_t index : read_accessor_indices(doc, *index_value->as_int<uint32_t>(), "test")) {
					if (index >= doc.accessors[position].count) { indices_ok = false; }
				}
			}
		}
	}
	CHECK(indices_ok);
}

static void test_khronos_models()
{
	const std::filesystem::path root = std::filesystem::path(LUXEL_TEST_ASSETS_DIR) / "gltf";
	for (const char* model : {
		"Box/Box.gltf", "Box/Box.glb", "BoxEmbedded/Box.gltf",
		"BoxTextured/BoxTextured.gltf", "BoxTextured/BoxTextured.glb",
		"Duck/Duck.gltf", "Duck/Duck.glb",
		"OrientationTest/OrientationTest.glb", "AlphaBlendModeTest/AlphaBlendModeTest.glb" })
	{
		check_model(root / model);
	}

	// Las tres versiones de Box dan las mismas posiciones (accessor 2 en los
	// tres ficheros, según su JSON).
	std::vector<std::vector<float>> positions;
	for (const char* model : { "Box/Box.gltf", "Box/Box.glb", "BoxEmbedded/Box.gltf" })
	{
		const std::filesystem::path path = root / model;
		const std::optional<std::vector<std::byte>> file = read_file(path);
		if (!file) { continue; }
		const luxel::gltf::LoadExternal load = [&](std::string_view uri) { return read_file(path.parent_path() / std::string(uri)); };
		const luxel::detail::GltfDocument doc = luxel::detail::read_gltf_document(*file, load);
		const uint32_t accessor = *doc.root.find("meshes")->as_array()->at(0).find("primitives")->as_array()->at(0)
			.find("attributes")->find("POSITION")->as_int<uint32_t>();
		positions.push_back(luxel::detail::read_accessor_floats(doc, accessor, "test"));
	}
	if (positions.size() == 3) {
		CHECK(positions[0].size() == 72);
		CHECK(positions[0] == positions[1] && positions[1] == positions[2]);
	}
}

int main()
{
	std::cout << std::unitbuf;
	run("[1] glb por trozos", test_glb);
	run("[2] base64, URI data: y %XX", test_base64);
	run("[3] read_element", test_read_element);
	run("[4] documento a mano", test_document);
	run("[5] errores del documento", test_document_errors);
	run("[6] buffers externos", test_external_buffers);
	run("[7] modelos de Khronos", test_khronos_models);

	if (g_failures == 0) {
		std::cout << "TODO OK\n";
		return 0;
	}
	std::cout << g_failures << " FALLOS\n";
	return 1;
}
