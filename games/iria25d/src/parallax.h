#pragma once

// Fondo pintado con parallax (G3a). Solo cuentas, sin GPU: se prueba en
// tests/test_iria25d.

// Dónde y de qué tamaño dibujar la imagen de fondo, en píxeles de ventana
// (los del lote begin_ui: (0,0) arriba a la izquierda, +Y abajo).
struct BackgroundPlacement
{
	float left;     // x de su borde izquierdo
	float top;      // y de su borde de arriba
	float width;
	float height;
};

// Coloca una imagen de proporción image_aspect (ancho / alto) para que cubra
// TODA la ventana de view_width x view_height ("cover", sin deformarla), y
// además zoom veces más grande (zoom >= 1): lo que sobra en horizontal es el
// margen que tiene el parallax para moverse.
//
//   travel: dónde está la cámara dentro de su recorrido, de -1 (extremo
//           izquierdo del camino) a +1 (extremo derecho). Fuera de [-1, 1] se
//           recorta.
//   - travel = -1: se ve el borde IZQUIERDO de la imagen (left = 0).
//   - travel = +1: se ve el borde DERECHO (left + width = view_width).
//   - travel =  0: centrada.
//   - En vertical, siempre centrada.
//
// Así, mientras la cámara recorre todo el camino, el fondo solo se desplaza
// lo que le sobra: se mueve más despacio que el suelo y parece muy lejano.
[[nodiscard]] BackgroundPlacement place_background(float view_width, float view_height,
                                                   float image_aspect, float zoom, float travel);
