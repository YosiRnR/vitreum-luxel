#pragma once

#include <cstdint>
#include <span>

// Vértice del cubo tal como lo lee cube_vs.hlsl con vertex pulling: 6 floats
// seguidos, 24 bytes. La normal todavía no se usa (será para la luz de R5e).
struct CubeVertex
{
	float position[3];
	float normal[3];
};
static_assert(sizeof(CubeVertex) == 24, "cube_vs.hlsl lee los vértices de 24 en 24 bytes");

// Cubo de lado 1 centrado en el origen: 6 caras x 4 vértices = 24 vértices
// (cada esquina se repite en sus 3 caras porque la normal es distinta en cada
// una) y 6 caras x 2 triángulos x 3 = 36 índices.
//
// Contrato de luxel: la cara frontal es la ANTIHORARIA vista desde la cámara.
// Para un cubo, la cámara que mira una cara está FUERA del cubo, así que los
// triángulos de cada cara van antihorarios vistos desde fuera.
//
// Orden de las caras (el pixel shader colorea por cara = SV_VertexID / 4):
//   0: +Z (delante)   1: -Z (detrás)   2: +X (derecha)
//   3: -X (izquierda) 4: +Y (arriba)   5: -Y (abajo)
std::span<const CubeVertex> cube_vertices();
std::span<const uint16_t>   cube_indices();
