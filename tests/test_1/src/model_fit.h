#pragma once

#include <luxel/math/matrix4.h>
#include <luxel/mesh.h>

// Encajar un modelo cargado de fichero en la escena (hito M4). Cada OBJ viene
// con su tamaño y en su sitio (suzanne.obj ni siquiera está centrada: su caja
// va de x = -3,9 a -1,1 y de z = 3,3 a 5,0), así que hace falta una matriz de
// modelo que los deje a todos igual de grandes y en el mismo sitio.
//
// Devuelve la matriz que, aplicada a las posiciones de la malla, deja su caja
// (mínimo y máximo de las posiciones en cada eje):
//   - centrada en el origen en X y en Z;
//   - apoyada en y = 0 (la Y mínima de la caja pasa a ser 0);
//   - con su lado MÁS LARGO midiendo `size`, sin deformar (la misma escala en
//     los tres ejes).
// Si la malla está vacía o su caja tiene todos los lados 0 (un solo punto), no
// escala: solo traslada (sin vértices, la identidad).
//
// Lógica de aplicación (no del motor): solo usa la API pública. Probada en
// tests/test_cameras.
[[nodiscard]] luxel::math::Matrix4x4 fit_model(const luxel::MeshData& data, float size);
