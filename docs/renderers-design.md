# Diseño de los renderers de luxel

Este documento cubre lo que va **por encima del RHI** (`docs/rhi-design.md`):
los renderers de alto nivel y, más adelante, la capa de motor. El objetivo
final es que el motor sirva tanto para aplicaciones con UI como para juegos 2D
y 3D.

## Capas

```
  Aplicación / juego / editor
  ─────────────────────────────────────────────
  Capa de motor:   Scene, entidades, componentes,     <- "qué hay en el mundo"
                   librería de UI (widgets, layout)
  ─────────────────────────────────────────────
  Renderers:       Renderer2D, Renderer3D             <- "cómo se dibuja eficientemente"
                   (batching, materiales, mallas)
  ─────────────────────────────────────────────
  RHI (luxel hoy): Device, Buffer, Texture,           <- "cómo se habla con la GPU"
                   Pipeline, CommandList
```

Reglas:

- **Los renderers no conocen la `Scene`.** La escena (o la UI, o la aplicación
  directamente) recorre lo que tiene y se lo envía al renderer en cada frame:
  "dibuja este sprite aquí", "dibuja esta malla con este material". Así el
  `Renderer2D` sirve igual para un juego que para una herramienta que solo
  pinta rectángulos. Es el mismo criterio que separó `Camera3D` (render) de
  `FlyCameraController` (lógica).
- **Los renderers solo usan la API pública del RHI.** Si un renderer necesita
  algo que el RHI no ofrece (blending, profundidad...), se añade al RHI; el
  renderer nunca ve Vulkan.
- **Cada renderer es dueño de sus shaders**, que van incrustados en el
  ejecutable: la aplicación no debe tener que buscarlos en disco.

## Renderer2D y batching

Problema: 10.000 sprites con un `draw()` cada uno son 10.000 llamadas por frame;
la CPU se ahoga antes que la GPU.

Solución (batching):

1. `draw_quad(...)` no dibuja: añade un registro (posición, tamaño, rotación,
   color, índice de textura, UVs, capa) a un `std::vector` en CPU.
2. Al cerrar el lote, el vector se copia al asignador por frame
   (`Frame::allocate`).
3. Un único `draw(6 * n)`. El vertex shader saca el quad con
   `SV_VertexID / 6` y la esquina con `SV_VertexID % 6` (vertex pulling, como ya
   hace `test_1`).

Con bindless, **cambiar de textura no rompe el lote**: cada quad lleva su
`texture_index`. Lo que sí obliga a cortar: cambio de pipeline (otro shader u
otro modo de blending) o de recorte (scissor).

Orden: los quads se dibujan en el orden de envío, o se ordenan por capa antes
de subirlos. Con transparencia el orden importa (de atrás hacia delante).

### Decisiones de R2 (acordadas)

1. **Dónde vive**: biblioteca CMake aparte, `luxel_2d`, en el namespace `luxel`,
   que enlaza con `luxel` como cualquier aplicación. Así el compilador hace
   cumplir que solo use la API pública (no puede incluir `luxel/src/`).
2. **Uso**, dentro de `begin_rendering`/`end_rendering` (que siguen siendo de
   la aplicación):
   ```cpp
   Renderer2D r2d(device, swapchain_format);   // pipeline, textura blanca 1x1, sampler
   r2d.begin(frame, camera.view_proj_matrix());
   r2d.draw_quad({ .position = {0, 0}, .size = {1, 1}, .texture = tex.get() });
   r2d.end();                                   // ordena, copia y dibuja
   ```
   `begin` recibe una **matriz**, no una `Camera2D`: la UI le pasará su
   proyección en píxeles.
3. **`draw_quad(const Quad&)`**: struct con valores por defecto y designated
   initializers: `position` (centro), `size`, `rotation` (radianes,
   antihorario), `color`, `texture` (`nullptr` = textura blanca, es decir,
   color liso), `sampler` (`nullptr` = lineal con ClampToEdge; añadido en
   R2b, ocupa parte del relleno), `uv_min` (arriba a la izquierda) /
   `uv_max` (abajo a la derecha), `layer`.
4. **Registro en GPU (`QuadInstance`, 64 bytes)**: `float2 position`,
   `float2 size`, `float2 uv_min`, `float2 uv_max`, `float4 color`,
   `float rotation`, `uint texture_index`, `uint sampler_index`, `uint` de
   relleno. Las esquinas se
   calculan en el vertex shader. La capa no va a la GPU (solo ordena en CPU).
   `static_assert(sizeof(QuadInstance) == 64)` para no desincronizarse del HLSL.
   El color en `float4` por sencillez (empaquetar en RGBA8 queda como mejora).
5. **Push constants**: la matriz `view_proj` (64 bytes) + slot y offset de las
   instancias = 72 de 128 bytes. La matriz no pasa por `Frame::allocate`.
6. **Orden**: `std::stable_sort` por `layer` en `end()`; dentro de una capa se
   respeta el orden de envío.

Límite: una reserva del asignador por frame es de 1 MB como mucho, 16.384
quads de 64 bytes; si no caben, `end()` parte el lote en varios `draw` (R2d).
El asignador encadena bloques de 1 MB, así que el total por frame no tiene
tope fijo.

## UI

La UI se divide en dos partes que no conviene mezclar:

- **Render de la UI**: casi todo son rectángulos (con color, redondeados, con
  borde, con imagen) y texto. No es un tercer renderer, sino el `Renderer2D`
  con más primitivas:
  - rectángulos redondeados y bordes resueltos en el pixel shader con una
    función de distancia (SDF): el mismo quad con otros parámetros;
  - recorte (clipping) para paneles con scroll: scissor o rectángulo de recorte
    por quad;
  - texto: atlas de glifos, cada letra es un quad.
- **Librería de UI** (capa de motor): layout, widgets, foco, clics y estado.
  Consume eventos de `vitreum` y emite rectángulos al `Renderer2D`. Decidido:
  *retained* (árbol de widgets persistente), redibujado entero en cada frame, y
  no *immediate mode* (como ImGui, `if (button("OK"))` cada frame). Diseño en
  `docs/ui-design.md`.

### Decisiones de R4 (acordadas)

1. **Datos por quad**: `QuadInstance` sigue en 64 bytes; los 4 de relleno pasan a
   ser `style_index` (0 = sin estilo), que apunta a una **tabla de estilos** de
   48 bytes por registro (color de borde, rectángulo de recorte, radio y
   grosor). Quien no usa estilos no paga por ellos y un panel recortado con 200
   letras usa un solo estilo. El pixel shader lee el estilo del buffer (no viaja
   por interpoladores). En `end()` cada draw sube su propia tabla solo con los
   estilos que usa, así siempre cabe en una reserva (16.384 x 48 bytes = 768 KB).
   Descartado: agrandar el registro (los sprites pagarían datos que no usan) y
   un segundo pipeline (rompe el lote y el orden entre botones y letras).
2. **Recorte**: un rectángulo por quad, en el estilo y aplicado en el pixel
   shader. Pila `push_clip_rect(top_left, size)` / `pop_clip_rect()`; dentro de
   otro, la intersección. Como viaja con el quad, es compatible con `layer`
   (el scissor no: cortaría el lote y habría que reordenarlo también).
3. **Píxeles**: `begin_ui(frame, ancho, alto)`, con (0,0) arriba a la izquierda y
   +Y abajo. Proyección y sentido de la Y van juntos a propósito (no se pueden
   descuadrar). `y_sign` (+1 mundo, -1 UI) en las push constants: el VS lo
   calcula todo con +Y arriba y solo lo aplica al final. El mundo y la UI son
   dos lotes (dos draws).
4. **API**: `draw_rounded_rect(const RoundedRect&)`, aparte de `Quad`: `top_left`,
   `size`, `corner_radius`, `color`, `border_thickness`, `border_color`,
   textura/sampler/UV opcionales y `layer`. Un radio para las 4 esquinas y sin
   rotación, por ahora. El borde crece hacia dentro.
   Suavizado: `saturate(0.5 - d / unidades_por_pixel)`, con las unidades por
   píxel sacadas de las derivadas de la posición local
   (`length(float2(ddx(p.x), ddy(p.x)))`), que no exageran en diagonal como
   `fwidth(d)` y valen igual en píxeles que en unidades del mundo.
5. **Fuera de R4** (caben después sin rehacer nada): sombras, un radio por
   esquina, recorte redondeado.

## Renderer3D

- **Mesh**: buffer de vértices (storage, leído por vertex pulling) + buffer de
  índices + número de índices.
- **Material**, en dos niveles:
  - *tipo* de material: pipeline + shaders ("opaco con luz", "sin luz",
    "transparente");
  - *instancia*: parámetros (color base, índice de textura, rugosidad...). Con
    bindless, una instancia es una struct dentro de un storage buffer y cada
    objeto pasa el índice de su material en las push constants.
- **API**: `submit(mesh, material, transform)` acumula; al final se ordena por
  pipeline (cambiar de pipeline sí es caro) y se dibuja.
- Necesita del RHI: depth buffer (formato de profundidad,
  `TextureUsage::DepthStencil`, adjunto en `begin_rendering`, depth test en el
  pipeline).

## Lector de OBJ (hito M)

Decidido con el usuario:

- **API**: `luxel/obj.h` con `MeshData parse_obj(std::string_view texto)`,
  solo std. Recibe el texto, no una ruta (el núcleo no lee ficheros); la
  aplicación hace `Mesh(device, parse_obj(texto))`.
- **Formato**: `v`, `vt`, `vn` y `f`. Índices desde 1; negativos = desde lo
  definido hasta esa línea (`-1` = el último). Esquinas `a`, `a/b`, `a//c`,
  `a/b/c`. Caras de más de 3 lados en abanico (0-1-2, 0-2-3...). Se ignoran
  comentarios, `o`, `g`, `s`, `mtllib`, `l`, `p` y `vp` (`usemtl`, desde M5a,
  reparte las caras en partes: ver abajo); cualquier
  otra palabra clave es un error (mejor enterarse que dibujar algo raro).
- **Convenciones**: OBJ ya es +Y arriba y antihorario visto desde fuera, como
  luxel; solo la V cambia (`v' = 1 - v`: en luxel la (0,0) es la esquina de
  arriba, R1c).
- **Números** con `std::from_chars`, no `strtof`: esa depende del locale de C
  y con el sistema en español esperaría coma decimal.
- **Errores**: `std::runtime_error` con la línea ("obj línea 12: índice 9
  fuera de rango (hay 8 posiciones)").
- **Dos pasos** (`luxel_3d/src/obj_reader.h`, `detail::`):
  1. `read_obj`: texto -> `ObjData` (posiciones, UV, normales, esquinas con los
     índices en crudo y caras con su línea y lo que había definido antes).
     Solo sintaxis.
  2. `build_obj_mesh`: resuelve y valida índices, junta las esquinas con la
     misma clave (pos, uv, normal) con un `unordered_map` (un cubo de 8
     posiciones y 6 normales da 24 vértices, no 36), triangula en abanico,
     voltea la V y (M3) calcula las normales que falten: se suma, por
     POSICIÓN del fichero (no por vértice: en una costura de UV una posición
     da dos vértices), el producto vectorial SIN normalizar de cada triángulo
     que la toca (su longitud es el doble de su área: pondera por área) y se
     normaliza al final; los vértices con `vn` no se tocan ni suman. Una suma
     nula (triángulo degenerado) da (0, 1, 0).
- **Partes por material (M5a)**: `read_obj` guarda en cada `ObjFace` el
  número de su material (`ObjData::materials`, numerados en orden de primer
  uso; `""` = caras antes del primer `usemtl`; un `usemtl` sin caras no se
  apunta). `build_obj_mesh(obj, caras)` recibe las caras a procesar como
  `span` (sin valor por defecto: `parse_obj` pasa `obj.faces`): cada cara es
  independiente (sus contadores apuntan a los arrays completos), así que no se
  copian posiciones ni esquinas. `parse_obj_parts` ordena las caras por
  material con `stable_sort` (como los números siguen el primer uso, ese orden
  ES el prometido; estable = orden del fichero dentro de cada parte) y llama a
  `build_obj_mesh` con cada tramo. Con varios errores puede no salir el
  primero del fichero (las partes se procesan por material).

## Lo que le falta hoy al RHI

- ~~**Blending**~~: hecho en R1b.
- ~~**Profundidad**~~: textura en R5a; adjunto y estado del pipeline en R5b.
- ~~**Shaders incrustados**~~: hecho en R1a.

## Plan de hitos

- **R1. Cimientos.**
  - R1a (hecho): shaders incrustados en el ejecutable. Cadena de recetas en
    `luxel/CMakeLists.txt`: `.hlsl` -> `dxc` -> `.spv` ->
    `cmake/embed_spirv.cmake` -> `<nombre>_spv.h` con un
    `constexpr std::uint32_t[]` (alineado a 4, encaja con
    `span<const uint32_t>` sin casts). Desde R2a, función
    `luxel_embed_shaders(target ...)` para separar shaders del motor
    (privados) y de cada test.
  - R1b (hecho): blending configurable en `GraphicsPipelineDescriptor` con
    `BlendMode` (`Opaque`, `Alpha`, `PremultipliedAlpha`, `Additive`).
  - R1c (hecho): convención de ejes. Mundo +Y arriba (ángulo positivo =
    antihorario); NDC de luxel +Y arriba, que Vulkan cumple con viewport de
    altura negativa; UV (0,0) arriba a la izquierda; la UI usará su propia
    proyección en píxeles ((0,0) arriba a la izquierda, +Y abajo). Pendiente
    para R5: `frontFace` con el viewport invertido y rango de Z [0, 1].
- **R2. Renderer2D con batching**: quads con color, textura, rotación y capa;
  un draw por lote. Primer resultado visible; usa asignador por frame,
  bindless y cámara. Diseño en "Decisiones de R2".
  - R2a (hecho): función CMake `luxel_embed_shaders(<target> <.hlsl...>)`
    (`luxel/cmake/luxel_shaders.cmake`); cada target
    compila e incrusta sus propios shaders (los de `test_1` y `test_deferred`
    pasan a `tests/shaders/`; `luxel` se queda sin shaders).
  - R2b (hecho): biblioteca `luxel_2d` (`luxel_2d/`) y `Renderer2D` con
    `begin`/`draw_quad`/`end`. Salió completo de una vez: color, textura,
    sampler, UVs y rotación. `test_1` dibuja rectángulos de color, un sprite
    girando y un rectángulo semitransparente en un solo draw.
  - R2c (hecho): pruebas a fondo en `test_1`: 10.000 quads girando en un
    lote (0,87 ms de CPU en Debug), hoja de sprites animada recortada por UV y
    comparación `Nearest`/`Linear` (el borde de 1 píxel entre celdas evita el
    "bleeding" del filtrado lineal). Recursos de los tests en `tests/assets/`
    (sin versionar). Ventana "Iria": fondo + personaje animado desde una hoja
    de sprites real (correr, idle, saltar) en un solo lote.
  - R2d (hecho): orden por capa (`stable_sort` de índices solo si hace falta)
    y lotes partidos en draws de 16.384 quads. Para que partir sirva de algo,
    el asignador por frame del RHI crece por bloques de 1 MB (cada uno con su
    hueco bindless); `k_frame_allocation_max_size` es el máximo de una
    reserva. Test sin GPU en `tests/test_renderer2d`.
  - Con esto R2 queda completo.
- **R3. Texto**: primero fuente bitmap (imagen con los caracteres en rejilla);
  más adelante, rasterizar TTF a mano (hito de aprendizaje, como el PNG).
  - R3a (hecho): `BitmapFont` en `luxel_2d` (atlas RGBA8 en rejilla de celdas
    iguales + avance por glifo, recibido ya generado: luxel_2d no lee
    ficheros ni sabe de GDI) y `Renderer2D::draw_text` (UTF-8, un quad por
    letra en el mismo lote, '\n', `measure` para alinear). El atlas de prueba
    lo genera `test_1` con GDI de Win32 a partir de una fuente del sistema
    (Latin-1, 32-255). HUD en la ventana de Iria.
  - Pendiente de R3: kerning, mipmaps para tamaños muy pequeños y, como hito de
    aprendizaje, rasterizar TTF a mano en vez de usar GDI.
- **R4. Primitivas de UI** (hecho): rectángulos redondeados con SDF, bordes,
  recorte. Diseño en "Decisiones de R4". Después, librería de UI mínima con
  input.
  - R4a (hecho): `begin_ui` (lote en píxeles, +Y abajo) y `draw_text` en ese
    espacio. El HUD de Iria pasa a píxeles.
  - R4b (hecho): tabla de estilos y `draw_rounded_rect` con radio (SDF). El
    registro de estilo empieza en 16 bytes y crece con R4c (32) y R4d (48).
  - R4c (hecho): borde con grosor y color, también con relleno transparente.
  - R4d (hecho): recorte con pila. Los quads de fuera ni se envían y solo los
    que corta el borde llevan el recorte en su estilo. Demo: lista que se
    desplaza en un panel, con recortes anidados.
  - Con esto R4 queda completo.
- **R5. 3D**: depth buffer, `Mesh`, materiales, una luz direccional. Después,
  carga de modelos (OBJ a mano; glTF necesita un parser de JSON: hecho en el hito J,
  `docs/json-design.md`). Decisiones: la textura de profundidad es de la aplicación (sirve igual
  para render a textura y sombras; se rehace al redimensionar, la destrucción
  diferida lo cubre) y la cara frontal es la antihoraria vista desde la cámara
  en el NDC de luxel. `perspective` ya da Z en [0, 1] y +Y arriba.
  - R5a (hecho): textura de profundidad. `TextureUsage::DepthAttachment` (sin
    datos ni hueco bindless), validación de la API aparte del backend
    (`texture_validation.*`) y soporte del formato comprobado por la GPU
    (D24S8 no existe en AMD: usar D32).
  - R5b (hecho): `RenderingDescriptor` con `Texture* depth` y `clear_depth`;
    barrera de profundidad (una sola textura para dos frames en vuelo: esperar
    a la escritura del frame anterior en early/late fragment tests, desde
    `Undefined`); en el pipeline `depth_format`, test/escritura con `CompareOp`
    y `CullMode` (`frontFace` interno, según el contrato). `bind_pipeline`
    exige que el `depth_format` del pipeline sea el de la pasada. Comprobado
    con la validación de sincronización (hacen falta `VALIDATE_SYNC` y
    `SYNCVAL_SUBMIT_TIME_VALIDATION`).
    Los pipelines de `Renderer2D` no tienen profundidad: el HUD sobre el 3D va
    en otra pasada (resuelto en R5d con `LoadOp::Load`).
  - R5c (hecho): `Camera3D` con vista = Rz(-alabeo) · Rx(-cabeceo) ·
    Ry(-guiñada) · T(-posición), la inversa de cámara = T · Ry · Rx · Rz
    (la guiñada gira alrededor del Y del mundo, el cabeceo alrededor del X de
    la cámara y el alabeo alrededor de la dirección en la que mira).
    `FlyCameraController` con los signos de `rotateY` y `rotate` con el
    cabeceo limitado a `k_max_pitch`. Tests 8-13 en `test_cameras`.
  - R5d (hecho): cubo girando en una ventana de `test_1` (24 vértices, 36
    índices, vertex pulling, MVP en push constants, profundidad rehecha al
    redimensionar, `FlyCameraController`). `frontFace = eCounterClockwise`
    confirmado: con el cubo parado, `Back` da la misma imagen que `None` píxel a
    píxel y `Front` enseña el interior. HUD sobre el 3D con una segunda pasada:
    `LoadOp::Load` en `RenderingDescriptor::color_load` y una barrera de color
    en cada `begin_rendering` (la validación de sincronización no la exige
    entre pasadas del mismo command buffer, pero la especificación sí).
  - R5e (hecho): luz direccional en el cubo de `test_1`. Dos matrices ya no
    caben en 128 bytes de push constants: MVP, matriz de normales y luz van en
    `Frame::allocate` (176 bytes) y las push constants (12) dicen dónde.
    `Matrix4x4::Transposed()`; matriz de normales = inversa traspuesta del
    modelo (con escala no uniforme el modelo tumba las normales; con una
    rotación pura da lo mismo). En el VS la normal es una dirección (3x3, sin
    traslación); en el PS se normaliza otra vez (la interpolación y la escala
    cambian su longitud: sin normalizar, estirar el cubo cambiaba su brillo),
    albedo sRGB -> lineal con `pow(c, 2.2)` y Lambert + ambiente. Teclas N
    (estirar x2 en X) y L (girar la luz). Test 14 de `test_cameras`.
  - R5f: biblioteca `luxel_3d` con `Mesh`, `Material` (tipo = pipeline,
    instancia = struct en storage buffer) y `Renderer3D`
    (`begin`/`submit`/`end`, ordenado por pipeline). Decidido: un solo
    formato de vértice (`Vertex3D`: posición, normal, UV = 32 bytes, por
    vertex pulling), índices `uint32`, materiales con
    `Renderer3D::create_material` -> `MaterialHandle` (tabla en CPU subida
    entera por frame; cada objeto lleva su número en las push constants),
    tipos `Lit` y `Unlit`, un `ObjectRecord` por objeto (modelo + matriz de
    normales calculada en CPU + material), un `draw_indexed` por objeto
    (instancing fuera de R5f) y orden estable por pipeline y malla.
    - R5f-1 (hecho): `luxel_3d/` con `Vertex3D`, `MeshData` (CPU, se prueba
      sin GPU) y `Mesh` (GPU, solo movible, valida antes de crear buffers);
      `make_cube` (caras calculadas desde normal/derecha/arriba, con UV) y
      `make_sphere` (esfera UV con costura y sin los triángulos de área 0 de
      los polos). `tests/test_renderer3d` (área y volumen con signo para
      comprobar que la malla está cerrada y mira hacia fuera) y caso 36 de
      `test_deferred`.
    - R5f-2 (hecho): `Renderer3D` con material `Lit` de un color; `CubeScene`
      lo usa. `FrameData` (vista-proyección y luz) una vez por lote,
      `ObjectRecord` (modelo, matriz de normales y color lineal, calculados en
      `submit`) por objeto, subidos en trozos de 1 MB; push constants con
      slot y offset de cada uno (los shaders suman SIEMPRE el offset de su
      reserva) y un `draw_indexed` por objeto, sin volver a enlazar índices si
      la malla se repite. Caso 37 de `test_deferred`.
    - R5f-3 (hecho; R5 completo): materiales `Lit`/`Unlit` con color,
      textura (`_SRGB` si es de color: sin `pow` en el PS) y `uv_scale`, en
      una tabla subida entera por lote; `MaterialHandle{}` = Lit blanco.
      Orden estable por (pipeline, malla) con `detail::order_draws`; un
      cambio de pipeline por tipo. Casos 5-6 de `test_renderer3d` y 38 de
      `test_deferred`.
- **M. Mallas de fichero (OBJ)**, en `luxel_3d`. Detalles en "Lector de OBJ".
  - M1 (hecho): `read_obj`, texto -> `ObjData` en crudo (sintaxis, números con
    `from_chars`, errores con línea). Casos 7 y 8 de `test_renderer3d`.
  - M2 (hecho, escrito por el usuario): `build_obj_mesh`: índices a base 0 con
    su rango ("no viene" = máximo de `uint32_t`), esquinas repetidas juntadas
    con `unordered_map` y un hash propio (×31 por campo: el orden cuenta),
    abanico y V volteada. Casos 9-12 de `test_renderer3d`.
  - M3 (hecho, escrito por el usuario): normales que faltan, suavizadas POR
    POSICIÓN (una costura de UV no deja línea en la luz), ponderadas por área
    y normalizadas sin umbral absoluto. Casos 13-18 de `test_renderer3d`.
  - M4 (hecho; `fit_model` escrita por el usuario): Suzanne, la tetera de
    Utah y la vaca de Keenan Crane (de `alecjacobson/common-3d-test-models`,
    en `tests/assets/`, sin versionar) en la escena 3D de `test_1`. La
    aplicación lee el fichero (`obj_model.*`), `parse_obj` + `Mesh`, y
    `fit_model` los deja del mismo tamaño, centrados y apoyados en el suelo
    (`M = escala * traslación`). Tecla O y HUD con nombre, vértices e índices
    o el error con su línea. Caso 15 de `test_cameras`.
  - Con esto el hito M queda completo. Fuera, para más adelante: `.mtl`,
    varios objetos por fichero como mallas separadas, elegir el fichero
    desde `test_1`.
  - M5 (en curso): OBJ por material, para la vegetación de Quaternius
    (corteza opaca, hojas recortadas por alfa y vistas por las dos caras).
    - M5a (hecho; `parse_obj_parts` escrita por el usuario): `usemtl` reparte
      las caras; `parse_obj_parts(texto)` -> `vector<ObjPart>` {material,
      malla}, una parte por material en orden de primer uso, sin partes
      vacías, cada una con sus vértices, índices desde 0 y normales solo de
      sus caras. Casos 20-22 de `test_renderer3d` (el 22, con los OBJ de
      Quaternius).
    - M5b (hecho): `MaterialDescriptor::two_sided`. Cuatro pipelines (tipo x
      culling `Back`/`None`), número = tipo * 2 + two_sided, también clave de
      orden. El PS Lit voltea la normal por detrás con `SV_IsFrontFace` (mismo
      criterio que el culling). Caso 44 de `test_deferred`.
    - M5c (hecho): `NatureLibrary` en `games/iria25d/src/nature.*` (una
      malla y un material por parte; material por nombre, textura
      `Textures/<material>.png`, hojas y flores de dos caras con recorte por
      alfa) y `Game::scatter_vegetation()` (semilla fija): tres filas de
      árboles, arbustos, flores y hierba alrededor del camino.
    - M5d (hecho): recorte por alfa con mipmaps. Los PS comparan con el umbral
      `alfa * (1 + nivel_de_mip * 0,25)` (`CalculateLevelOfDetail`): los
      niveles altos promedian el alfa y, sin compensar, las copas lejanas se
      quedaban sin hojas. Con esto M5 queda completo.
- **G. Juego "Iria 2.5D"** (`games/iria25d/`). Un juego pequeño sobre el
  motor para que sea él quien diga qué falta (y qué necesita la R6), en vez de
  inventarlo. Iria (sprite 2D) avanza en X por un mundo 3D con algo de
  profundidad en Z; cámara de lado que la sigue.
  - G1 (hecho): esqueleto. Proyecto propio (CMake comentado), `Game` con
    `update`/`render` sin saber de ventanas, suelo, árboles, rocas y los OBJ
    del hito M de decorado a distintas Z, Iria provisional como un bloque,
    cámara que la sigue con un retraso independiente de los FPS y HUD. El
    bucle principal (`main.cpp`) lo escribió el usuario.
  - G2a (hecho): en `luxel_3d`, `alpha_cutoff` en el material (descartar
    por alfa final, con `shaderDemoteToHelperInvocation`), `UvRect` por
    envío (celda de una hoja; `min.x > max.x` voltea) y `make_quad`.
    Pendiente: un pipeline aparte para los recortados si el early-Z
    perdido llega a notarse.
  - G2b (hecho; G2 completo): Iria como sprite en el juego, con lo que
    sigue. Comprobado con capturas: recortada, detrás de la vaca y delante
    de los árboles, volteada y con una sombra que dice su profundidad.
  - G3a (hecho): fondo pintado del bosque en una pasada 2D previa al mundo
    3D, con parallax (`place_background`: cover + zoom 1,3, desplazado según
    la x de la cámara). Test nuevo `tests/test_iria25d`.
  - G3b (hecho; G3 completo): niebla por distancia en `luxel_3d` (`Fog` en
    un `begin` con `Camera3D`, distancia real en el mundo calculada en el PS,
    `1 / (end - start)` precalculado; 0 = apagada). En el juego, del color del
    horizonte del fondo: el final del suelo se funde con el bosque pintado.
  - Diseño del G2 (como se planteó): `Renderer2D` no tiene profundidad
    (Iria no podría quedar detrás de la vaca), así que va como un quad de
    `Renderer3D`. Le falta a `luxel_3d`: recorte por alfa (descartar el píxel
    si alfa < umbral; sin ordenar nada, a diferencia de la transparencia de
    verdad) y elegir un trozo de la textura por envío (la celda de la
    animación; hoy el material solo tiene `uv_scale`). Animaciones con
    `IriaController` (de `test_1`) y mirar a la izquierda volteando la U.
  - Después (por decidir): colisiones sencillas con el decorado, Elia,
    recursos generados con IA (informe aparte de la sesión de investigación).
- **R6. Capa de motor**: `Scene`, entidades y componentes. Va al final a
  propósito: con renderers que funcionen se sabe qué necesita la escena.

## Aparcado a propósito

Tienen sentido, pero cuando aparezca el problema que resuelven: render graph,
ECS "de verdad", rendering dirigido por GPU (draws indirectos), PBR. Del RHI:
asignaciones dedicadas y `trim()` periódico (hito 8), y recortar los bloques
sobrantes del asignador por frame tras un pico (R2d).
