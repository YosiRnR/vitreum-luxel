// Pruebas de las matemáticas de luxel, sin GPU (hito A, docs/animation-design.md).
//
// A1 (cuaterniones):
//   1 from_axis_angle y to_matrix contra rotateX/Y/Z    2 producto = componer giros
//   3 rotate, conjugate, normalized, q y -q             4 nlerp
//   5 slerp (escrita por el usuario)

#include <luxel/math/matrix4.h>
#include <luxel/math/quaternion.h>
#include <luxel/math/vectors.h>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <numbers>

using luxel::math::Matrix4x4;
using luxel::math::Quaternion;
using luxel::math::Vector3f;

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

	bool near(double a, double b, double eps = 1e-5) { return std::abs(a - b) <= eps; }

	bool near(const Vector3f& a, const Vector3f& b, double eps = 1e-5)
	{
		return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps);
	}

	bool near(const Matrix4x4& a, const Matrix4x4& b, double eps = 1e-5)
	{
		for (size_t i = 0; i < 16; ++i) { if (!near(a.m[i], b.m[i], eps)) { return false; } }
		return true;
	}

	// Mismo giro: q y -q lo son, así que se comparan las matrices.
	bool same_rotation(const Quaternion& a, const Quaternion& b, double eps = 1e-5)
	{
		return near(a.to_matrix(), b.to_matrix(), eps);
	}

	bool is_unit(const Quaternion& q, double eps = 1e-5) { return near(q.length(), 1.0, eps); }

	// Ángulo del giro de un cuaternión unitario: 2 acos(|w|), en [0, pi].
	double angle_of(const Quaternion& q)
	{
		const double w = std::fmin(1.0, std::fabs(double(q.w)));
		return 2.0 * std::acos(w);
	}

	// Números "al azar" reproducibles (sin <random>: cambia entre compiladores).
	struct Lcg
	{
		uint64_t state;
		float next(float lo, float hi)
		{
			state = state * 6364136223846793005ull + 1442695040888963407ull;
			const float unit = static_cast<float>(state >> 40) / static_cast<float>(1ull << 24);
			return lo + (hi - lo) * unit;
		}
		Quaternion rotation()
		{
			const Vector3f axis{ next(-1, 1), next(-1, 1), next(-1, 1) };
			return Quaternion::from_axis_angle(axis, next(-3.1f, 3.1f));
		}
	};

	void run(const char* name, const std::function<void()>& test)
	{
		std::cout << name << "\n";
		test();
	}
}

#define CHECK(cond) check((cond), #cond, __LINE__)

constexpr float k_pi = std::numbers::pi_v<float>;

// 1) from_axis_angle y to_matrix dan lo mismo que rotateX/Y/Z.
static void test_axis_angle()
{
	CHECK(near(Quaternion{}.to_matrix(), Matrix4x4::Identity()));
	CHECK(Quaternion::Identity() == Quaternion(0, 0, 0, 1));
	for (const float angle : { 0.3f, 0.5f * k_pi, -2.0f, k_pi, 5.0f })
	{
		CHECK(near(Quaternion::from_axis_angle({ 1, 0, 0 }, angle).to_matrix(), Matrix4x4::rotateX(angle)));
		CHECK(near(Quaternion::from_axis_angle({ 0, 1, 0 }, angle).to_matrix(), Matrix4x4::rotateY(angle)));
		CHECK(near(Quaternion::from_axis_angle({ 0, 0, 1 }, angle).to_matrix(), Matrix4x4::rotateZ(angle)));
		// El eje no tiene que venir normalizado.
		CHECK(near(Quaternion::from_axis_angle({ 0, 7, 0 }, angle).to_matrix(), Matrix4x4::rotateY(angle)));
		CHECK(is_unit(Quaternion::from_axis_angle({ 3, -1, 2 }, angle)));
	}
	// Eje de longitud 0: la identidad, sin NaN.
	CHECK(Quaternion::from_axis_angle({ 0, 0, 0 }, 1.0f) == Quaternion::Identity());
	// 90° en Y: +X va a -Z (la regla de la mano derecha).
	CHECK(near(Quaternion::from_axis_angle({ 0, 1, 0 }, 0.5f * k_pi).to_matrix() * Vector3f(1, 0, 0), { 0, 0, -1 }));
}

// 2) a * b = primero b y luego a, como las matrices; y el orden importa.
static void test_product()
{
	const Quaternion x90 = Quaternion::from_axis_angle({ 1, 0, 0 }, 0.5f * k_pi);
	const Quaternion y90 = Quaternion::from_axis_angle({ 0, 1, 0 }, 0.5f * k_pi);
	CHECK(near((x90 * y90).to_matrix(), x90.to_matrix() * y90.to_matrix()));
	CHECK(near((y90 * x90).to_matrix(), y90.to_matrix() * x90.to_matrix()));
	CHECK(!same_rotation(x90 * y90, y90 * x90));
	// +Z: primero 90° en Y (-> +X) y luego 90° en X (+X no se mueve) = +X.
	CHECK(near((x90 * y90).rotate({ 0, 0, 1 }), { 1, 0, 0 }));
	// Dos giros sobre el mismo eje se suman.
	const Quaternion a = Quaternion::from_axis_angle({ 0, 0, 1 }, 0.4f);
	const Quaternion b = Quaternion::from_axis_angle({ 0, 0, 1 }, 1.1f);
	CHECK(same_rotation(a * b, Quaternion::from_axis_angle({ 0, 0, 1 }, 1.5f)));

	Lcg rng{ 12345 };
	bool all = true;
	for (int i = 0; i < 1000; ++i)
	{
		const Quaternion p = rng.rotation();
		const Quaternion q = rng.rotation();
		if (!near((p * q).to_matrix(), p.to_matrix() * q.to_matrix(), 1e-4) || !is_unit(p * q, 1e-4)) { all = false; }
	}
	CHECK(all);
}

// 3) rotate, conjugate, normalized y el doble recubrimiento (q y -q).
static void test_rotate_and_friends()
{
	Lcg rng{ 777 };
	bool rotate_ok = true, conjugate_ok = true, negated_ok = true;
	for (int i = 0; i < 1000; ++i)
	{
		const Quaternion q = rng.rotation();
		const Vector3f v{ rng.next(-5, 5), rng.next(-5, 5), rng.next(-5, 5) };
		if (!near(q.rotate(v), q.to_matrix() * v, 1e-4)) { rotate_ok = false; }
		if (!near(q.conjugate().rotate(q.rotate(v)), v, 1e-4)) { conjugate_ok = false; }
		if (!near((-q).to_matrix(), q.to_matrix(), 1e-6)) { negated_ok = false; }
	}
	CHECK(rotate_ok);
	CHECK(conjugate_ok);
	CHECK(negated_ok);

	const Quaternion big{ 0, 0, 3, 4 };
	CHECK(near(big.length(), 5.0));
	CHECK(near(big.normalized().z, 0.6) && near(big.normalized().w, 0.8));
	CHECK(Quaternion(0, 0, 0, 0).normalized() == Quaternion::Identity());
	// q * conjugate(q) = identidad.
	const Quaternion q = Quaternion::from_axis_angle({ 1, 2, 3 }, 0.7f);
	CHECK(same_rotation(q * q.conjugate(), Quaternion::Identity()));
}

// 4) nlerp: extremos, camino corto y resultado unitario.
static void test_nlerp()
{
	const Quaternion a = Quaternion::from_axis_angle({ 0, 1, 0 }, 0.2f);
	const Quaternion b = Quaternion::from_axis_angle({ 0, 1, 0 }, 1.4f);
	CHECK(same_rotation(nlerp(a, b, 0.0f), a));
	CHECK(same_rotation(nlerp(a, b, 1.0f), b));
	CHECK(is_unit(nlerp(a, b, 0.3f)));
	// A mitad de camino coincide con slerp (por simetría): 0,8 rad.
	CHECK(same_rotation(nlerp(a, b, 0.5f), Quaternion::from_axis_angle({ 0, 1, 0 }, 0.8f)));
	// Camino corto: con -b sale lo mismo.
	CHECK(same_rotation(nlerp(a, -b, 0.5f), nlerp(a, b, 0.5f)));
}

// 5) slerp (la escribe el usuario).
static void test_slerp()
{
	const Vector3f y{ 0, 1, 0 };
	const Quaternion a = Quaternion::from_axis_angle(y, 0.0f);
	const Quaternion b = Quaternion::from_axis_angle(y, 0.5f * k_pi);   // 90°

	// Extremos.
	CHECK(same_rotation(slerp(a, b, 0.0f), a));
	CHECK(same_rotation(slerp(a, b, 1.0f), b));

	// Velocidad constante: t = 0,25 es justo un cuarto del ángulo (22,5°).
	// Con un arco grande (160°), nlerp NO lo cumple: así se ve la diferencia.
	CHECK(same_rotation(slerp(a, b, 0.25f), Quaternion::from_axis_angle(y, 0.125f * k_pi)));
	CHECK(same_rotation(slerp(a, b, 0.5f), Quaternion::from_axis_angle(y, 0.25f * k_pi)));
	const Quaternion wide = Quaternion::from_axis_angle(y, 160.0f * k_pi / 180.0f);
	CHECK(near(angle_of(slerp(a, wide, 0.25f)), 40.0 * std::numbers::pi / 180.0, 1e-4));
	CHECK(!near(angle_of(nlerp(a, wide, 0.25f)), 40.0 * std::numbers::pi / 180.0, 1e-3));

	// Camino corto: de 10° a 350° (= -10°) son 20°, no 340°. A mitad: 0°.
	const Quaternion p10 = Quaternion::from_axis_angle({ 0, 0, 1 }, 10.0f * k_pi / 180.0f);
	const Quaternion p350 = Quaternion::from_axis_angle({ 0, 0, 1 }, 350.0f * k_pi / 180.0f);
	CHECK(dot(p10, p350) < 0.0f);   // el caso que obliga a usar -b
	CHECK(same_rotation(slerp(p10, p350, 0.5f), Quaternion::Identity(), 1e-4));
	CHECK(same_rotation(slerp(p10, -p350, 0.5f), Quaternion::Identity(), 1e-4));

	// Giros casi iguales: sin NaN y unitario.
	const Quaternion c = Quaternion::from_axis_angle({ 1, 1, 0 }, 1.0f);
	const Quaternion d = Quaternion::from_axis_angle({ 1, 1, 0 }, 1.0f + 1e-5f);
	const Quaternion mid = slerp(c, d, 0.5f);
	CHECK(!std::isnan(mid.x) && !std::isnan(mid.w));
	CHECK(is_unit(mid));
	CHECK(same_rotation(slerp(c, c, 0.7f), c));

	// Al azar: unitario, extremos y que el ángulo hasta a crece con t en línea
	// recta (ángulo(a, slerp(t)) = t * ángulo(a, b)).
	Lcg rng{ 2026 };
	bool unit = true, ends = true, linear = true;
	for (int i = 0; i < 1000; ++i)
	{
		const Quaternion p = rng.rotation();
		const Quaternion q = rng.rotation();
		const float t = rng.next(0, 1);
		const Quaternion s = slerp(p, q, t);
		if (!is_unit(s, 1e-4)) { unit = false; }
		if (!same_rotation(slerp(p, q, 0.0f), p, 1e-4) || !same_rotation(slerp(p, q, 1.0f), q, 1e-4)) { ends = false; }
		const double total = angle_of(p.conjugate() * q);
		const double part = angle_of(p.conjugate() * s);
		if (!near(part, t * total, 2e-3)) { linear = false; }
	}
	CHECK(unit);
	CHECK(ends);
	CHECK(linear);
}

int main()
{
	std::cout << std::unitbuf;
	run("[1] from_axis_angle y to_matrix", test_axis_angle);
	run("[2] producto", test_product);
	run("[3] rotate, conjugate, normalized", test_rotate_and_friends);
	run("[4] nlerp", test_nlerp);
	run("[5] slerp", test_slerp);

	if (g_failures == 0) {
		std::cout << "TODO OK\n";
		return 0;
	}
	std::cout << g_failures << " FALLOS\n";
	return 1;
}
