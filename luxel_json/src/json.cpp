#include <luxel/json/json.h>
#include <charconv>
#include <cstdint>
#include <algorithm>

namespace luxel::json
{
	namespace
	{
		// Sin std::isdigit: depende del locale y un char negativo (cualquier byte de
		// UTF-8 no ASCII) es comportamiento indefinido; en Debug, el CRT aborta.
		constexpr bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }

		class Parser
		{
			struct DepthGuard
			{
				explicit DepthGuard(int& depth) : depth(depth) { ++depth; }
				~DepthGuard() { --depth; }
				DepthGuard(const DepthGuard&) = delete;
				DepthGuard& operator=(const DepthGuard&) = delete;
				int& depth;
			};

			int m_depth{ 0 };   // para limitar la recursión y evitar cuelgues con JSON absurdo

			constexpr static int k_max_depth = 128;   // máximo anidamiento de arrays/objetos

		public:
			explicit Parser(std::string_view src) noexcept
				: m_src(src)
			{
			}

			ParseResult run()
			{
				// Saltar BOM UTF-8 si está presente
				if (m_src.size() >= 3 &&
					static_cast<unsigned char>(m_src[0]) == 0xEF &&
					static_cast<unsigned char>(m_src[1]) == 0xBB &&
					static_cast<unsigned char>(m_src[2]) == 0xBF)
				{
					m_pos = 3;
				}

				// Saltar espacios en blanco iniciales
				skip_ws();
				auto val = parse_value(); // Intentar parsear el valor raíz
				if (!val) return { std::nullopt, m_error };

				skip_ws();
				if (m_pos != m_src.size())
				{
					fail("Caracteres inesperados tras el valor raiz");
					return { std::nullopt, m_error };
				}
				return { std::move(val), std::nullopt };
			}

		private:
			std::string_view m_src;
			size_t  m_pos{ 0 };
			size_t m_line{ 1 };
			size_t  m_col{ 1 };
			ParseError m_error{};

			[[nodiscard]] bool eof()  const noexcept { return m_pos >= m_src.size(); }
			[[nodiscard]] char peek() const noexcept { return eof() ? '\0' : m_src[m_pos]; }

			char advance() noexcept
			{
				const char c = m_src[m_pos++];
				if (c == '\n')
				{
					++m_line;
					m_col = 1;
				}
				else {
					++m_col;
				}
				return c;
			}

			void skip_ws() noexcept
			{
				while (!eof())
				{
					const char c = peek();
					if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
						advance();
					}
					else break;
				}
			}

			// Solo se guarda el PRIMER error: los que vienen después son consecuencia suya.
			void fail_at(size_t pos, size_t line, size_t col, std::string msg)
			{
				if (m_error.message.empty()) {
					m_error = ParseError{ std::move(msg), pos, line, col };
				}
			}

			// El error en la posición actual.
			void fail(std::string msg)
			{
				fail_at(m_pos, m_line, m_col, std::move(msg));
			}

			std::optional<Value> parse_value()
			{
				skip_ws();
				if (eof())
				{
					fail("Fin de entrada inesperado");
					return std::nullopt;
				}

				switch (peek())
				{
				case '{': return parse_object();
				case '[': return parse_array();
				case '"':
				{
					auto s = parse_raw_string();
					if (!s) return std::nullopt;
					return Value{ std::move(*s) };
				}
				case 't':
				case 'f': return parse_bool();
				case 'n': return parse_null();
				default:
					if (peek() == '-' || is_digit(peek())) {
						return parse_number();
					}
					fail("Token inesperado");
					return std::nullopt;
				}
			}

			std::optional<Value> parse_number()
			{
				size_t start_pos = m_pos;
				const size_t start_line = m_line;
				const size_t start_col  = m_col;

				if (peek() == '-') advance();

				if (eof())
				{
					fail("Fin de entrada inesperado en número");
					return std::nullopt;
				}
				if (peek() == '0') {
					advance();
				}
				else if (is_digit(peek())) {
					while (!eof() && is_digit(peek())) advance();
				}
				else
				{
					fail("Se esperaba un dígito en número");
					return std::nullopt;
				}
				if (!eof() && peek() == '.')
				{
					advance();
					if (eof() || !is_digit(peek()))
					{
						fail("Se esperaba un dígito tras el punto decimal");
						return std::nullopt;
					}
					while (!eof() && is_digit(peek())) advance();
				}
				if (!eof() && (peek() == 'e' || peek() == 'E'))
				{
					advance();
					if (!eof() && (peek() == '+' || peek() == '-')) {
						advance();
					}
					if (eof() || !is_digit(peek()))
					{
						fail("Se esperaba un dígito en el exponente");
						return std::nullopt;
					}

					while (!eof() && is_digit(peek())) advance();
				}

				std::string_view num_str = m_src.substr(start_pos, m_pos - start_pos);
				double num_value;
				auto [ptr, ec] = std::from_chars(num_str.data(), num_str.data() + num_str.size(), num_value);

				if (ec != std::errc())
				{
					fail_at(start_pos, start_line, start_col, ec == std::errc::result_out_of_range ? "Número fuera de rango" : "Error al convertir número");
					return std::nullopt;
				}
				return Value{ num_value };
			}

			std::optional<uint16_t> parse_hex4()
			{
				uint16_t value = 0;
				for (int i = 0; i < 4; ++i)
				{
					if (eof())
					{
						fail("Fin de entrada inesperado en escape \\u");
						return std::nullopt;
					}
					char c = advance();
					uint16_t digit = 0;

					if (c >= '0' && c <= '9') {
						digit = static_cast<uint16_t>(c - '0');
					}
					else if (c >= 'A' && c <= 'F') {
						digit = static_cast<uint16_t>(c - 'A' + 10);
					}
					else if (c >= 'a' && c <= 'f') {
						digit = static_cast<uint16_t>(c - 'a' + 10);
					}
					else
					{
						fail("Caracter no hexadecimal en escape \\u");
						return std::nullopt;
					}

					value = static_cast<uint16_t>(value << 4) | digit;
				}
				return value;
			}

			std::optional<std::string> parse_raw_string()
			{
				if (peek() != '"')
				{
					fail("Se esperaba '\"' al inicio de la cadena");
					return std::nullopt;
				}
				advance(); // Saltar '"'

				std::string s;
				while (!eof() && peek() != '"')
				{
					if (static_cast<unsigned char>(peek()) <= 0x1F)
					{
						const char ctrl = peek();
						fail((ctrl == '\n' || ctrl == '\r')
							? "Salto de línea no permitido en cadena"
							: "Caracter de control no escapado no permitido en cadena");
						return std::nullopt;
					}

					const char c = advance();
					if (c == '\\')
					{
						if (eof()) {
							fail("Fin de entrada inesperado en cadena");
							return std::nullopt;
						}
						switch (advance())
						{
						case 'u':
						{
							std::optional<uint16_t> code = parse_hex4();
							if (!code) {
								return std::nullopt;
							}
							uint32_t codepoint = *code;

							// Manejar pares sustitutos UTF-16
							// Reservado para la mitad alta: 0xD800 a 0xDBFF
							// Reservado para la mitad baja: 0xDC00 a 0xDFFF
							if (*code >= 0xDC00 && *code <= 0xDFFF)
							{
								fail("Mitad baja de par sustituto sin mitad alta");
								return std::nullopt;
							}
							if (*code >= 0xD800 && *code <= 0xDBFF)
							{
								if (eof() || peek() != '\\') {
									fail("Mitad alta de par sustituto sin mitad baja");
									return std::nullopt;
								}
								advance(); // Saltar '\'

								if (eof() || peek() != 'u') {
									fail("Mitad alta de par sustituto sin mitad baja");
									return std::nullopt;
								}
								advance(); // Saltar 'u'

								std::optional<uint16_t> low = parse_hex4();
								if (!low) return std::nullopt;
								if (*low < 0xDC00 || *low > 0xDFFF)
								{
									fail("Mitad baja de par sustituto inválida");
									return std::nullopt;
								}
								codepoint = 0x10000u + ((static_cast<uint32_t>(*code - 0xD800) << 10) | static_cast<uint32_t>(*low - 0xDC00));
							}

							// Convertir codepoint a UTF-8
							if (codepoint <= 0x7F) {
								s += static_cast<char>(codepoint);
							}
							else if (codepoint <= 0x7FF) {
								s += static_cast<char>(0xC0 | ((codepoint >> 6) & 0x1F));
								s += static_cast<char>(0x80 | (codepoint & 0x3F));
							}
							else if (codepoint <= 0xFFFF) {
								s += static_cast<char>(0xE0 | ((codepoint >> 12) & 0x0F));
								s += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
								s += static_cast<char>(0x80 | (codepoint & 0x3F));
							}
							else if (codepoint <= 0x10FFFF) {
								s += static_cast<char>(0xF0 | ((codepoint >> 18) & 0x07));
								s += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
								s += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
								s += static_cast<char>(0x80 | (codepoint & 0x3F));
							}
							else
							{
								fail("Codepoint fuera del rango Unicode");
								return std::nullopt;
							}

							break;
						}
						case 'b': s += '\b'; break;
						case 'f': s += '\f'; break;
						case 'n': s += '\n'; break;
						case 'r': s += '\r'; break;
						case 't': s += '\t'; break;
						case '"': s += '"'; break;
						case '/': s += '/'; break;
						case '\\': s += '\\'; break;
						default:
							fail("Caracter de escape no reconocido");
							return std::nullopt;
						}
					}
					else {
						s += c;
					}
				}
				if (eof()) {
					fail("Fin de entrada inesperado en cadena");
					return std::nullopt;
				}
				advance(); // Saltar '"'
				return s;
			}

			std::optional<Value> parse_bool()
			{
				if (m_src.substr(m_pos, 4) == "true")
				{
					m_pos += 4;
					m_col += 4;
					return Value{ true };
				}
				else if (m_src.substr(m_pos, 5) == "false")
				{
					m_pos += 5;
					m_col += 5;
					return Value{ false };
				}
				fail("Se esperaba 'true' o 'false'");
				return std::nullopt;
			}

			std::optional<Value> parse_null()
			{
				if (m_src.substr(m_pos, 4) == "null")
				{
					m_pos += 4;
					m_col += 4;
					return Value{ nullptr };
				}
				fail("Se esperaba 'null'");
				return std::nullopt;
			}

			std::optional<Value> parse_array()
			{
				DepthGuard guard(m_depth);
				if (m_depth > k_max_depth)
				{
					fail("Anidamiento de array demasiado profundo");
					return std::nullopt;
				}

				advance(); // Saltar '['
				Array arr;
				skip_ws();
				if (!eof() && peek() == ']')
				{
					advance(); // Array vacío
					return Value{ std::move(arr) };
				}

				while (true)
				{
					auto val = parse_value();
					if (!val) return std::nullopt;
					arr.emplace_back(std::move(*val));

					skip_ws();
					if (eof())
					{
						fail("Fin de entrada inesperado en array");
						return std::nullopt;
					}
					if (peek() == ']')
					{
						advance(); // Fin del array
						break;
					}
					else if (peek() == ',')
					{
						advance(); // Siguiente elemento
						continue;
					}
					else
					{
						fail("Se esperaba ',' o ']' en array");
						return std::nullopt;
					}
				}

				return Value{ std::move(arr) };
			}

			std::optional<Value> parse_object()
			{
				DepthGuard guard(m_depth);
				if (m_depth > k_max_depth)
				{
					fail("Anidamiento de objeto demasiado profundo");
					return std::nullopt;
				}

				advance(); // Saltar '{'
				Object obj;
				skip_ws();
				if (!eof() && peek() == '}')
				{
					advance(); // Objeto vacío
					return Value{ std::move(obj) };
				}

				while (true)
				{
					skip_ws();
					if (eof() || peek() != '"')
					{
						fail("Se esperaba una cadena como clave del objeto");
						return std::nullopt;
					}

					const size_t key_line = m_line;
					const size_t key_col  = m_col;
					const size_t key_pos  = m_pos;

					auto key = parse_raw_string();
					if (!key) return std::nullopt;

					const bool duplicate = std::any_of(obj.begin(), obj.end(), [&](const auto& pair) {
						return pair.first == *key;
					});
					if (duplicate)
					{
						fail_at(key_pos, key_line, key_col, "Clave duplicada en objeto");
						return std::nullopt;
					}

					skip_ws();
					if (eof() || peek() != ':')
					{
						fail("Se esperaba ':' tras la clave del objeto");
						return std::nullopt;
					}
					advance(); // Saltar ':'

					auto value = parse_value();
					if (!value) return std::nullopt;

					obj.emplace_back(std::move(*key), std::move(*value));
					skip_ws();

					if (eof())
					{
						fail("Fin de entrada inesperado en objeto");
						return std::nullopt;
					}
					if (peek() == '}')
					{
						advance(); // Fin del objeto
						break;
					}
					else if (peek() == ',')
					{
						advance(); // Siguiente par clave-valor
						continue;
					}
					else
					{
						fail("Se esperaba ',' o '}' en objeto");
						return std::nullopt;
					}
				}

				return Value{ std::move(obj) };
			}
		};

	} // namespace

	ParseResult parse(std::string_view text) {
		return Parser{ text }.run();
	}

} // namespace luxel::json
