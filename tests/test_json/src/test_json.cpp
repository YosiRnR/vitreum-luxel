// Pruebas de luxel_json (hito J), sin GPU ni ficheros: el JSON va escrito aquí.
// Un caso por apartado de la revisión del parser:
//    1. literales, arrays y objetos bien escritos
//    2. errores de sintaxis con su línea y columna (comas sobrantes incluidas)
//    3. números: gramática, -0, fuera de rango, enteros grandes, sin locale
//    4. escapes simples (\" \\ \/ \b \f \n \r \t)
//    5. caracteres de control sin escapar y cadenas sin cerrar
//    6. \uXXXX a UTF-8, con pares sustitutos UTF-16
//    7. UTF-8 sin escapar (pasa tal cual)
//    8. claves repetidas = error en la línea de la segunda
//    9. BOM al principio (se salta) y en medio (error)
//   10. una escena del editor de niveles (formato luxel-scene)
//   11. posiciones exactas (offset, línea y columna) y bytes no ASCII fuera de
//       las cadenas (std::isdigit con un char negativo abortaba en Debug)
//   12. accesores (as_object, as_array, as_number, as_bool, as_string, as_int<T>)
//   13. anidamiento profundo: error, no desbordar la pila (el último: si la pila
//       se desborda, el programa muere ahí y los demás ya se han visto)
//
// Los JSON van en literales crudos R"(...)": dentro, \u y \n son texto tal cual
// (lo que verá el parser), no escapes de C++.

#include <luxel/json/json.h>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <limits>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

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

	#define CHECK(cond) check((cond), #cond, __LINE__)

	using luxel::json::Value;
	using luxel::json::Array;
	using luxel::json::Object;
	using luxel::json::ParseResult;

	// Toda llamada a parse pasa por aquí: el resultado tiene que traer valor O
	// error, nunca los dos ni ninguno, y el error siempre con mensaje.
	ParseResult parse(std::string_view text)
	{
		ParseResult r = luxel::json::parse(text);
		CHECK(r.value.has_value() != r.error.has_value());
		if (r.error) CHECK(!r.error->message.empty());
		return r;
	}

	bool ok(std::string_view text) { return static_cast<bool>(parse(text)); }

	// true si falla en esa línea (y en esa columna, si se pide).
	bool fails_at(std::string_view text, size_t line, size_t column = 0)
	{
		const ParseResult r = parse(text);
		if (r || !r.error) return false;
		if (r.error->line != line) return false;
		return column == 0 || r.error->column == column;
	}

	// El número que hay en la raíz, o nullopt si no es un número o falla.
	std::optional<double> number(std::string_view text)
	{
		const ParseResult r = parse(text);
		return r ? r.value->as_number() : std::nullopt;
	}

	// La cadena que hay en la raíz, o nullopt.
	std::optional<std::string> string(std::string_view text)
	{
		const ParseResult r = parse(text);
		if (!r || !r.value->is_string()) return std::nullopt;
		return std::string(*r.value->as_string());
	}
}

// 1. Literales, arrays y objetos bien escritos.
static void test_valid()
{
	std::cout << "1. Literales, arrays y objetos\n";
	CHECK(ok("null") && parse("null").value->is_null());
	CHECK(ok("true") && parse("true").value->as_bool() == true);
	CHECK(ok("false") && parse("false").value->as_bool() == false);
	CHECK(ok("[]") && parse("[]").value->as_array()->empty());
	CHECK(ok("{}") && parse("{}").value->as_object()->empty());
	CHECK(ok(" \t\r\n [ 1 , 2 ] \r\n"));   // espacios por todas partes

	const ParseResult r = parse(R"({"a": [1, {"b": null}, "x"], "c": {}})");
	CHECK(static_cast<bool>(r));   // operator bool es explicit
	if (!r) return;
	const Value* a = r.value->find("a");
	CHECK(a && a->is_array() && a->as_array()->size() == 3);
	if (a && a->is_array()) {
		const Array& arr = *a->as_array();
		CHECK(arr[0].as_number() == 1.0);
		CHECK(arr[1].find("b") && arr[1].find("b")->is_null());
		CHECK(arr[2].as_string() == "x");
	}
	CHECK(r.value->find("c") && r.value->find("c")->is_object());
	CHECK(r.value->find("no-existe") == nullptr);
	// El orden de las claves se conserva (Object es un vector).
	const Object* obj = r.value->as_object();
	CHECK(obj && obj->size() == 2 && (*obj)[0].first == "a" && (*obj)[1].first == "c");
}

// 2. Errores de sintaxis, con línea y columna.
static void test_syntax_errors()
{
	std::cout << "2. Errores de sintaxis\n";
	CHECK(!ok(""));
	CHECK(!ok("   "));
	CHECK(!ok("nul"));
	CHECK(!ok("tru"));
	CHECK(!ok("truex"));
	CHECK(!ok("[1 2]"));
	CHECK(!ok(R"({"a" 1})"));        // falta ':'
	CHECK(!ok(R"({a: 1})"));         // clave sin comillas
	CHECK(!ok("[1, 2"));             // sin cerrar
	CHECK(!ok("{} {}"));             // dos raíces
	CHECK(!ok("[1,]"));              // coma sobrante
	CHECK(!ok(R"({"a": 1,})"));
	CHECK(!ok("[,1]"));
	CHECK(!ok("// comentario\n1"));  // JSON no tiene comentarios

	// La coma sobrante se señala en el '}' de la línea 3, columna 1.
	CHECK(fails_at("{\n  \"a\": 1,\n}", 3, 1));
	// Lo que sobra tras la raíz: línea 2, columna 3.
	CHECK(fails_at("[1]\n  x", 2, 3));
	// Un token raro a mitad de línea.
	CHECK(fails_at("[1, @]", 1, 5));
}

// 3. Números.
static void test_numbers()
{
	std::cout << "3. Numeros\n";
	CHECK(number("0") == 0.0);
	CHECK(number("-12") == -12.0);
	CHECK(number("3.25") == 3.25);
	CHECK(number("1e3") == 1000.0);
	CHECK(number("1E+3") == 1000.0);
	CHECK(number("25e-2") == 0.25);
	CHECK(number("-0.5e1") == -5.0);

	// Lo que la gramática de JSON no admite.
	for (const char* bad : { "01", "-01", "1.", ".5", "+1", "-", "1e", "1e+", "0x10",
	                         "NaN", "Infinity", "-Infinity", "1.5.2", "--1" })
		if (ok(bad)) {
			++g_failures;
			std::cout << "  FALLO: se acepta el numero " << bad << "\n";
		}

	// -0 existe y conserva el signo.
	const std::optional<double> minus_zero = number("-0");
	CHECK(minus_zero == 0.0 && std::signbit(*minus_zero));

	// Fuera del rango de double: error, no infinito.
	CHECK(!ok("1e400"));
	CHECK(!ok("-1e400"));

	// 2^53 es exacto; 2^53 + 1 no cabe en double (se lee como 2^53, sin error).
	CHECK(number("9007199254740992") == 9007199254740992.0);
	CHECK(number("9007199254740993") == 9007199254740992.0);

	// Con un locale que usa coma decimal, el punto sigue siendo el punto.
	if (std::setlocale(LC_ALL, "es-ES")) {
		CHECK(number("1.5") == 1.5);
		std::setlocale(LC_ALL, "C");
	}
}

// 4. Escapes simples.
static void test_simple_escapes()
{
	std::cout << "4. Escapes simples\n";
	CHECK(string(R"("")") == "");
	CHECK(string(R"("hola")") == "hola");
	CHECK(string(R"("a\"b")") == "a\"b");
	CHECK(string(R"("a\\b")") == "a\\b");
	CHECK(string(R"("a\/b")") == "a/b");
	CHECK(string(R"("\b\f\n\r\t")") == "\b\f\n\r\t");
	CHECK(!ok(R"("\x")"));
	CHECK(!ok(R"("\a")"));
	CHECK(!ok(R"("\")"));            // la barra se come la comilla: sin cerrar
}

// 5. Caracteres de control sin escapar y cadenas sin cerrar.
static void test_control_and_unclosed()
{
	std::cout << "5. Controles y cadenas sin cerrar\n";
	CHECK(!ok("\"a\nb\""));          // salto de línea real dentro de la cadena
	CHECK(!ok("\"a\tb\""));          // tabulador real
	CHECK(!ok(std::string_view("\"a\0b\"", 5)));   // byte 0 real
	CHECK(ok("\"a\x7F" "b\""));     // 0x7F (DEL) sí está permitido

	// Comilla olvidada: el error sale en la línea 1 (donde acaba la línea), no
	// al final del fichero.
	CHECK(fails_at("[\"abc,\n 1,\n 2]", 1));
	CHECK(!ok(R"("sin cerrar)"));
}

// 6. \uXXXX y pares sustitutos.
static void test_unicode_escapes()
{
	std::cout << "6. \\uXXXX\n";
	CHECK(string(R"("\u0041")") == "A");                    // 1 byte
	CHECK(string(R"("\u00e1")") == "\xC3\xA1");             // á, 2 bytes
	CHECK(string(R"("\u00E1")") == "\xC3\xA1");             // mayúsculas igual
	CHECK(string(R"("\u20AC")") == "\xE2\x82\xAC");         // €, 3 bytes
	CHECK(string(R"("\uFFFF")") == "\xEF\xBF\xBF");
	CHECK(string(R"("\uD83D\uDE00")") == "\xF0\x9F\x98\x80"); // 😀, par -> 4 bytes
	CHECK(string(R"("\uDBFF\uDFFF")") == "\xF4\x8F\xBF\xBF"); // U+10FFFF, el último
	CHECK(string(R"("x\u00f1y")") == "x\xC3\xB1y");          // ñ entre letras

	const std::optional<std::string> nul = string(R"("\u0000")");
	CHECK(nul && nul->size() == 1 && (*nul)[0] == '\0');

	CHECK(!ok(R"("\u12")"));            // menos de 4 cifras
	CHECK(!ok(R"("\u12G4")"));          // no hexadecimal
	CHECK(!ok(R"("\uD83D")"));          // mitad alta sola
	CHECK(!ok(R"("\uD83Dx")"));         // mitad alta + otra cosa
	CHECK(!ok(R"("\uD83D\u0041")"));    // mitad alta + algo que no es mitad baja
	CHECK(!ok(R"("\uDE00")"));          // mitad baja sola
}

// 7. UTF-8 sin escapar: pasa tal cual.
static void test_raw_utf8()
{
	std::cout << "7. UTF-8 sin escapar\n";
	CHECK(string("\"\xC3\x81rbol \xF0\x9F\x8C\xB3\"") == "\xC3\x81rbol \xF0\x9F\x8C\xB3");  // "Árbol 🌳"
	const ParseResult r = parse("{\"ni\xC3\xB1o\": 1}");   // clave con ñ
	CHECK(r && r.value->find("ni\xC3\xB1o") != nullptr);
}

// 8. Claves repetidas.
static void test_duplicate_keys()
{
	std::cout << "8. Claves repetidas\n";
	CHECK(fails_at("{\n  \"x\": 1,\n  \"x\": 2\n}", 3));
	CHECK(!ok(R"({"a": {"b": 1, "b": 1}})"));   // también dentro
	CHECK(ok(R"({"a": {"b": 1}, "b": {"a": 2}})"));   // misma clave en objetos distintos
}

// 9. BOM.
static void test_bom()
{
	std::cout << "9. BOM\n";
	CHECK(ok("\xEF\xBB\xBF{}"));
	CHECK(ok("\xEF\xBB\xBF  [1]"));
	CHECK(!ok("[\xEF\xBB\xBF" "1]"));   // solo vale al principio
	CHECK(!ok("\xEF\xBB\xBF"));         // un BOM solo no es un documento
}

// 10. Una escena como las que guarda tools/level_editor (ver su README).
static void test_scene()
{
	std::cout << "10. Escena del editor de niveles\n";
	const char* text = R"({
  "format": "luxel-scene",
  "version": 1,
  "assets_root": "assets",
  "rotation_order": "YXZ",
  "objects": [
    { "name": "MapleTree_1", "model": "Quaternius Ultimate Stylized Nature Pack/OBJ/MapleTree_1.obj",
      "position": [-0.5, 0, -5], "rotation": [0, 1.5708, 0], "scale": [1, 1, 1] },
    { "name": "Rock_2", "model": "Quaternius Ultimate Stylized Nature Pack/OBJ/Rock_2.obj",
      "position": [3, 0, 1.25], "rotation": [0, -0.7854, 0], "scale": [0.5, 0.5, 0.5] }
  ]
})";
	const ParseResult r = parse(text);
	CHECK(static_cast<bool>(r));   // operator bool es explicit
	if (!r) return;
	const Value& scene = *r.value;
	CHECK(scene.find("format") && scene.find("format")->as_string() == "luxel-scene");
	CHECK(scene.find("version") && scene.find("version")->as_int<int>() == 1);

	const Value* objects = scene.find("objects");
	CHECK(objects && objects->is_array());
	if (!objects || !objects->is_array()) return;
	const Array& list = *objects->as_array();
	CHECK(list.size() == 2);
	if (list.size() != 2) return;

	const Value& rock = list[1];
	CHECK(rock.find("name") && rock.find("name")->as_string() == "Rock_2");
	const Value* position = rock.find("position");
	CHECK(position && position->is_array() && position->as_array()->size() == 3);
	if (position && position->is_array() && position->as_array()->size() == 3) {
		const Array& p = *position->as_array();
		CHECK(p[0].as_number() == 3.0 && p[1].as_number() == 0.0 && p[2].as_number() == 1.25);
	}
	const Value* rotation = rock.find("rotation");
	CHECK(rotation && rotation->as_array() && std::abs((*rotation->as_array())[1].as_number().value_or(0) + 0.7854) < 1e-12);
}

// 11. Posiciones exactas: el error apunta al byte culpable, y offset, línea y
// columna dicen lo mismo. Y un byte no ASCII fuera de una cadena es un error
// normal (con std::isdigit y un char negativo, el CRT de Debug abortaba).
static bool error_is(std::string_view text, size_t offset, size_t line, size_t column)
{
	const ParseResult r = parse(text);
	return !r && r.error && r.error->offset == offset && r.error->line == line && r.error->column == column;
}

static void test_error_positions()
{
	std::cout << "11. Posiciones exactas\n";
	CHECK(error_is("[\"abc,\n 1]", 6, 1, 7));                 // el salto de línea real
	CHECK(error_is("[\"ab\tc\"]", 4, 1, 5));                   // el tabulador real
	CHECK(error_is("{\"x\": 1,\n  \"x\": 2}", 11, 2, 3));      // la comilla de la segunda clave
	CHECK(error_is("[1, 1e999]", 4, 1, 5));                    // el principio del número
	CHECK(error_is("[\xC3\xA1]", 1, 1, 2));                    // "[á]": token inesperado
	CHECK(!ok("{\xC3\x81rbol: 1}"));                            // clave sin comillas con tilde
	CHECK(!ok("\xF0\x9F\x8C\xB3"));                            // un emoji suelto como raíz
}

// ¿Existe as_int<T>? (requires con T de plantilla: si no existe, da false en
// vez de un error de compilación).
template <class T>
concept has_as_int = requires(const Value& v) { v.template as_int<T>(); };

// 12. La API de consulta: cada as_* solo responde a su tipo, y se distingue "vale
// 0 / false / vacío" de "no está o es de otro tipo". as_int<T> solo si el número
// es entero y cabe en T (ojo con los límites que double no representa exactos).
static void test_accessors()
{
	std::cout << "12. Accesores\n";
	const ParseResult r = parse(R"([null, true, 1.5, "s", [], {}])");
	CHECK(static_cast<bool>(r));
	if (!r) return;
	const Array& all = *r.value->as_array();

	// Cada uno responde solo a su tipo.
	for (size_t i = 0; i < all.size(); ++i) {
		CHECK((all[i].as_bool().has_value()) == (i == 1));
		CHECK((all[i].as_number().has_value()) == (i == 2));
		CHECK((all[i].as_string().has_value()) == (i == 3));
		CHECK((all[i].as_array() != nullptr) == (i == 4));
		CHECK((all[i].as_object() != nullptr) == (i == 5));
	}

	// "Vale 0 / false / vacío" no es lo mismo que "no hay".
	const ParseResult zeros = parse(R"({"n": 0, "b": false, "s": ""})");
	CHECK(static_cast<bool>(zeros));
	if (!zeros) return;
	const Value& z = *zeros.value;
	CHECK(z.find("n")->as_number() == 0.0);
	CHECK(z.find("b")->as_bool() == false);
	CHECK(z.find("s")->as_string() == "");
	CHECK(z.find("n")->as_bool() == std::nullopt);   // un 0 no es false
	CHECK(z.find("b")->as_number().value_or(7.0) == 7.0);
	CHECK(z.find("s")->as_number() == std::nullopt);

	// as_string apunta dentro del Value (no copia).
	const Value& text = all[3];
	CHECK(text.as_string()->data() == std::get<std::string>(text.data).data());

	// find solo en objetos.
	CHECK(all[4].find("x") == nullptr);   // array
	CHECK(all[2].find("x") == nullptr);   // número

	// Todo noexcept: se puede usar en cualquier parte sin miedo a una excepción.
	static_assert(noexcept(text.as_object()) && noexcept(text.as_array()));
	static_assert(noexcept(text.as_number()) && noexcept(text.as_bool()) && noexcept(text.as_string()));
	static_assert(noexcept(text.as_int<int>()));
	static_assert(has_as_int<int> && has_as_int<uint64_t> && !has_as_int<bool>);   // bool: as_bool()

	// as_int: el número de la raíz como T.
	auto as_int32 = [](std::string_view t) { const ParseResult p = parse(t); return p ? p.value->as_int<int32_t>() : std::nullopt; };
	auto as_uint32 = [](std::string_view t) { const ParseResult p = parse(t); return p ? p.value->as_int<uint32_t>() : std::nullopt; };
	auto as_uint8 = [](std::string_view t) { const ParseResult p = parse(t); return p ? p.value->as_int<uint8_t>() : std::nullopt; };
	auto as_int64 = [](std::string_view t) { const ParseResult p = parse(t); return p ? p.value->as_int<int64_t>() : std::nullopt; };
	auto as_uint64 = [](std::string_view t) { const ParseResult p = parse(t); return p ? p.value->as_int<uint64_t>() : std::nullopt; };

	CHECK(as_int32("3") == 3);
	CHECK(as_int32("3.0") == 3);           // entero aunque venga con punto
	CHECK(as_int32("1e3") == 1000);        // o con exponente
	CHECK(as_int32("-0") == 0);
	CHECK(as_int32("-1") == -1);
	CHECK(as_int32("3.5") == std::nullopt);
	CHECK(as_int32("\"3\"") == std::nullopt);   // una cadena no es un número
	CHECK(as_int32("true") == std::nullopt);
	CHECK(as_uint32("-1") == std::nullopt);     // negativo en un tipo sin signo
	CHECK(as_uint32("-0") == 0u);
	CHECK(as_uint8("255") == 255);
	CHECK(as_uint8("256") == std::nullopt);
	CHECK(as_uint8("300") == std::nullopt);

	// Bordes de int32 (exactos en double).
	CHECK(as_int32("2147483647") == 2147483647);
	CHECK(as_int32("2147483648") == std::nullopt);
	CHECK(as_int32("-2147483648") == std::numeric_limits<int32_t>::min());
	CHECK(as_int32("-2147483649") == std::nullopt);
	CHECK(as_uint32("4294967295") == 4294967295u);
	CHECK(as_uint32("4294967296") == std::nullopt);

	// Bordes de 64 bits: 2^63 - 1 se lee como 2^63 (double no tiene nada en
	// medio), que NO cabe en int64; -2^63 sí es exacto y cabe.
	CHECK(as_int64("9223372036854775807") == std::nullopt);
	CHECK(as_int64("9223372036854775808") == std::nullopt);
	CHECK(as_int64("9223372036854774784") == 9223372036854774784LL);   // el double más alto bajo 2^63
	CHECK(as_int64("-9223372036854775808") == std::numeric_limits<int64_t>::min());
	CHECK(as_int64("-9223372036854777856") == std::nullopt);           // el siguiente por debajo
	CHECK(as_int64("1e300") == std::nullopt);
	CHECK(as_uint64("18446744073709551615") == std::nullopt);          // se lee como 2^64
	CHECK(as_uint64("18446744073709549568") == 18446744073709549568ULL); // el más alto bajo 2^64
	CHECK(as_uint64("-1") == std::nullopt);

	// Un Value hecho a mano puede traer infinito o NaN (el parser nunca los da).
	Value inf;
	inf.data = std::numeric_limits<double>::infinity();
	CHECK(inf.as_int<int64_t>() == std::nullopt);
	Value nan;
	nan.data = std::numeric_limits<double>::quiet_NaN();
	CHECK(nan.as_int<int32_t>() == std::nullopt);
	CHECK(nan.as_int<uint64_t>() == std::nullopt);
}

// 13. Anidamiento: lo razonable se lee; lo absurdo es un error, no un cuelgue.
static void test_depth()
{
	std::cout << "13. Anidamiento profundo (si el programa muere aqui, falta el limite)\n";
	CHECK(ok(std::string(100, '[') + std::string(100, ']')));
	CHECK(ok(std::string(50, '[') + "{\"a\":" + std::string(50, '[') + std::string(50, ']') + "}" + std::string(50, ']')));
	CHECK(!ok(std::string(100'000, '[') + std::string(100'000, ']')));
	CHECK(!ok(std::string(100'000, '[')));   // y sin cerrar
	std::string objects;
	for (int i = 0; i < 100'000; ++i) objects += "{\"a\":";
	CHECK(!ok(objects));
}

// Cada caso por separado: si uno lanza una excepción que no esperaba, cuenta como
// fallo y siguen los demás.
static void run(void (*test)())
{
	try {
		test();
	}
	catch (const std::exception& e) {
		++g_failures;
		std::cout << "  FALLO: excepcion inesperada: " << e.what() << "\n";
	}
}

int main()
{
	std::cout << std::unitbuf;   // sin búfer: si algo se cae, se ve hasta dónde llegó
	run(test_valid);
	run(test_syntax_errors);
	run(test_numbers);
	run(test_simple_escapes);
	run(test_control_and_unclosed);
	run(test_unicode_escapes);
	run(test_raw_utf8);
	run(test_duplicate_keys);
	run(test_bom);
	run(test_scene);
	run(test_error_positions);
	run(test_accessors);
	run(test_depth);

	std::cout << (g_failures == 0 ? "\nTODO OK\n" : "\nHAY FALLOS\n");
	return g_failures == 0 ? 0 : 1;
}
