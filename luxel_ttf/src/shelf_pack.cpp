#include "shelf_pack.h"
#include <algorithm>
#include <numeric>
#include <stdexcept>
#include <vector>
#include <format>

namespace luxel::ttf::detail
{
	// ------------------------------------------------------------------------
	// Empaquetado por estantes (escrito por el usuario en T5a; reglas en shelf_pack.h).
	//
	// 1. Los más altos primero (en un ancho de 100 sin padding):
	//
	//        por orden de llegada           ordenados por alto
	//        +--------+--------+            +--------+--------+
	//        | bajo   | ALTO   |  40        | ALTO   | ALTO   |  40
	//        |        |        |            |        |        |
	//        +--------+--------+            +--------+--------+
	//        | bajo   | ALTO   |  40        | bajo   | bajo   |  10
	//        |        |        |            +--------+--------+
	//        +--------+--------+                       total: 50
	//                     total: 80
	//
	//    Se ordenan los índices, no los tamaños: positions[i] sigue siendo la de sizes[i].
	//
	// 2. El padding se cuenta una vez: cada rectángulo pone el de su derecha y el de
	//    debajo; el de la izquierda y arriba lo ponen el vecino o el borde (x = y =
	//    padding al empezar). Ancho 10, padding 1: cabe uno de 8 (1 + 8 + 1), uno de 9, no.
	// ------------------------------------------------------------------------

	PackResult pack_shelves(std::span<const PackSize> sizes, uint32_t width, uint32_t padding)
	{
		PackResult result;
		result.positions.resize(sizes.size());

		// Crear un vector de indices (lo que ordenamos son los índices que apuntan a los elementos PackSize según su altura)....
		std::vector<size_t> order(sizes.size());
		std::iota(order.begin(), order.end(), size_t{ 0 });
		// Ordenar los índices mirando la altura en sizes (de mayor a menor)
		std::ranges::stable_sort(order, [&](size_t a, size_t b) {
			return sizes[a].height > sizes[b].height;
		});

		uint32_t shelf_x{ padding };
		uint32_t shelf_y{ padding };
		uint32_t shelf_h{ 0 };

		for (size_t index : order)
		{
			const auto& cur_size = sizes[index];
			auto& cur_pos = result.positions[index];

			if (cur_size.width == 0 || cur_size.height == 0) {
				cur_pos = PackPosition{ .x = 0, .y = 0 };
				continue;
			}

			if (padding + cur_size.width + padding > width)
			{
				throw std::invalid_argument(std::format(
					"El elemento PackSize(width: {}, height: {}) con Padding: {} es más grande que el width disponible",
					cur_size.width, cur_size.height, padding));
			}

			if (shelf_x + cur_size.width + padding > width)
			{
				// NO cabe, añadir shelf
				shelf_x  = padding;
				shelf_y += shelf_h;
				shelf_h  = 0;
			}
			cur_pos = PackPosition{ .x = shelf_x, .y = shelf_y };

			shelf_x += cur_size.width + padding;
			shelf_h  = std::max(shelf_h, cur_size.height + padding);
		}

		result.height = shelf_h > 0 ? shelf_y + shelf_h : 0;

		return result;
	}

} // namespace luxel::ttf::detail
