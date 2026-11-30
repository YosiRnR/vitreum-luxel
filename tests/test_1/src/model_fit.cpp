#include "model_fit.h"
#include <luxel/math/matrix4.h>
#include <luxel/math/vectors.h>
#include <limits>
#include <algorithm>

// fit_model (hito M4, contrato en model_fit.h).
//
// Orden: primero la traslación que lleva el punto de apoyo de la caja (centro
// en X y Z, Y mínima) al origen y después la escala uniforme. En luxel la
// matriz de la derecha se aplica primero, así que M = escala * traslación.
// Al revés, la escala se haría alrededor del origen del FICHERO: el centro de
// Suzanne (x = -2,5) con escala 0,5 iría a -1,25 y la traslación de +2,5 lo
// dejaría en +1,25, descentrada. Tras trasladar, el punto de apoyo está en el
// origen y escalar no lo mueve: el sitio en la escena lo pone quien llama.
//
// (std::min)/(std::max) entre paréntesis: así no los rompen las macros min y
// max de <windows.h> si algún día se incluye.
luxel::math::Matrix4x4 fit_model(const luxel::MeshData& data, float size)
{
	if (data.vertices.empty()) {
		return luxel::math::Matrix4x4::Identity();
	}

	constexpr float k_inf = std::numeric_limits<float>::infinity();
	float min_x = k_inf;
	float min_y = k_inf;
	float min_z = k_inf;
	float max_x = -k_inf;
	float max_y = -k_inf;
	float max_z = -k_inf;

	for (const auto& v : data.vertices)
	{
		min_x = (std::min)(min_x, v.position[0]);
		min_y = (std::min)(min_y, v.position[1]);
		min_z = (std::min)(min_z, v.position[2]);

		max_x = (std::max)(max_x, v.position[0]);
		max_y = (std::max)(max_y, v.position[1]);
		max_z = (std::max)(max_z, v.position[2]);
	}

	const float dx = max_x - min_x;
	const float dy = max_y - min_y;
	const float dz = max_z - min_z;
	const float max_side = (std::max)({ dx, dy, dz });

	const float scale_factor = (max_side > 0.0f) ? (size / max_side) : 1.0f;

	const float cx = 0.5f * (min_x + max_x);
	const float cz = 0.5f * (min_z + max_z);

	const luxel::math::Matrix4x4 to_origin     = luxel::math::Matrix4x4::translate(luxel::math::Vector3f{ -cx, -min_y, -cz });
	const luxel::math::Matrix4x4 uniform_scale = luxel::math::Matrix4x4::scale(luxel::math::Vector3f{ scale_factor, scale_factor, scale_factor });

	return uniform_scale * to_origin;
}
