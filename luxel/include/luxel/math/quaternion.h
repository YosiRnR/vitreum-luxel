#pragma once
#include <luxel/math/vectors.h>
#include <luxel/math/matrix4.h>
#include <cmath>

namespace luxel::math
{
	// Cuaternión unitario = un giro en 3D (hito A1, docs/animation-design.md).
	//
	// Un giro de "angle" radianes alrededor del eje unitario (ax, ay, az) es
	//
	//     x, y, z = eje * sin(angle / 2),   w = cos(angle / 2)
	//
	// Por qué no ángulos de Euler o matrices para ANIMAR: interpolar los tres
	// ángulos por separado da giros raros (y se bloquea en el "gimbal lock"), e
	// interpolar dos matrices elemento a elemento da algo que ya no es un giro
	// (la figura se aplasta a mitad de camino). Entre dos cuaterniones, slerp
	// sigue el arco más corto a velocidad constante.
	//
	// Mismo convenio que las matrices de luxel: mano derecha, ángulo positivo =
	// antihorario mirando desde el lado positivo del eje, y en el producto
	// a * b se aplica PRIMERO b (como en a.to_matrix() * b.to_matrix()).
	//
	// q y -q son el MISMO giro (girar 30° o girar 30° - 360° acaba igual): por
	// eso slerp tiene que elegir entre los dos el camino corto.
	struct Quaternion
	{
		float x{ 0.0f };
		float y{ 0.0f };
		float z{ 0.0f };
		float w{ 1.0f };   // por defecto, la identidad (sin giro)

		Quaternion() = default;
		constexpr Quaternion(float x, float y, float z, float w) noexcept : x(x), y(y), z(z), w(w) {}

		[[nodiscard]] static constexpr Quaternion Identity() noexcept { return {}; }

		// "axis" no hace falta que venga normalizado; un eje de longitud 0 da la
		// identidad.
		[[nodiscard]] static Quaternion from_axis_angle(const Vector3f& axis, float angle) noexcept
		{
			const float length = axis.length();
			if (!(length > 0.0f)) { return {}; }
			const float s = std::sin(0.5f * angle) / length;
			return { axis.x * s, axis.y * s, axis.z * s, std::cos(0.5f * angle) };
		}

		[[nodiscard]] constexpr float length_squared() const noexcept { return x * x + y * y + z * z + w * w; }
		[[nodiscard]] float length() const noexcept { return std::sqrt(length_squared()); }

		// De longitud 1 (los datos de un fichero vienen "casi" unitarios). Uno
		// de longitud 0 no es un giro: da la identidad.
		[[nodiscard]] Quaternion normalized() const noexcept
		{
			const float len = length();
			if (!(len > 0.0f)) { return {}; }
			const float inverse = 1.0f / len;
			return { x * inverse, y * inverse, z * inverse, w * inverse };
		}

		// El giro contrario (para un cuaternión unitario, su inversa).
		[[nodiscard]] constexpr Quaternion conjugate() const noexcept { return { -x, -y, -z, w }; }

		constexpr Quaternion operator-() const noexcept { return { -x, -y, -z, -w }; }

		// Aritmética de 4 componentes (para mezclar giros en nlerp/slerp; la
		// suma de dos cuaterniones unitarios NO es unitaria: normalizar luego).
		[[nodiscard]] friend constexpr Quaternion operator+(const Quaternion& a, const Quaternion& b) noexcept
		{
			return { a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w };
		}
		[[nodiscard]] friend constexpr Quaternion operator-(const Quaternion& a, const Quaternion& b) noexcept
		{
			return { a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w };
		}
		[[nodiscard]] friend constexpr Quaternion operator*(const Quaternion& q, float s) noexcept
		{
			return { q.x * s, q.y * s, q.z * s, q.w * s };
		}
		[[nodiscard]] friend constexpr Quaternion operator*(float s, const Quaternion& q) noexcept { return q * s; }
		constexpr bool operator==(const Quaternion&) const noexcept = default;

		// Componer giros: (a * b) gira primero con b y luego con a.
		[[nodiscard]] friend constexpr Quaternion operator*(const Quaternion& a, const Quaternion& b) noexcept
		{
			return {
				a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
				a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
				a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
				a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
			};
		}

		[[nodiscard]] friend constexpr float dot(const Quaternion& a, const Quaternion& b) noexcept
		{
			return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
		}

		// Gira un vector (para un cuaternión unitario): q * (v, 0) * q^-1,
		// escrito de la forma corta  v + 2w (u x v) + 2 u x (u x v),  u = (x, y, z).
		[[nodiscard]] Vector3f rotate(const Vector3f& v) const noexcept
		{
			const Vector3f u{ x, y, z };
			const Vector3f t = cross(u, v) * 2.0f;
			return v + t * w + cross(u, t);
		}

		// La matriz de giro (para un cuaternión unitario), por columnas como
		// todas las de luxel: m[columna * 4 + fila].
		[[nodiscard]] Matrix4x4 to_matrix() const noexcept
		{
			Matrix4x4 r = Matrix4x4::Identity();
			r.m[0] = 1 - 2 * (y * y + z * z);   // columna 0: adónde va +X
			r.m[1] = 2 * (x * y + z * w);
			r.m[2] = 2 * (x * z - y * w);
			r.m[4] = 2 * (x * y - z * w);       // columna 1: adónde va +Y
			r.m[5] = 1 - 2 * (x * x + z * z);
			r.m[6] = 2 * (y * z + x * w);
			r.m[8] = 2 * (x * z + y * w);       // columna 2: adónde va +Z
			r.m[9] = 2 * (y * z - x * w);
			r.m[10] = 1 - 2 * (x * x + y * y);
			return r;
		}
	};

	// Interpolación "barata": mezcla lineal de las 4 componentes y
	// normalizar. Va por el camino corto (si dot(a, b) < 0, mezcla con -b).
	// No va a velocidad constante (acelera a mitad de camino), pero entre dos
	// giros casi iguales es indistinguible de slerp y no divide entre casi 0.
	[[nodiscard]] inline Quaternion nlerp(const Quaternion& a, const Quaternion& b, float t) noexcept
	{
		const Quaternion target = dot(a, b) < 0.0f ? -b : b;
		return (a + (target - a) * t).normalized();
	}

	// Interpolación esférica entre dos giros UNITARIOS: con t = 0 da a, con
	// t = 1 da b (o -b, que es el mismo giro) y en medio recorre el arco más
	// corto a velocidad constante (t = 0,5 = la mitad del ángulo). El
	// resultado es unitario. t fuera de [0, 1] extrapola.
	// Escrita por el usuario (luxel/src/quaternion.cpp).
	[[nodiscard]] Quaternion slerp(const Quaternion& a, const Quaternion& b, float t) noexcept;
}
