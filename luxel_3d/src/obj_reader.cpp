#include "obj_reader.h"
#include <luxel/obj.h>

#include <charconv>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>

// Paso 1 del lector de OBJ (M1): texto -> ObjData en crudo. Ver obj_reader.h.

namespace luxel::detail
{
	void obj_error(size_t line, std::string_view message)
	{
		throw std::runtime_error("obj línea " + std::to_string(line) + ": " + std::string(message));
	}

	namespace
	{
		bool is_space(char c) { return c == ' ' || c == '\t'; }

		// Recorre las palabras de una línea (separadas por espacios o
		// tabuladores) una a una, sin copiar nada: cada palabra es un trozo
		// del texto original.
		class Words
		{
		public:
			explicit Words(std::string_view line) : m_rest(line) {}

			// La siguiente palabra, o vacía si ya no quedan.
			std::string_view next()
			{
				size_t start = 0;
				while (start < m_rest.size() && is_space(m_rest[start])) { ++start; }
				size_t end = start;
				while (end < m_rest.size() && !is_space(m_rest[end])) { ++end; }
				const std::string_view word = m_rest.substr(start, end - start);
				m_rest.remove_prefix(end);
				return word;
			}

		private:
			std::string_view m_rest;
		};

		// Número decimal con from_chars. NO strtof/atof/stof: esas dependen
		// del "locale" de C, y en un sistema configurado en español podrían
		// esperar "1,5" y leer "1.5" como 1. from_chars siempre usa el punto.
		//
		// Además, la palabra entera tiene que ser el número: "1.5x" no vale
		// (from_chars se pararía en la x sin quejarse; hay que mirar dónde se
		// paró). Acepta un '+' delante (from_chars no) y rechaza inf y nan.
		float parse_float(std::string_view word, size_t line, std::string_view what)
		{
			std::string_view digits = word;
			if (!digits.empty() && digits.front() == '+') { digits.remove_prefix(1); }

			float value = 0.0f;
			const char* first = digits.data();
			const char* last = digits.data() + digits.size();
			const auto [end, error] = std::from_chars(first, last, value);
			if (digits.empty() || error != std::errc{} || end != last || !std::isfinite(value)) {
				obj_error(line, std::string(what) + ": \"" + std::string(word) + "\" no es un número");
			}
			return value;
		}

		// Lee entre min y max números de la línea. Si hay menos de max, el
		// resto de "out" se queda como esté (el valor por defecto de quien
		// llama). Lo que pase de max se ignora (p. ej. el color tras "v x y z").
		template <size_t N>
		void parse_floats(Words& words, size_t line, std::string_view keyword, size_t min, std::array<float, N>& out)
		{
			size_t count = 0;
			for (std::string_view word = words.next(); !word.empty() && count < N; word = words.next()) {
				out[count++] = parse_float(word, line, keyword);
			}
			if (count < min) {
				obj_error(line, "'" + std::string(keyword) + "' necesita al menos " + std::to_string(min) +
				                    " números y tiene " + std::to_string(count));
			}
		}

		// Un índice de una esquina ("7", "-1"...). Vacío = no viene (0).
		int32_t parse_index(std::string_view part, size_t line, std::string_view corner)
		{
			if (part.empty()) { return 0; }

			int32_t value = 0;
			const char* last = part.data() + part.size();
			const auto [end, error] = std::from_chars(part.data(), last, value);
			if (error == std::errc::result_out_of_range) {
				obj_error(line, "índice demasiado grande en la esquina \"" + std::string(corner) + "\"");
			}
			if (error != std::errc{} || end != last) {
				obj_error(line, "esquina \"" + std::string(corner) + "\" mal escrita");
			}
			if (value == 0) {
				obj_error(line, "índice 0 en la esquina \"" + std::string(corner) + "\" (en OBJ empiezan en 1)");
			}
			return value;
		}

		// "p", "p/t", "p//n" o "p/t/n".
		ObjCorner parse_corner(std::string_view corner, size_t line)
		{
			std::string_view parts[3];
			size_t count = 0;
			std::string_view rest = corner;
			while (true) {
				const size_t slash = rest.find('/');
				if (count == 3) {
					obj_error(line, "esquina \"" + std::string(corner) + "\" con más de 3 partes");
				}
				parts[count++] = rest.substr(0, slash);
				if (slash == std::string_view::npos) { break; }
				rest.remove_prefix(slash + 1);
			}
			if (parts[0].empty()) {
				obj_error(line, "esquina \"" + std::string(corner) + "\" sin posición");
			}

			ObjCorner result;
			result.position = parse_index(parts[0], line, corner);
			result.uv = parse_index(parts[1], line, corner);
			result.normal = parse_index(parts[2], line, corner);
			return result;
		}

		bool is_ignored(std::string_view keyword)
		{
			// o/g: objetos y grupos; s: grupos de suavizado; mtllib: el fichero
			// .mtl (lo lee la aplicación, si quiere); l/p: líneas y puntos
			// sueltos; vp: parámetros de curvas. Ninguno cambia los triángulos.
			// (usemtl sí se lee desde el M5a: decide la parte de cada cara.)
			constexpr std::string_view ignored[] = { "o", "g", "s", "mtllib", "l", "p", "vp" };
			for (const std::string_view k : ignored) {
				if (keyword == k) { return true; }
			}
			return false;
		}

		uint32_t count_u32(size_t size, size_t line)
		{
			if (size > std::numeric_limits<uint32_t>::max()) { obj_error(line, "demasiados elementos"); }
			return static_cast<uint32_t>(size);
		}

		// Lo que queda de la línea sin los espacios de los lados: el nombre de
		// "usemtl" (por si lleva espacios, aunque Blender los cambia por '_').
		std::string_view trim(std::string_view s)
		{
			while (!s.empty() && is_space(s.front())) { s.remove_prefix(1); }
			while (!s.empty() && is_space(s.back())) { s.remove_suffix(1); }
			return s;
		}

		// El número del material con ese nombre; si es nuevo, se añade al final
		// (así quedan en el orden en que los usa la primera cara).
		uint32_t find_or_add_material(ObjData& obj, std::string_view name, size_t line)
		{
			for (size_t i = 0; i < obj.materials.size(); ++i) {
				if (obj.materials[i] == name) { return static_cast<uint32_t>(i); }
			}
			obj.materials.emplace_back(name);
			return count_u32(obj.materials.size() - 1, line);
		}
	}

	ObjData read_obj(std::string_view text)
	{
		ObjData obj;
		size_t line_number = 0;

		// El material de las caras que vengan: el nombre del último "usemtl"
		// ("" antes del primero) y su número en obj.materials. El número se
		// busca con la primera cara que lo use, no en el "usemtl": así un
		// "usemtl" sin caras detrás no deja un material vacío en la lista.
		std::string_view material_name;
		std::optional<uint32_t> material_index;

		while (!text.empty())
		{
			// Una línea: hasta el '\n' (que no se incluye) y sin el '\r' de
			// los ficheros con fin de línea de Windows.
			const size_t newline = text.find('\n');
			std::string_view line = text.substr(0, newline);
			text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
			++line_number;

			if (!line.empty() && line.back() == '\r') { line.remove_suffix(1); }
			if (const size_t hash = line.find('#'); hash != std::string_view::npos) {
				line = line.substr(0, hash); // el comentario llega hasta el final de la línea
			}

			Words words(line);
			const std::string_view keyword = words.next();
			if (keyword.empty()) { continue; } // línea vacía o solo comentario

			if (keyword == "v")
			{
				std::array<float, 3> p{};
				parse_floats(words, line_number, keyword, 3, p);
				obj.positions.push_back(p);
			}
			else if (keyword == "vt")
			{
				std::array<float, 2> uv{}; // sin v -> 0
				parse_floats(words, line_number, keyword, 1, uv);
				obj.uvs.push_back(uv);
			}
			else if (keyword == "vn")
			{
				std::array<float, 3> n{};
				parse_floats(words, line_number, keyword, 3, n);
				obj.normals.push_back(n);
			}
			else if (keyword == "f")
			{
				if (!material_index) {
					material_index = find_or_add_material(obj, material_name, line_number);
				}

				ObjFace face;
				face.line = line_number;
				face.material = *material_index;
				face.first_corner = count_u32(obj.corners.size(), line_number);
				face.position_count = count_u32(obj.positions.size(), line_number);
				face.uv_count = count_u32(obj.uvs.size(), line_number);
				face.normal_count = count_u32(obj.normals.size(), line_number);

				for (std::string_view word = words.next(); !word.empty(); word = words.next()) {
					obj.corners.push_back(parse_corner(word, line_number));
				}
				face.corner_count = count_u32(obj.corners.size(), line_number) - face.first_corner;
				if (face.corner_count < 3) {
					obj_error(line_number, "cara con " + std::to_string(face.corner_count) +
					                           " esquinas (hacen falta al menos 3)");
				}
				obj.faces.push_back(face);
			}
			else if (keyword == "usemtl")
			{
				// El nombre es el resto de la línea tras la palabra clave (ya sin
				// el comentario). keyword es un trozo de line: su final dice dónde.
				const size_t after_keyword = static_cast<size_t>(keyword.data() - line.data()) + keyword.size();
				const std::string_view name = trim(line.substr(after_keyword));
				if (name.empty()) { obj_error(line_number, "'usemtl' sin nombre de material"); }
				material_name = name;
				material_index.reset();
			}
			else if (!is_ignored(keyword))
			{
				obj_error(line_number, "palabra clave desconocida \"" + std::string(keyword) + "\"");
			}
		}

		return obj;
	}
}

namespace luxel
{
	MeshData parse_obj(std::string_view text)
	{
		const auto obj = detail::read_obj(text);
		return detail::build_obj_mesh(obj, obj.faces);
	}
}
