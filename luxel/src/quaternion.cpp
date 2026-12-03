// slerp (hito A1), escrita por el usuario. El contrato está en
// luxel/math/quaternion.h; los casos que pasa, en tests/test_math.
//
// Idea: dos cuaterniones unitarios son dos puntos de una esfera (en 4D). El
// ángulo entre ellos sale de su producto escalar, cos(theta) = dot(a, b), y
// slerp recorre el arco de a a b:
//
//     slerp(a, b, t) = a * sin((1 - t) theta) / sin(theta) + b * sin(t theta) / sin(theta)
//
// Pistas (las dos trampas clásicas):
//   1. Camino corto: si dot(a, b) < 0, usa -b (es el mismo giro) y el dot
//      cambiado de signo. Si no, entre "girar 10°" y "girar 350°" (que es
//      -10°) daría la vuelta larga de 340°.
//   2. Giros casi iguales: si dot está muy cerca de 1 (por ejemplo > 0,9995),
//      theta es casi 0 y sin(theta) también: dividir da números enormes o
//      NaN. Ahí devuelve nlerp(a, b, t) (ya está en el .h), que es igual de
//      bueno con ángulos tan pequeños.
//   Cuidado también con std::acos: con un dot de 1,0000001 (redondeo) da NaN;
//   tras la pista 2 ya no llega ahí, pero no está de más un std::clamp.
//   El resultado tiene que ser unitario (con la fórmula ya lo es si a y b lo
//   son; normalizar al final no hace daño).

#include <luxel/math/quaternion.h>
#include <algorithm>
#include <cmath>

namespace luxel::math
{
	Quaternion slerp(const Quaternion& a, const Quaternion& b, float t) noexcept
	{
		float cos_theta = dot(a, b);
		Quaternion target = b;

		// 1. Camino corto: q y -q representan el mismo giro
		if (cos_theta < 0.0f)
		{
			cos_theta = -cos_theta;
			target = -target;
		}

		// 2. Giros muy cercanos: evitar división entre sin(theta) ≈ 0
		constexpr float k_nlerp_threshold = 0.9995f;
		if (cos_theta > k_nlerp_threshold) {
			return nlerp(a, target, t);
		}

		// 3. Evitar NaN en std::acos por redondeo flotante
		cos_theta = std::clamp(cos_theta, -1.0f, 1.0f);

		const float theta = std::acos(cos_theta);
		const float sin_theta = std::sin(theta);

		const float w0 = std::sin((1.0f - t) * theta) / sin_theta;
		const float w1 = std::sin(t * theta) / sin_theta;

		return (a * w0 + target * w1).normalized();
	}
}
