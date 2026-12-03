// Pruebas del lector de glTF de luxel_3d (hito GL, docs/gltf-design.md), sin
// GPU ni ventana. Caja blanca: ve las funciones de luxel_3d/src/gltf_*.
//
// GL1 (contenedor y datos):
//   1 .glb por trozos          2 base64, URI data: y %XX     3 read_element
//   4 documento a mano (.gltf y .glb) y lectura de accessors
//   5 errores del documento    6 buffers externos por callback
//   7 modelos de Khronos en tests/assets/gltf (si están)
// GL2 (mallas):
//   8 primitivas a mano (atributos, índices u8/u16/u32 o ninguno, material)
//   9 normales planas      10 errores de las mallas      11 mallas de Khronos
// GL3 (materiales, texturas, imágenes y samplers):
//   12 a mano (y los 6 minFilter)   13 errores   14 modelos de Khronos
// GL4 (nodos y escenas):
//   15 cuaterniones   16 nodos a mano e instances()   17 errores   18 Khronos

#include "gltf_document.h"
#include <luxel/json/json.h>
#include <luxel/math/quaternion.h>
#include <array>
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

// ----------------------------------------------------------------------------
// GL2: mallas
// ----------------------------------------------------------------------------

// Monta un .gltf de prueba: cada add() mete unos valores en el buffer
// (alineados a 4) con su bufferView y su accessor, y devuelve el número del
// accessor. El buffer va en "b.bin" (por el callback, sin depender del base64).
struct DocBuilder
{
	std::vector<std::byte> bin;
	std::string views;
	std::string accessors;
	uint32_t count = 0;

	template <typename T>
	uint32_t add(const std::vector<T>& values, int component_type, const char* type, size_t elements, bool normalized = false)
	{
		while (bin.size() % 4 != 0) { bin.push_back(std::byte{ 0 }); }
		const size_t offset = bin.size();
		for (const T& v : values) { put(bin, v); }
		const std::string separator = count == 0 ? "" : ",";
		views += separator + R"({"buffer":0,"byteOffset":)" + std::to_string(offset) + R"(,"byteLength":)" +
			std::to_string(bin.size() - offset) + "}";
		accessors += separator + R"({"bufferView":)" + std::to_string(count) + R"(,"componentType":)" +
			std::to_string(component_type) + R"(,"count":)" + std::to_string(elements) + R"(,"type":")" + type + "\"" +
			(normalized ? R"(,"normalized":true)" : "") + "}";
		return count++;
	}

	std::string json(const std::string& meshes, const std::string& extra) const
	{
		return R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":)" + std::to_string(bin.size()) +
			R"(,"uri":"b.bin"}],"bufferViews":[)" + views + R"(],"accessors":[)" + accessors + R"(],"meshes":)" + meshes +
			(extra.empty() ? "" : "," + extra) + "}";
	}

	luxel::gltf::Model load(const std::string& meshes, const std::string& extra = "") const
	{
		const luxel::gltf::LoadExternal loader = [this](std::string_view) { return std::optional(bin); };
		return luxel::gltf::load_gltf(bytes_of(json(meshes, extra)), loader);
	}

	void fails(const std::string& meshes, std::string_view where, std::string_view fragment, int line, const std::string& extra = "") const
	{
		expect_error([&] { (void)load(meshes, extra); }, where, fragment, line);
	}
};

static std::string num(uint32_t n) { return std::to_string(n); }

// El triángulo (0,0,0) (1,0,0) (0,1,0), antihorario visto desde +Z.
static const std::vector<float> k_triangle = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };

// 8) Primitivas hechas a mano: atributos, los tres tipos de índice, sin
//    índices, sin UV, material y nombre.
static void test_primitives()
{
	DocBuilder b;
	const uint32_t pos = b.add(k_triangle, 5126, "VEC3", 3);
	const uint32_t nrm = b.add(std::vector<float>{ 0, 0, 1, 0, 0, 1, 0, 0, 1 }, 5126, "VEC3", 3);
	const uint32_t uv16 = b.add(std::vector<uint16_t>{ 0, 0, 65535, 0, 0, 65535 }, 5123, "VEC2", 3, true);
	const uint32_t i8 = b.add(std::vector<uint8_t>{ 0, 1, 2 }, 5121, "SCALAR", 3);
	const uint32_t i16 = b.add(std::vector<uint16_t>{ 0, 1, 2 }, 5123, "SCALAR", 3);
	const uint32_t i32 = b.add(std::vector<uint32_t>{ 0, 1, 2 }, 5125, "SCALAR", 3);
	const uint32_t pos6 = b.add(std::vector<float>{ 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 0, 1, 0, 1, 1 }, 5126, "VEC3", 6);
	const uint32_t nrm6 = b.add(std::vector<float>(18, 0.0f), 5126, "VEC3", 6);

	const std::string attributes = R"({"POSITION":)" + num(pos) + R"(,"NORMAL":)" + num(nrm) + R"(,"TEXCOORD_0":)" + num(uv16) + "}";
	const luxel::gltf::Model model = b.load(std::string("[") +
		R"({"name":"Tri","primitives":[)" +
		R"({"attributes":)" + attributes + R"(,"indices":)" + num(i8) + R"(,"material":0},)" +
		R"({"attributes":)" + attributes + R"(,"indices":)" + num(i16) + R"(,"mode":4},)" +
		R"({"attributes":)" + attributes + R"(,"indices":)" + num(i32) + "}]}," +
		R"({"primitives":[{"attributes":{"POSITION":)" + num(pos6) + R"(,"NORMAL":)" + num(nrm6) + "}}]}]",
		R"("materials":[{}])");

	CHECK(model.meshes.size() == 2);
	if (model.meshes.size() != 2) { return; }
	const luxel::gltf::Mesh& tri = model.meshes[0];
	CHECK(tri.name == "Tri" && model.meshes[1].name.empty());
	CHECK(tri.primitives.size() == 3);
	if (tri.primitives.size() != 3) { return; }

	const luxel::MeshData& mesh = tri.primitives[0].mesh;
	CHECK(mesh.vertices.size() == 3);
	CHECK((mesh.indices == std::vector<uint32_t>{ 0, 1, 2 }));
	CHECK(mesh.vertices[1].position[0] == 1.0f && mesh.vertices[2].position[1] == 1.0f);
	CHECK(mesh.vertices[0].normal[2] == 1.0f);
	// La UV tal cual (sin voltear la V): (1, 0) y (0, 1).
	CHECK(mesh.vertices[1].uv[0] == 1.0f && mesh.vertices[1].uv[1] == 0.0f);
	CHECK(mesh.vertices[2].uv[0] == 0.0f && mesh.vertices[2].uv[1] == 1.0f);
	CHECK(tri.primitives[0].material == 0u);
	CHECK(!tri.primitives[1].material.has_value());
	CHECK(tri.primitives[1].mesh.indices == mesh.indices && tri.primitives[2].mesh.indices == mesh.indices);

	// Sin índices: de 3 en 3. Sin TEXCOORD_0: UV (0, 0).
	const luxel::MeshData& six = model.meshes[1].primitives[0].mesh;
	CHECK((six.indices == std::vector<uint32_t>{ 0, 1, 2, 3, 4, 5 }));
	CHECK(six.vertices.size() == 6 && six.vertices[4].uv[0] == 0.0f && six.vertices[4].uv[1] == 0.0f);

	// Un fichero sin meshes da un modelo vacío.
	const luxel::gltf::Model empty = luxel::gltf::load_gltf(bytes_of(R"({"asset":{"version":"2.0"}})"), nullptr);
	CHECK(empty.meshes.empty());
}

// 9) Normales planas.
static void test_flat_normals()
{
	using luxel::detail::make_flat_shaded;
	auto vertex = [](float x, float y, float z, float u, float v) {
		return luxel::Vertex3D{ { x, y, z }, { 0, 0, 0 }, { u, v } };
	};

	// Un cuadrado en XY (antihorario visto desde +Z) con 4 vértices
	// compartidos -> 6 vértices, todos con normal +Z.
	luxel::MeshData quad;
	quad.vertices = { vertex(0, 0, 0, 0, 1), vertex(1, 0, 0, 1, 1), vertex(1, 1, 0, 1, 0), vertex(0, 1, 0, 0, 0) };
	quad.indices = { 0, 1, 2, 0, 2, 3 };
	const luxel::MeshData flat = make_flat_shaded(quad);
	CHECK(flat.vertices.size() == 6);
	CHECK((flat.indices == std::vector<uint32_t>{ 0, 1, 2, 3, 4, 5 }));
	bool same_corners = true, plus_z = true;
	for (size_t i = 0; i < 6; ++i)
	{
		const luxel::Vertex3D& original = quad.vertices[quad.indices[i]];
		const luxel::Vertex3D& copy = flat.vertices[i];
		for (int k = 0; k < 3; ++k) { if (copy.position[k] != original.position[k]) { same_corners = false; } }
		for (int k = 0; k < 2; ++k) { if (copy.uv[k] != original.uv[k]) { same_corners = false; } }
		if (copy.normal[0] != 0.0f || copy.normal[1] != 0.0f || copy.normal[2] != 1.0f) { plus_z = false; }
	}
	CHECK(same_corners);
	CHECK(plus_z);

	// El mismo triángulo al revés (horario visto desde +Z) mira a -Z; uno
	// sin área da (0, 1, 0), sin NaN; uno diminuto sigue dando longitud 1.
	luxel::MeshData mixed;
	mixed.vertices = { vertex(0, 0, 0, 0, 0), vertex(1, 0, 0, 0, 0), vertex(0, 1, 0, 0, 0), vertex(2, 0, 0, 0, 0),
		vertex(0, 0, 0, 0, 0), vertex(1e-6f, 0, 0, 0, 0), vertex(0, 0, 1e-6f, 0, 0) };
	mixed.indices = { 0, 2, 1, 0, 1, 3, 4, 6, 5 };
	const luxel::MeshData m = make_flat_shaded(mixed);
	CHECK(m.vertices.size() == 9);
	CHECK(m.vertices[0].normal[2] == -1.0f);
	CHECK(m.vertices[3].normal[0] == 0.0f && m.vertices[3].normal[1] == 1.0f && m.vertices[3].normal[2] == 0.0f);
	// (0,0,1e-6) x (1e-6,0,0) = (0, 1e-12, 0) -> (0, 1, 0) por cálculo, no por repuesto.
	CHECK(near(m.vertices[6].normal[1], 1.0) && m.vertices[6].normal[0] == 0.0f);

	// Por load_gltf: una primitiva sin NORMAL sale con las normales planas.
	DocBuilder b;
	const uint32_t pos = b.add(std::vector<float>{ 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0 }, 5126, "VEC3", 4);
	const uint32_t idx = b.add(std::vector<uint16_t>{ 0, 1, 2, 0, 2, 3 }, 5123, "SCALAR", 6);
	const luxel::gltf::Model model = b.load(R"([{"primitives":[{"attributes":{"POSITION":)" + num(pos) +
		R"(},"indices":)" + num(idx) + "}]}]");
	const luxel::MeshData& loaded = model.meshes.at(0).primitives.at(0).mesh;
	CHECK(loaded.vertices.size() == 6 && loaded.vertices[5].normal[2] == 1.0f);
}

// 10) Errores de las mallas.
static void test_mesh_errors()
{
	DocBuilder b;
	const uint32_t pos = b.add(k_triangle, 5126, "VEC3", 3);
	const uint32_t vec2 = b.add(std::vector<float>{ 0, 0, 1, 0, 0, 1 }, 5126, "VEC2", 3);
	const uint32_t pos_u16 = b.add(std::vector<uint16_t>{ 0, 0, 0, 1, 0, 0, 0, 1, 0 }, 5123, "VEC3", 3, true);
	const uint32_t nrm2 = b.add(std::vector<float>{ 0, 0, 1, 0, 0, 1 }, 5126, "VEC3", 2);
	const uint32_t uv_u8 = b.add(std::vector<uint8_t>{ 0, 0, 1, 0, 0, 1 }, 5121, "VEC2", 3);
	const uint32_t idx_out = b.add(std::vector<uint16_t>{ 0, 1, 3 }, 5123, "SCALAR", 3);
	const uint32_t idx_four = b.add(std::vector<uint16_t>{ 0, 1, 2, 0 }, 5123, "SCALAR", 4);
	const uint32_t idx_float = b.add(std::vector<float>{ 0, 1, 2 }, 5126, "SCALAR", 3);
	const uint32_t pos4 = b.add(std::vector<float>(12, 0.0f), 5126, "VEC3", 4);

	auto prim = [](const std::string& body) { return R"([{"primitives":[{)" + body + "}]}]"; };
	const std::string P = R"("attributes":{"POSITION":)" + num(pos) + "}";
	const std::string W = "meshes[0].primitives[0]";

	b.fails(prim(P + R"(,"mode":1)"), W, "mode 1", __LINE__);
	b.fails(prim(R"("indices":0)"), W, "attributes", __LINE__);
	b.fails(prim(R"("attributes":{"NORMAL":)" + num(pos) + "}"), W + ".attributes", "POSITION", __LINE__);
	b.fails(prim(R"("attributes":{"POSITION":)" + num(vec2) + "}"), W + ".attributes.POSITION", "VEC3", __LINE__);
	b.fails(prim(R"("attributes":{"POSITION":)" + num(pos_u16) + "}"), W + ".attributes.POSITION", "float", __LINE__);
	b.fails(prim(R"("attributes":{"POSITION":)" + num(pos) + R"(,"NORMAL":)" + num(nrm2) + "}"), W + ".attributes.NORMAL", "2 elementos", __LINE__);
	b.fails(prim(R"("attributes":{"POSITION":)" + num(pos) + R"(,"TEXCOORD_0":)" + num(pos) + "}"), W + ".attributes.TEXCOORD_0", "VEC2", __LINE__);
	b.fails(prim(R"("attributes":{"POSITION":)" + num(pos) + R"(,"TEXCOORD_0":)" + num(uv_u8) + "}"), W + ".attributes.TEXCOORD_0", "normalizados", __LINE__);
	b.fails(prim(R"("attributes":{"POSITION":99})"), W + ".attributes", "no existe", __LINE__);
	b.fails(prim(P + R"(,"indices":)" + num(idx_out)), W + ".indices", "\xC3\xADndice 3", __LINE__);
	b.fails(prim(P + R"(,"indices":)" + num(idx_four)), W + ".indices", "m\xC3\xBAltiplo de 3", __LINE__);
	b.fails(prim(P + R"(,"indices":)" + num(idx_float)), W + ".indices", "SCALAR", __LINE__);
	b.fails(prim(R"("attributes":{"POSITION":)" + num(pos4) + "}"), W, "4 v\xC3\xA9rtices", __LINE__);
	b.fails(prim(P + R"(,"material":1)"), W, "material", __LINE__, R"("materials":[{}])");
	b.fails(prim(P + R"(,"material":0)"), W, "material", __LINE__);
	b.fails(R"([{"primitives":[]}])", "meshes[0]", "primitives", __LINE__);
	b.fails(R"([{"name":"x"}])", "meshes[0]", "primitives", __LINE__);
	b.fails(R"({})", "meshes", "array", __LINE__);
	b.fails(R"([7])", "meshes[0]", "objeto", __LINE__);
}

// 11) Mallas de los modelos de Khronos.

// Volumen con signo (suma de a . (b x c) / 6): positivo si todos los
// triángulos miran hacia fuera (y solo es el de la figura si está cerrada).
static double signed_volume(const luxel::MeshData& mesh)
{
	double volume = 0;
	for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
	{
		const float* a = mesh.vertices[mesh.indices[t]].position;
		const float* b = mesh.vertices[mesh.indices[t + 1]].position;
		const float* c = mesh.vertices[mesh.indices[t + 2]].position;
		volume += (double(a[0]) * (double(b[1]) * c[2] - double(b[2]) * c[1])
			- double(a[1]) * (double(b[0]) * c[2] - double(b[2]) * c[0])
			+ double(a[2]) * (double(b[0]) * c[1] - double(b[1]) * c[0])) / 6.0;
	}
	return volume;
}

static std::optional<luxel::gltf::Model> load_asset_model(const char* relative)
{
	const std::filesystem::path path = std::filesystem::path(LUXEL_TEST_ASSETS_DIR) / "gltf" / relative;
	const std::optional<std::vector<std::byte>> file = read_file(path);
	if (!file) { std::cout << "  (no esta " << relative << ": se salta)\n"; return std::nullopt; }
	const luxel::gltf::LoadExternal load = [&](std::string_view uri) { return read_file(path.parent_path() / std::string(uri)); };
	return luxel::gltf::load_gltf(*file, load);
}

static void test_khronos_meshes()
{
	for (const char* box : { "Box/Box.gltf", "Box/Box.glb", "BoxEmbedded/Box.gltf", "BoxTextured/BoxTextured.gltf", "BoxTextured/BoxTextured.glb" })
	{
		const std::optional<luxel::gltf::Model> model = load_asset_model(box);
		if (!model) { continue; }
		CHECK(model->meshes.size() == 1 && model->meshes[0].primitives.size() == 1);
		if (model->meshes.empty() || model->meshes[0].primitives.empty()) { continue; }
		const luxel::gltf::Primitive& primitive = model->meshes[0].primitives[0];
		CHECK(primitive.mesh.vertices.size() == 24 && primitive.mesh.indices.size() == 36);
		CHECK(primitive.material == 0u);
		// Cubo de lado 1: volumen 1, positivo (antihorario visto desde fuera).
		const double volume = signed_volume(primitive.mesh);
		if (!near(volume, 1.0, 1e-5)) { std::cout << "  " << box << ": volumen " << volume << "\n"; }
		CHECK(near(volume, 1.0, 1e-5));
	}

	for (const char* other : { "Duck/Duck.gltf", "Duck/Duck.glb", "OrientationTest/OrientationTest.glb", "AlphaBlendModeTest/AlphaBlendModeTest.glb" })
	{
		const std::optional<luxel::gltf::Model> model = load_asset_model(other);
		if (!model) { continue; }
		size_t primitives = 0, vertices = 0, triangles = 0;
		bool unit_normals = true;
		for (const luxel::gltf::Mesh& mesh : model->meshes) {
			for (const luxel::gltf::Primitive& p : mesh.primitives) {
				++primitives;
				vertices += p.mesh.vertices.size();
				triangles += p.mesh.indices.size() / 3;
				for (const luxel::Vertex3D& v : p.mesh.vertices) {
					const double length = std::sqrt(double(v.normal[0]) * v.normal[0] + double(v.normal[1]) * v.normal[1] + double(v.normal[2]) * v.normal[2]);
					if (!near(length, 1.0, 1e-3)) { unit_normals = false; }
				}
			}
		}
		std::cout << "  " << other << ": " << model->meshes.size() << " mallas, " << primitives << " primitivas, "
			<< vertices << " vertices, " << triangles << " triangulos\n";
		CHECK(primitives > 0);
		CHECK(unit_normals);
	}
}

// ----------------------------------------------------------------------------
// GL3: materiales, texturas, imágenes y samplers
// ----------------------------------------------------------------------------

static bool contains(const std::vector<std::string>& warnings, std::string_view fragment)
{
	for (const std::string& w : warnings) { if (w.find(fragment) != std::string::npos) { return true; } }
	return false;
}

// 12) Materiales hechos a mano.
static void test_materials()
{
	using namespace luxel::gltf;
	DocBuilder b;
	const uint32_t pos = b.add(k_triangle, 5126, "VEC3", 3);
	const std::vector<uint8_t> png_bytes = { 0x89, 'P', 'N', 'G', 1, 2, 3 };
	const uint32_t image_view = b.add(png_bytes, 5121, "SCALAR", png_bytes.size());   // el accessor sobra; vale su view
	std::vector<std::byte> jpeg;
	for (int v : { 0xFF, 0xD8, 0xFF, 0xE0 }) { jpeg.push_back(static_cast<std::byte>(v)); }

	const std::string meshes = R"([{"primitives":[{"attributes":{"POSITION":)" + num(pos) + R"(},"material":1}]}])";
	const std::string extra =
		R"("materials":[{},)"
		R"({"name":"Hojas","pbrMetallicRoughness":{"baseColorFactor":[0.5,0.25,1,0.75],"baseColorTexture":{"index":1}},)"
		R"("alphaMode":"MASK","alphaCutoff":0.3,"doubleSided":true},)"
		R"({"alphaMode":"BLEND"},)"
		R"({"pbrMetallicRoughness":{"baseColorTexture":{"index":0,"texCoord":1}}},)"
		R"({"pbrMetallicRoughness":{"baseColorTexture":{"index":2,"extensions":{"KHR_texture_transform":{"scale":[2,2]}}}}}],)"
		R"("textures":[{"source":0,"sampler":1},{"source":1},{"source":2,"sampler":0},{"sampler":0}],)"
		R"("images":[{"uri":"tex%20tura.png","name":"fuera"},)"
		R"({"bufferView":)" + num(image_view) + R"(,"mimeType":"image/png"},)"
		R"({"uri":"data:image/jpeg;base64,)" + to_base64(jpeg) + R"("}],)"
		R"("samplers":[{},{"magFilter":9728,"minFilter":9987,"wrapS":33071,"wrapT":33648}])";
	const Model model = b.load(meshes, extra);

	CHECK(model.materials.size() == 5 && model.textures.size() == 4 && model.images.size() == 3 && model.samplers.size() == 2);
	if (model.materials.size() != 5 || model.textures.size() != 4 || model.images.size() != 3 || model.samplers.size() != 2) { return; }

	// Material vacío = los valores por defecto de glTF.
	const Material& plain = model.materials[0];
	CHECK(plain.name.empty() && plain.base_color == (std::array<float, 4>{ 1, 1, 1, 1 }));
	CHECK(!plain.base_texture && plain.alpha_mode == AlphaMode::Opaque && plain.alpha_cutoff == 0.5f && !plain.double_sided);

	const Material& leaves = model.materials[1];
	CHECK(leaves.name == "Hojas");
	CHECK(leaves.base_color == (std::array<float, 4>{ 0.5f, 0.25f, 1.0f, 0.75f }));
	CHECK(leaves.base_texture == 1u);
	CHECK(leaves.alpha_mode == AlphaMode::Mask && near(leaves.alpha_cutoff, 0.3) && leaves.double_sided);
	CHECK(model.meshes.at(0).primitives.at(0).material == 1u);

	// sRGB: la inversa exacta de pow(c, 2,2) (la que usa Renderer3D); el alfa no cambia.
	const std::array<float, 4> srgb = srgb_base_color(leaves);
	CHECK(near(std::pow(srgb[0], 2.2), 0.5, 1e-5) && near(std::pow(srgb[1], 2.2), 0.25, 1e-5) && srgb[2] == 1.0f);
	CHECK(srgb[3] == 0.75f);
	CHECK(near(srgb[0], 0.7297, 1e-3));

	// BLEND, texCoord 1 (sin textura) y KHR_texture_transform: se leen con aviso.
	CHECK(model.materials[2].alpha_mode == AlphaMode::Blend);
	CHECK(!model.materials[3].base_texture.has_value());
	CHECK(model.materials[4].base_texture == 2u);
	CHECK(contains(model.warnings, "materials[2]: alphaMode BLEND"));
	CHECK(contains(model.warnings, "materials[3].pbrMetallicRoughness.baseColorTexture: usa TEXCOORD_1"));
	CHECK(contains(model.warnings, "KHR_texture_transform"));
	CHECK(contains(model.warnings, "textures[3]: sin \"source\""));
	CHECK(model.warnings.size() == 4);

	// Texturas: imagen y sampler opcionales.
	CHECK(model.textures[0].image == 0u && model.textures[0].sampler == 1u);
	CHECK(model.textures[1].image == 1u && !model.textures[1].sampler);
	CHECK(!model.textures[3].image && model.textures[3].sampler == 0u);

	// Imágenes: fichero aparte (sin %XX), en un bufferView y en una URI data:.
	CHECK(model.images[0].uri == "tex tura.png" && model.images[0].data.empty() && model.images[0].name == "fuera");
	CHECK(model.images[1].uri.empty() && model.images[1].mime_type == "image/png");
	CHECK(model.images[1].data.size() == png_bytes.size() && model.images[1].data[1] == std::byte{ 'P' });
	CHECK(model.images[2].uri.empty() && model.images[2].mime_type == "image/jpeg" && model.images[2].data == jpeg);

	// Samplers: sin filtros = nullopt (decide la aplicación) y Repeat.
	const Sampler& none = model.samplers[0];
	CHECK(!none.mag_filter && !none.min_filter && !none.mip_filter);
	CHECK(none.wrap_s == Wrap::Repeat && none.wrap_t == Wrap::Repeat);
	const Sampler& full = model.samplers[1];
	CHECK(full.mag_filter == Filter::Nearest && full.min_filter == Filter::Linear && full.mip_filter == MipFilter::Linear);
	CHECK(full.wrap_s == Wrap::ClampToEdge && full.wrap_t == Wrap::MirroredRepeat);
}

// Las seis combinaciones de minFilter.
static void test_min_filters()
{
	using namespace luxel::gltf;
	DocBuilder b;
	const uint32_t pos = b.add(k_triangle, 5126, "VEC3", 3);
	const Model model = b.load(R"([{"primitives":[{"attributes":{"POSITION":)" + num(pos) + "}}]}]",
		R"("samplers":[{"minFilter":9728},{"minFilter":9729},{"minFilter":9984},{"minFilter":9985},{"minFilter":9986},{"minFilter":9987}])");
	const Filter f[] = { Filter::Nearest, Filter::Linear, Filter::Nearest, Filter::Linear, Filter::Nearest, Filter::Linear };
	const MipFilter m[] = { MipFilter::None, MipFilter::None, MipFilter::Nearest, MipFilter::Nearest, MipFilter::Linear, MipFilter::Linear };
	CHECK(model.samplers.size() == 6);
	for (size_t i = 0; i < model.samplers.size() && i < 6; ++i) {
		CHECK(model.samplers[i].min_filter == f[i] && model.samplers[i].mip_filter == m[i]);
	}
}

// 13) Errores de los materiales.
static void test_material_errors()
{
	DocBuilder b;
	const uint32_t pos = b.add(k_triangle, 5126, "VEC3", 3);
	const std::string meshes = R"([{"primitives":[{"attributes":{"POSITION":)" + num(pos) + "}}]}]";
	auto fails = [&](const std::string& extra, std::string_view where, std::string_view fragment, int line) {
		b.fails(meshes, where, fragment, line, extra);
	};
	const std::string pbr = "materials[0].pbrMetallicRoughness";

	fails(R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,1,1]}}])", pbr, "4 n\xC3\xBAmeros", __LINE__);
	fails(R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,1.5,1,1]}}])", pbr, "de 0 a 1", __LINE__);
	fails(R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,"x",1,1]}}])", pbr, "de 0 a 1", __LINE__);
	fails(R"("materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}])", pbr + ".baseColorTexture", "no existe", __LINE__);
	fails(R"("materials":[{"pbrMetallicRoughness":{"baseColorTexture":{}}}],"textures":[{}])", pbr + ".baseColorTexture", "index", __LINE__);
	fails(R"("materials":[{"pbrMetallicRoughness":7}])", "materials[0]", "objeto", __LINE__);
	fails(R"("materials":[{"alphaMode":"CUTOUT"}])", "materials[0]", "CUTOUT", __LINE__);
	fails(R"("materials":[{"alphaCutoff":-0.5}])", "materials[0]", "alphaCutoff", __LINE__);
	fails(R"("materials":[{"doubleSided":"si"}])", "materials[0]", "doubleSided", __LINE__);
	fails(R"("textures":[{"source":0}])", "textures[0]", "source", __LINE__);
	fails(R"("textures":[{"sampler":0}])", "textures[0]", "sampler", __LINE__);
	fails(R"("images":[{}])", "images[0]", "uno de los dos", __LINE__);
	fails(R"("images":[{"uri":"a.png","bufferView":0,"mimeType":"image/png"}])", "images[0]", "uno de los dos", __LINE__);
	fails(R"("images":[{"bufferView":0}])", "images[0]", "mimeType", __LINE__);
	fails(R"("images":[{"bufferView":5,"mimeType":"image/png"}])", "images[0]", "no existe", __LINE__);
	fails(R"("images":[{"uri":""}])", "images[0]", "vac", __LINE__);
	fails(R"("images":[{"uri":"data:image/png;base64,abc"}])", "images[0]", "base64", __LINE__);
	fails(R"("samplers":[{"magFilter":9984}])", "samplers[0]", "magFilter", __LINE__);
	fails(R"("samplers":[{"minFilter":1}])", "samplers[0]", "minFilter", __LINE__);
	fails(R"("samplers":[{"wrapT":5}])", "samplers[0]", "wrapT", __LINE__);
}

// 14) Materiales de los modelos de Khronos.
static void test_khronos_materials()
{
	using namespace luxel::gltf;
	const auto png_signature = [](const Image& image) {
		return image.data.size() > 8 && image.data[0] == std::byte{ 0x89 } && image.data[1] == std::byte{ 'P' }
			&& image.data[2] == std::byte{ 'N' } && image.data[3] == std::byte{ 'G' };
	};

	// BoxTextured: en .gltf, la imagen es un fichero aparte; en .glb, va dentro.
	struct Textured { const char* file; const char* uri; };
	for (const Textured& t : { Textured{ "BoxTextured/BoxTextured.gltf", "CesiumLogoFlat.png" }, Textured{ "BoxTextured/BoxTextured.glb", "" },
		Textured{ "Duck/Duck.gltf", "DuckCM.png" }, Textured{ "Duck/Duck.glb", "" } })
	{
		const std::optional<Model> model = load_asset_model(t.file);
		if (!model) { continue; }
		CHECK(model->materials.size() == 1 && model->textures.size() == 1 && model->images.size() == 1 && model->samplers.size() == 1);
		if (model->materials.empty() || model->images.empty() || model->samplers.empty()) { continue; }
		CHECK(model->materials[0].base_texture == 0u && model->textures.at(0).image == 0u);
		const Image& image = model->images[0];
		CHECK(image.uri == t.uri);
		if (image.uri.empty()) { CHECK(png_signature(image) && image.mime_type == "image/png"); }
		const Sampler& s = model->samplers[0];
		CHECK(s.mag_filter == Filter::Linear && s.min_filter == Filter::Nearest && s.mip_filter == MipFilter::Linear);
		CHECK(s.wrap_s == Wrap::Repeat && s.wrap_t == Wrap::Repeat);
		CHECK(model->warnings.empty());
	}

	if (const std::optional<Model> model = load_asset_model("AlphaBlendModeTest/AlphaBlendModeTest.glb"))
	{
		CHECK(model->materials.size() == 6);
		if (model->materials.size() == 6) {
			CHECK(model->materials[1].alpha_mode == AlphaMode::Blend);
			CHECK(model->materials[2].alpha_mode == AlphaMode::Mask && near(model->materials[2].alpha_cutoff, 0.25));
			CHECK(model->materials[3].alpha_mode == AlphaMode::Mask && near(model->materials[3].alpha_cutoff, 0.75));
			CHECK(model->materials[4].alpha_mode == AlphaMode::Mask && model->materials[4].alpha_cutoff == 0.5f);
			CHECK(model->materials[5].alpha_mode == AlphaMode::Opaque && model->materials[5].double_sided);
		}
		CHECK(model->warnings.size() == 1 && contains(model->warnings, "materials[1]: alphaMode BLEND"));
		// Tres JPEG y un PNG dentro del .glb.
		size_t jpegs = 0;
		for (const Image& image : model->images) {
			if (image.mime_type == "image/jpeg" && image.data.size() > 2 && image.data[0] == std::byte{ 0xFF } && image.data[1] == std::byte{ 0xD8 }) { ++jpegs; }
		}
		CHECK(jpegs == 3 && model->images.size() == 4 && png_signature(model->images[3]));
	}

	if (const std::optional<Model> model = load_asset_model("OrientationTest/OrientationTest.glb"))
	{
		CHECK(model->materials.size() == 7 && model->textures.empty());
		if (model->materials.size() == 7) {
			CHECK(model->materials[1].name == "MatX1" && near(model->materials[1].base_color[0], 0.8) && model->materials[1].base_color[1] == 0.0f);
		}
	}
}

// ----------------------------------------------------------------------------
// GL4: nodos y escenas
// ----------------------------------------------------------------------------

static bool near_point(const luxel::math::Vector3f& p, double x, double y, double z, double eps = 1e-5)
{
	return near(p.x, x, eps) && near(p.y, y, eps) && near(p.z, z, eps);
}

static bool near_matrix(const luxel::math::Matrix4x4& a, const luxel::math::Matrix4x4& b, double eps = 1e-5)
{
	for (size_t i = 0; i < 16; ++i) { if (!near(a.m[i], b.m[i], eps)) { return false; } }
	return true;
}

// Determinante de la parte 3x3 (giro + escala): negativo = espejo.
static double determinant3(const luxel::math::Matrix4x4& a)
{
	const auto e = [&](int row, int col) { return double(a.m[col * 4 + row]); };
	return e(0, 0) * (e(1, 1) * e(2, 2) - e(1, 2) * e(2, 1))
		- e(0, 1) * (e(1, 0) * e(2, 2) - e(1, 2) * e(2, 0))
		+ e(0, 2) * (e(1, 0) * e(2, 1) - e(1, 1) * e(2, 0));
}

// 15) La "rotation" de glTF (x, y, z, w) como la convierte el lector (con
//     math::Quaternion desde A1): un giro de "angle" alrededor de un eje es
//     q = (eje * sin(angle / 2), cos(angle / 2)), y tiene que dar lo mismo
//     que rotateX/Y/Z (mano derecha, positivo = antihorario mirando desde el
//     lado positivo del eje). Los cuaterniones en sí se prueban en test_math.
static void test_quaternions()
{
	using luxel::math::Matrix4x4;
	const auto rotation_from_quaternion = [](float x, float y, float z, float w) {
		return luxel::math::Quaternion{ x, y, z, w }.to_matrix();
	};
	CHECK(near_matrix(rotation_from_quaternion(0, 0, 0, 1), Matrix4x4::Identity()));
	for (const float angle : { 0.3f, 1.5707963f, -2.0f, 3.1415926f })
	{
		const float s = std::sin(angle / 2), c = std::cos(angle / 2);
		CHECK(near_matrix(rotation_from_quaternion(s, 0, 0, c), Matrix4x4::rotateX(angle)));
		CHECK(near_matrix(rotation_from_quaternion(0, s, 0, c), Matrix4x4::rotateY(angle)));
		CHECK(near_matrix(rotation_from_quaternion(0, 0, s, c), Matrix4x4::rotateZ(angle)));
	}
	// 90° en Y: +X va a -Z.
	const float h = std::sqrt(0.5f);
	CHECK(near_point(rotation_from_quaternion(0, h, 0, h) * luxel::math::Vector3f(1, 0, 0), 0, 0, -1));
	// 120° alrededor de (1,1,1): los ejes rotan X -> Y -> Z -> X.
	const float k = std::sin(1.0471976f) / std::sqrt(3.0f);
	const Matrix4x4 r = rotation_from_quaternion(k, k, k, 0.5f);
	CHECK(near_point(r * luxel::math::Vector3f(1, 0, 0), 0, 1, 0));
	CHECK(near_point(r * luxel::math::Vector3f(0, 1, 0), 0, 0, 1));
}

// 16) Nodos hechos a mano: TRS, matrix, jerarquía, escenas e instances().
static void test_nodes()
{
	using namespace luxel::gltf;
	using luxel::math::Vector3f;
	DocBuilder b;
	const uint32_t pos = b.add(k_triangle, 5126, "VEC3", 3);
	const std::string mesh = R"({"primitives":[{"attributes":{"POSITION":)" + num(pos) + "}}]}";
	const std::string meshes = "[" + mesh + "," + mesh + "]";
	const float h = std::sqrt(0.5f);
	const std::string q90y = "[0," + std::to_string(h) + ",0," + std::to_string(h) + "]";

	// 0: TRS (traslación, 90° en Y, escala 2 en X)    1: matrix (traslación 4, 5, 6)
	// 2: padre en (10,0,0) con hijos 3 (en (0,5,0), malla 1) y 4 (sin malla, hijo 5)
	// 5: malla 0 en (0,0,1) -> mundo (10,0,1)         6: suelto
	const std::string nodes = R"("nodes":[)"
		R"({"name":"trs","mesh":0,"translation":[1,2,3],"rotation":)" + q90y + R"(,"scale":[2,1,1]},)"
		R"({"mesh":1,"matrix":[1,0,0,0, 0,1,0,0, 0,0,1,0, 4,5,6,1]},)"
		R"({"translation":[10,0,0],"children":[3,4]},)"
		R"({"translation":[0,5,0],"mesh":1},)"
		R"({"children":[5]},)"
		R"({"translation":[0,0,1],"mesh":0},)"
		R"({"mesh":0}])";

	const Model model = b.load(meshes, nodes + R"(,"scenes":[{"nodes":[0,1]},{"name":"padres","nodes":[2]}],"scene":1)");
	CHECK(model.nodes.size() == 7 && model.scenes.size() == 2 && model.scene == 1u);
	if (model.nodes.size() != 7 || model.scenes.size() != 2) { return; }
	CHECK(model.nodes[0].name == "trs" && model.nodes[0].mesh == 0u && !model.nodes[2].mesh);
	CHECK((model.nodes[2].children == std::vector<uint32_t>{ 3, 4 }));
	CHECK(model.scenes[1].name == "padres");

	// T * R * S: (1,0,0) -> escala (2,0,0) -> gira a (0,0,-2) -> mueve a (1,2,1).
	CHECK(near_point(model.nodes[0].local * Vector3f(1, 0, 0), 1, 2, 1));
	CHECK(near_point(model.nodes[0].local * Vector3f(0, 1, 0), 1, 3, 3));
	CHECK(near_point(model.nodes[1].local * Vector3f(0, 0, 0), 4, 5, 6));

	// Escena 1 (la del fichero): el padre no tiene malla; salen 3 y 5.
	const std::vector<Instance> scene1 = instances(model);
	CHECK(scene1.size() == 2);
	if (scene1.size() == 2) {
		CHECK(scene1[0].node == 3 && scene1[0].mesh == 1 && near_point(scene1[0].world * Vector3f(0, 0, 0), 10, 5, 0));
		CHECK(scene1[1].node == 5 && scene1[1].mesh == 0 && near_point(scene1[1].world * Vector3f(0, 0, 0), 10, 0, 1));
	}
	// Con una matriz raíz por delante (la colocación en el nivel).
	const std::vector<Instance> moved = instances(model, luxel::math::Matrix4x4::translate({ 0, 0, -100 }));
	CHECK(moved.size() == 2 && near_point(moved[1].world * Vector3f(0, 0, 0), 10, 0, -99));

	// Sin "scene": la 0.
	Model first = model;
	first.scene.reset();
	const std::vector<Instance> scene0 = instances(first);
	CHECK(scene0.size() == 2 && scene0[0].node == 0 && scene0[1].node == 1);

	// Sin escenas: todas las raíces en orden (0, 1, 2 -> 3, 5; 6).
	const Model no_scenes = b.load(meshes, nodes);
	const std::vector<Instance> roots = instances(no_scenes);
	std::vector<uint32_t> order;
	for (const Instance& i : roots) { order.push_back(i.node); }
	CHECK((order == std::vector<uint32_t>{ 0, 1, 3, 5, 6 }));
	CHECK(!no_scenes.scene.has_value());

	// Sin nodos: cada malla en el origen.
	const std::vector<Instance> bare = instances(b.load(meshes));
	CHECK(bare.size() == 2 && bare[1].mesh == 1 && near_matrix(bare[1].world, luxel::math::Matrix4x4::Identity()));

	// El cuaternión casi unitario se normaliza (escala 1 de verdad).
	const Model rough = b.load(meshes, R"("nodes":[{"mesh":0,"rotation":[0,0,0,1.001]}])");
	CHECK(near_matrix(rough.nodes.at(0).local, luxel::math::Matrix4x4::Identity()));

	// Una cadena de 100.000 nodos: sin recursión, no desborda la pila (y la
	// comprobación de ciclos es lineal). Traslaciones enteras: la suma es exacta.
	std::string chain = R"("nodes":[)";
	for (int i = 0; i < 100000; ++i) {
		chain += i + 1 < 100000 ? R"({"translation":[0,1,0],"children":[)" + std::to_string(i + 1) + "]},"
			: R"({"mesh":0}])";
	}
	const std::vector<Instance> deep = instances(b.load(meshes, chain));
	CHECK(deep.size() == 1 && near_point(deep[0].world * Vector3f(0, 0, 0), 0, 99999, 0));
}

// 17) Errores de los nodos y las escenas.
static void test_node_errors()
{
	DocBuilder b;
	const uint32_t pos = b.add(k_triangle, 5126, "VEC3", 3);
	const std::string meshes = R"([{"primitives":[{"attributes":{"POSITION":)" + num(pos) + "}}]}]";
	auto fails = [&](const std::string& extra, std::string_view where, std::string_view fragment, int line) {
		b.fails(meshes, where, fragment, line, extra);
	};
	fails(R"("nodes":[{"matrix":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1],"translation":[0,0,0]}])", "nodes[0]", "matrix", __LINE__);
	fails(R"("nodes":[{"matrix":[1,0,0]}])", "nodes[0]", "16", __LINE__);
	fails(R"("nodes":[{"translation":[0,"a",0]}])", "nodes[0]", "translation", __LINE__);
	fails(R"("nodes":[{"rotation":[0,0,0,0]}])", "nodes[0]", "rotation", __LINE__);
	fails(R"("nodes":[{"scale":[1,1]}])", "nodes[0]", "scale", __LINE__);
	fails(R"("nodes":[{"mesh":1}])", "nodes[0]", "mesh", __LINE__);
	fails(R"("nodes":[{"children":[1]}])", "nodes[0]", "children[0]", __LINE__);
	fails(R"("nodes":[{"children":[-1]}])", "nodes[0]", "children[0]", __LINE__);
	fails(R"("nodes":[{"children":[2]},{"children":[2]},{}])", "nodes[2]", "dos nodos", __LINE__);
	fails(R"("nodes":[{"children":[1,1]},{}])", "nodes[1]", "repetido", __LINE__);
	fails(R"("nodes":[{"children":[0]}])", "nodes[0]", "ciclo", __LINE__);
	fails(R"("nodes":[{"children":[1]},{"children":[2]},{"children":[0]}])", "nodes[0]", "ciclo", __LINE__);
	fails(R"("nodes":[{"children":[1]},{}],"scenes":[{"nodes":[1]}])", "scenes[0].nodes[0]", "ra\xC3\xADz", __LINE__);
	fails(R"("nodes":[{}],"scenes":[{"nodes":[3]}])", "scenes[0].nodes[0]", "no es un nodo", __LINE__);
	fails(R"("nodes":[{}],"scenes":[{"nodes":[0]}],"scene":1)", "scene", "no existe", __LINE__);
	fails(R"("scene":0)", "scene", "no existe", __LINE__);
}

// 18) Nodos de los modelos de Khronos.
static void test_khronos_nodes()
{
	using namespace luxel::gltf;
	// Box: un nodo raíz con una matriz que gira -90° en X (pasa de Z arriba,
	// COLLADA, a Y arriba) y su hijo con la malla.
	for (const char* box : { "Box/Box.gltf", "Box/Box.glb" })
	{
		const std::optional<Model> model = load_asset_model(box);
		if (!model) { continue; }
		const std::vector<Instance> list = instances(*model);
		CHECK(list.size() == 1);
		if (list.empty()) { continue; }
		CHECK(near_matrix(list[0].world, luxel::math::Matrix4x4::rotateX(-1.5707963f)));
		// El cubo colocado sigue siendo de volumen 1 y mirando hacia fuera.
		luxel::MeshData placed = model->meshes[list[0].mesh].primitives.at(0).mesh;
		for (luxel::Vertex3D& v : placed.vertices) {
			const luxel::math::Vector3f p = list[0].world * luxel::math::Vector3f(v.position[0], v.position[1], v.position[2]);
			v.position[0] = p.x; v.position[1] = p.y; v.position[2] = p.z;
		}
		CHECK(near(signed_volume(placed), 1.0, 1e-5));
	}

	for (const char* file : { "Duck/Duck.glb", "OrientationTest/OrientationTest.glb", "AlphaBlendModeTest/AlphaBlendModeTest.glb", "BoxTextured/BoxTextured.glb" })
	{
		const std::optional<Model> model = load_asset_model(file);
		if (!model) { continue; }
		const std::vector<Instance> list = instances(*model);
		bool no_mirror = true;
		for (const Instance& i : list) { if (!(determinant3(i.world) > 0)) { no_mirror = false; } }
		std::cout << "  " << file << ": " << model->nodes.size() << " nodos, " << list.size() << " instancias\n";
		CHECK(!list.empty());
		CHECK(no_mirror);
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
	run("[8] primitivas", test_primitives);
	run("[9] normales planas", test_flat_normals);
	run("[10] errores de las mallas", test_mesh_errors);
	run("[11] mallas de Khronos", test_khronos_meshes);
	run("[12] materiales", test_materials);
	run("[12b] minFilter", test_min_filters);
	run("[13] errores de los materiales", test_material_errors);
	run("[14] materiales de Khronos", test_khronos_materials);
	run("[15] cuaterniones", test_quaternions);
	run("[16] nodos", test_nodes);
	run("[17] errores de los nodos", test_node_errors);
	run("[18] nodos de Khronos", test_khronos_nodes);

	if (g_failures == 0) {
		std::cout << "TODO OK\n";
		return 0;
	}
	std::cout << g_failures << " FALLOS\n";
	return 1;
}
