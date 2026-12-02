#pragma once

// Orden de dibujo de Renderer3D (R5f-3). Solo std: se prueba sin GPU en
// tests/test_renderer3d (como batch_order.h de luxel_2d).

#include <cstdint>
#include <span>
#include <vector>

namespace luxel::detail
{
	// Lo que decide el orden de un envío.
	//   pipeline: número del pipeline (tipo de material y two_sided; ver renderer3d.cpp).
	//   mesh:     identidad de la malla (su dirección como entero). El valor
	//             no importa, solo que los iguales queden juntos.
	struct DrawKey
	{
		uint32_t pipeline;
		std::uintptr_t mesh;
	};

	// Deja en "order" (lo redimensiona) el orden de dibujo: order[i] = índice,
	// en el orden de envío, del que hay que dibujar en la posición i.
	//
	// Orden: primero por pipeline, a igual pipeline por malla y, a igual
	// pipeline y malla, el de envío (ESTABLE). Así end() cambia de pipeline una
	// vez por tipo y de index buffer una vez por malla dentro de cada tipo.
	//
	// Ejemplo (pipeline, malla):
	//   { (1, A), (0, B), (0, A), (1, A), (0, B) }
	//   => order = { 2, 1, 4, 0, 3 }   si A < B
	//      (0, A)  (0, B) (0, B)  (1, A) (1, A)
	void order_draws(std::span<const DrawKey> keys, std::vector<uint32_t>& order);
}
