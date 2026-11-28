#pragma once

// Empaquetado por estantes (como el generate_atlas de truetype/): colocar
// rectángulos en una imagen de ancho fijo, en filas ("estantes") de izquierda a
// derecha; cuando uno no cabe en el estante, se abre otro debajo, tan alto como el
// más alto del estante anterior.
//
// Sin GPU y sin fuentes: solo rectángulos. Lo usa build_atlas (atlas.cpp).

#include <cstdint>
#include <span>
#include <vector>

namespace luxel::ttf::detail
{
	struct PackSize
	{
		uint32_t width{};
		uint32_t height{};
	};

	struct PackPosition
	{
		uint32_t x{};
		uint32_t y{};

		bool operator==(const PackPosition&) const = default;
	};

	struct PackResult
	{
		std::vector<PackPosition> positions;   // una por rectángulo, EN EL ORDEN DE ENTRADA
		uint32_t height{};                      // alto que ocupa todo (padding de abajo incluido)
	};

	// TU PARTE (src/shelf_pack.cpp). Reglas:
	//  - Entre dos rectángulos cualesquiera, y entre cada uno y los bordes del atlas,
	//    quedan al menos "padding" píxeles vacíos.
	//  - Los rectángulos de tamaño 0 (ancho o alto 0: el espacio) no ocupan sitio; su
	//    posición es (0, 0).
	//  - Si uno es demasiado ancho para caber ni solo en un estante, lanza
	//    std::invalid_argument.
	//  - height es el alto mínimo de imagen que lo contiene todo; sin ningún
	//    rectángulo que ocupe sitio, 0.
	PackResult pack_shelves(std::span<const PackSize> sizes, uint32_t width, uint32_t padding);

} // namespace luxel::ttf::detail
