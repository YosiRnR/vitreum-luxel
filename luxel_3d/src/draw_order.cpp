#include "draw_order.h"

#include <algorithm>
#include <numeric>

namespace luxel::detail
{
	void order_draws(std::span<const DrawKey> keys, std::vector<uint32_t>& order)
	{
		order.resize(keys.size());
		std::iota(order.begin(), order.end(), 0u);   // 0, 1, 2, ... (orden de envío)

		// Orden lexicográfico (como las palabras de un diccionario): manda el
		// pipeline y la malla solo desempata. Con dos claves iguales la
		// comparación devuelve false ("a NO va antes que b"): stable_sort los
		// deja entonces en el orden de envío. Con <= se rompería la estabilidad
		// y ni siquiera sería un orden estricto válido (comportamiento indefinido).
		// (Equivale a std::tie(ka.pipeline, ka.mesh) < std::tie(kb.pipeline, kb.mesh).)
		std::stable_sort(order.begin(), order.end(),
			[keys](uint32_t a, uint32_t b) noexcept -> bool
			{
				const DrawKey& ka = keys[a];
				const DrawKey& kb = keys[b];

				if (ka.pipeline != kb.pipeline) {
					return ka.pipeline < kb.pipeline;
				}
				return ka.mesh < kb.mesh;
			});
	}
}
