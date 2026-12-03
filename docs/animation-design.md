# Animación 3D (hito A)

Animar los modelos glTF que ya lee luxel (hito GL, `docs/gltf-design.md`): primero
las piezas rígidas (nodos que se mueven, giran o escalan con el tiempo) y después
los personajes con esqueleto (*skinning*). Sin librerías de terceros: los datos los
lee nuestro lector de glTF y la mezcla de huesos la hace un vertex shader nuestro.

Diseño acordado con el usuario el 2026-12-03: aceptó todas las recomendaciones
(marcadas **(acordado)**). Él escribe `slerp` (A1) y el vertex shader de la
mezcla (A5); el resto, el asistente.

## Conceptos (resumen)

- **Animación de nodos**: el fichero guarda fotogramas clave de `translation`,
  `rotation` (cuaternión) y `scale` de algunos nodos. En cada frame se interpola
  entre las dos claves que rodean al tiempo actual y se rehace la matriz local del
  nodo; la jerarquía (GL4) hace el resto. Los vértices no se tocan.
- **Esqueleto (skinning)**: los huesos son nodos normales (y se animan igual). Cada
  vértice lleva hasta 4 huesos (`JOINTS_0`) y sus pesos (`WEIGHTS_0`, suman 1). Por
  hueso, el fichero da su **matriz de unión inversa** (*inverse bind matrix*: del
  modelo en reposo al espacio del hueso). En cada frame:
  `paleta[j] = mundo(hueso j) * union_inversa(j)` (CPU) y, en el vertex shader,
  `posición = Σ peso_i * paleta[hueso_i] * posición_en_reposo` (GPU).
- **Morph targets** (formas guardadas: caras) y animación por vértice: aparcados.

## Cómo encaja con lo que hay

- `gltf::Node` hoy guarda solo la matriz local. Una animación puede tocar SOLO el
  giro de un nodo y dejar su traslación y su escala como estaban, así que hace
  falta guardar también el TRS por separado. glTF prohíbe animar un nodo con
  `matrix`, así que basta con tener el TRS de los nodos que no la usan.
- `gltf::instances()` (GL4) ya recorre la jerarquía; con una **pose** (la matriz
  local de cada nodo en un instante) en vez de las matrices de reposo, sirve tal
  cual.
- `Renderer3D` lee los vértices por *vertex pulling* con bindless y sube datos por
  frame con `Frame::allocate`: la paleta de huesos encaja igual que hoy los
  `ObjectRecord`. Hace falta un vertex shader con la mezcla y datos de esqueleto por
  vértice.
- `math` no tiene cuaterniones (GL4 solo convierte uno a matriz).

## Decisiones

1. **Cuaterniones en `math`** **(acordado)**: un `math::Quaternion` público
   (`x, y, z, w`; `normalized`, producto, `to_matrix`, `from_axis_angle`, `slerp`) y
   `gltf::rotation_from_quaternion` pasa a usarlo. Recomendado: sí. Interpolar giros
   como matrices o como ángulos de Euler da giros deformados o por el camino largo;
   `slerp` sigue el arco más corto a velocidad constante.
   - `slerp` es una pieza clásica y corta (el caso del camino largo con `dot < 0` y
     el de dos giros casi iguales, donde se pasa a `nlerp` para no dividir entre
     casi 0): buena candidata para que la escribas tú.
2. **Dónde vive** **(acordado)**: en `luxel_3d`, como el lector de glTF. Los
   datos (`gltf::Animation`, `gltf::Skin`) en `luxel/gltf.h`; el muestreo y la pose
   en una cabecera nueva `luxel/animation.h`, solo CPU (se prueba sin GPU). Otra
   biblioteca solo tendría sentido si otro formato que no fuera glTF trajera
   animaciones.
3. **Tiempo** **(acordado)**: `sample(clip, t)` recibe segundos y deja `t` en
   [inicio, fin] (antes del primer fotograma, el primero; después del último, el
   último). Repetir en bucle, ir hacia atrás o cambiar de velocidad es cosa de quien
   llama (`fmod`). Así la biblioteca no guarda estado.
4. **Interpolación**: `STEP` y `LINEAR` primero (LINEAR en giros = `slerp`).
   `CUBICSPLINE` (Hermite con tangentes de entrada y salida) en un sub-hito propio,
   probado con el `InterpolationTest` de Khronos, que pone las tres en fila.
5. **Datos del esqueleto por vértice** **(acordado)**: un **segundo buffer
   paralelo** a los `Vertex3D` (índices de hueso + pesos), en vez de un segundo
   formato de vértice. Las mallas sin esqueleto no cambian ni pagan nada.
   Formato propuesto, 24 bytes por vértice: 4 huesos `uint16` (8 bytes; hasta
   65.536 huesos) + 4 pesos `float` (16). Se podría bajar a 12 (`uint8` + pesos de
   16 bits), pero es mejor medir antes de comprimir. Los pesos se renormalizan al
   leer (los exportadores dejan sumas de 0,99).
6. **Dónde se mezcla** **(acordado)**: en el **vertex shader** (un VS
   `skinned_vs.hlsl` y una variante "con esqueleto" de cada pipeline: de 4 a 8).
   La alternativa, un compute shader que deja los vértices ya mezclados, necesita
   compute en el RHI, que aún no hay; queda aparcada.
7. **Normales**: se transforman con la misma paleta (su 3x3) y el PS ya las
   normaliza. Es exacto para giros y escalas uniformes, que es lo que tienen los
   esqueletos de verdad. La inversa traspuesta por hueso queda aparcada.
8. **El nodo de la malla con esqueleto**: glTF dice que su matriz se IGNORA (lo
   colocan los huesos). `instances()` lo marcará, y la paleta ya lleva el mundo de
   cada hueso.
9. **API de `Renderer3D`** **(acordado)**:
   `submit_skinned(mesh, skin, std::span<const Matrix4x4> paleta, model, material)`.
   El renderer copia la paleta con `Frame::allocate`, un trozo por objeto
   (1 MB / 64 bytes = 16.384 huesos por reserva). `skin` es un objeto de GPU nuevo
   (`SkinnedMesh` o `SkinBuffer`) con el buffer del punto 5.

## Sub-hitos propuestos

- **A1: cuaterniones.** `math::Quaternion` y tests en `tests/test_cameras` (o un
  `test_math`): ida y vuelta con `rotateX/Y/Z`, producto = componer giros, `slerp`
  en 0, 1 y 0,5 (la mitad del ángulo), el camino corto con `dot < 0`, y dos giros
  casi iguales sin NaN.
  **Hecho**: `luxel/math/quaternion.h` (cabecera, salvo `slerp` en
  `luxel/src/quaternion.cpp`, escrita por el usuario), `tests/test_math` (5 casos,
  sin GPU) y `gltf::rotation_from_quaternion` sustituida por `Quaternion::to_matrix`.
- **A2: animaciones en el lector.** `gltf::Node` con su TRS de reposo;
  `gltf::Animation { name, channels, samplers }`: canal = (nodo, qué: T/R/S) +
  muestreador = (tiempos, valores, interpolación). Validación: tiempos crecientes
  (`input` escalar de float con `min`/`max`), número de valores según la
  interpolación (x3 en `CUBICSPLINE`), tipo según la ruta (VEC3/VEC4), giros
  normalizados, `matrix` animada = error, `weights` = aviso (morph aparcado). Tests
  con ficheros hechos a mano y `AnimatedCube`/`BoxAnimated`.
- **A3: muestreo y pose.** `sample` (`upper_bound` sobre los tiempos, STEP/LINEAR),
  `Pose` (TRS local de cada nodo -> matrices del mundo por la jerarquía) e
  `instances(model, pose)`. Tests con valores calculados a mano (una clave, dos
  claves, antes y después del rango, giro de 0° a 180° por el camino corto). En el
  juego: BoxAnimated moviéndose, comprobado con dos capturas en instantes distintos.
- **A3b: CUBICSPLINE**, con `InterpolationTest`.
- **A4: esqueletos en el lector.** `JOINTS_0` (u8/u16), `WEIGHTS_0` (float o u8/u16
  normalizados; renormalizados), `gltf::Skin { joints, inverse_bind_matrices,
  skeleton }` (sin `inverseBindMatrices` = identidades), `Primitive::skin_data`.
  `joint_matrices(model, skin, pose)` = la paleta. Un **skinning en CPU** de
  referencia, solo para los tests: con `RiggedSimple` (dos huesos, un cilindro que
  se dobla) se comprueba que la mezcla mueve los vértices como debe.
- **A5: skinning en `Renderer3D`.** `SkinBuffer`, `skinned_vs.hlsl` (lo puedes
  escribir tú: es la fórmula de arriba con `Load` de bindless), variantes de
  pipeline, `submit_skinned`, paleta por frame. Test en `test_deferred` (sin avisos
  de validación; la paleta identidad dibuja igual que `submit`).
- **A6: en el juego.** El zorro (`Fox`: andar, correr y mirar) y `CesiumMan`, con
  una tecla para cambiar de animación; capturas.

## Modelos de prueba (Khronos glTF-Sample-Assets, a `tests/assets/gltf/`)

Descargados (con permiso) el 2026-12-03, sin versionar; AnimatedCube y SimpleSkin en `.gltf`, el resto en `.glb`. Entre todos,
~1,3 MB. Ninguno pide extensiones (el lector de GL ya los carga):

| Modelo | Para qué |
|---|---|
| `AnimatedCube` | un giro (solo `rotation`) |
| `BoxAnimated` | traslación + giro en dos nodos, jerarquía |
| `InterpolationTest` | STEP, LINEAR y CUBICSPLINE uno al lado de otro |
| `SimpleSkin` | el esqueleto mínimo (2 huesos, todo en una URI `data:`) |
| `RiggedSimple` | un cilindro que se dobla con 2 huesos |
| `RiggedFigure` | figura sencilla con esqueleto |
| `CesiumMan` | personaje andando, con textura |
| `Fox` | tres animaciones (andar, correr, mirar); modelo CC0, esqueleto CC-BY 4.0 |

## Aparcado

Morph targets (`weights`), mezclar dos animaciones (pasar de andar a correr sin
salto), *dual quaternion skinning* (la mezcla lineal estrecha la piel al girar mucho
una muñeca), skinning en compute shader, más de 4 huesos por vértice
(`JOINTS_1`/`WEIGHTS_1`) y la inversa traspuesta por hueso.
