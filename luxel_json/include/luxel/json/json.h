// luxel_json (hito J): lector de JSON (RFC 8259) hecho a mano, solo std.
// No lee ficheros: parse() recibe el texto ya cargado y devuelve un árbol de Value
// o el PRIMER error con su offset, línea y columna. Diseño y decisiones en
// docs/json-design.md (claves repetidas = error, BOM al principio, anidamiento
// máximo 128, números en double).
#pragma once

#include <vector>
#include <string>
#include <variant>
#include <optional>
#include <string_view>
#include <concepts>
#include <limits>
#include <cmath>

namespace luxel::json
{
	struct Value;

	using Array = std::vector<Value>;
	using Object = std::vector<std::pair<std::string, Value>>;

	struct Value
	{
		using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
		Storage data{ nullptr };

		[[nodiscard]] bool   is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(data); }
		[[nodiscard]] bool   is_bool() const noexcept { return std::holds_alternative<bool>(data); }
		[[nodiscard]] bool is_number() const noexcept { return std::holds_alternative<double>(data); }
		[[nodiscard]] bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }
		[[nodiscard]] bool  is_array() const noexcept { return std::holds_alternative<Array>(data); }
		[[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<Object>(data); }

		[[nodiscard]] const Value* find(std::string_view key) const noexcept
		{
			if (const auto* obj = std::get_if<Object>(&data)) {
				for (const auto& [k, v] : *obj) {
					if (k == key) return &v;
				}
			}
			return nullptr;
		}

		// Accesores: nullptr / nullopt si el valor es de otro tipo. Así se distingue
		// "vale 0 / false / vacío" de "no está o no es eso"; el valor por defecto, si
		// lo hay, lo pone quien llama: v.as_number().value_or(1.0).
		[[nodiscard]] const Object* as_object() const noexcept {
			return std::get_if<Object>(&data);
		}
		[[nodiscard]] const Array* as_array() const noexcept {
			return std::get_if<Array>(&data);
		}
		[[nodiscard]] std::optional<double> as_number() const noexcept
		{
			if (const auto* num = std::get_if<double>(&data)) {
				return *num;
			}
			return std::nullopt;
		}
		[[nodiscard]] std::optional<bool> as_bool() const noexcept
		{
			if (const auto* b = std::get_if<bool>(&data)) {
				return *b;
			}
			return std::nullopt;
		}
		// Apunta dentro de este Value: vale mientras el Value viva y no cambie.
		[[nodiscard]] std::optional<std::string_view> as_string() const noexcept
		{
			if (const auto* str = std::get_if<std::string>(&data)) {
				return *str;
			}
			return std::nullopt;
		}
		// El número como entero de tipo T, solo si es entero (3.0 sí, 3.5 no) y cabe
		// en T. Los límites de 64 bits se comparan con < contra potencias de 2, que
		// son exactas en double (2^63 - 1 no lo es: se redondea a 2^63). bool queda
		// fuera: para eso está as_bool().
		template <std::integral T>
			requires (!std::same_as<T, bool>)
		[[nodiscard]] std::optional<T> as_int() const noexcept
		{
			const auto* num = std::get_if<double>(&data);
			if (!num) return std::nullopt;

			const double d = *num;
			// Comprobar que el número es finito y que no tiene parte decimal (es decir, que es un entero)
			if (!std::isfinite(d) || std::trunc(d) != d) {
				return std::nullopt;
			}

			if constexpr (std::signed_integral<T>)
			{
				if constexpr (sizeof(T) >= 8)
				{
					constexpr double k_min_int64 = -9223372036854775808.0; // -2^63
					constexpr double k_max_int64 =  9223372036854775808.0; // +2^63 (ya no cabe)
					if (d < k_min_int64 || !(d < k_max_int64)) {
						return std::nullopt;
					}
				}
				else
				{
					constexpr double k_min = static_cast<double>(std::numeric_limits<T>::min());
					constexpr double k_max = static_cast<double>(std::numeric_limits<T>::max());
					if (d < k_min || d > k_max) {
						return std::nullopt;
					}
				}
			}
			else
			{
				if (d < 0.0) {
					return std::nullopt;
				}
				if constexpr (sizeof(T) >= 8)
				{
					constexpr double k_max_uint64 = 18446744073709551616.0; // 2^64
					if (!(d < k_max_uint64)) {
						return std::nullopt;
					}
				}
				else
				{
					constexpr double k_max = static_cast<double>(std::numeric_limits<T>::max());
					if (d > k_max) {
						return std::nullopt;
					}
				}
			}

			return static_cast<T>(d);
		}
	};

	struct ParseError
	{
		std::string message;
		size_t offset{ 0 };
		size_t   line{ 1 };
		size_t column{ 1 };
	};

	struct ParseResult
	{
		std::optional<Value> value;
		std::optional<ParseError> error;

		[[nodiscard]] explicit operator bool() const noexcept {
			return value.has_value();
		}
	};

	[[nodiscard]] ParseResult parse(std::string_view text);

} // namespace luxel::json