# Lector de glTF 2.0 (hito GL)

Cargador de glTF 2.0 propio para `luxel_3d`, sin librerías de terceros (ni cgltf
ni tinygltf). Lee `.gltf` (JSON + `.bin` + imágenes) y `.glb` (todo en uno), que
son los formatos que ya admite `tools/level_editor` (con el `GLTFLoader` de
three.js) y que usarán los niveles de G4. El JSON lo lee `luxel_json` (hito J).

## Decisiones (acordadas)

- **El núcleo no lee ficheros.** Recibe los bytes del `.gltf` o del `.glb` (se
  distinguen por el número mágico `glTF` del principio) y, para lo que esté en
  otro fichero, llama a un callback de la aplicación:

  ```cpp
  using LoadExternal = std::function<std::optional<std::vector<std::byte>>(std::string_view uri)>;
  ```

  El callback recibe la URI ya sin escapes `%XX` (`"Box%200.bin"` -> `"Box 0.bin"`)
  y devuelve los bytes o `nullopt` si no existe. Las URI `data:...;base64,...`
  las decodifica el propio núcleo (no llaman al callback).
- **Las imágenes no se decodifican aquí**: el núcleo no sabe de PNG. Devuelve
  cada imagen como sus bytes (si viene dentro del `.glb` o en una URI `data:`) o
  como su URI (si es un fichero aparte); la aplicación la abre con `stb_image` y
  crea la textura.
- **Salida solo de CPU** (se prueba sin GPU), parecida a `parse_obj_parts`: una
  malla (`MeshData`) por primitiva con su número de material; materiales,
  texturas, imágenes y samplers como datos; nodos con su matriz y una función
  que aplana la escena en pares (malla, matriz del mundo). Quien sube a la GPU y
  crea los `MaterialHandle` es la aplicación (como `NatureLibrary` con los OBJ).
- **Materiales**, lo que encaja con `Renderer3D`:
  `pbrMetallicRoughness.baseColorFactor` -> `base_color` (glTF lo da ya en
  LINEAL; `MaterialDescriptor::base_color` es sRGB: hay que convertir),
  `baseColorTexture` -> `base_texture` (sRGB), `alphaMode` `MASK` +
  `alphaCutoff` (0,5 por defecto) -> `alpha_cutoff`, `doubleSided` ->
  `two_sided`. `BLEND` se dibuja como opaco y queda marcado (el renderer aún no
  tiene transparencia).
- **Convenciones**: glTF es +Y arriba, mano derecha, metros y caras frontales
  antihorarias, como luxel. Su UV ya tiene la (0, 0) arriba a la izquierda de la
  imagen: **no se voltea la V** (en OBJ sí).
- **Normales que falten**: la especificación pide normales PLANAS (cada
  triángulo la suya), así que los vértices se separan por triángulo. Es lo
  contrario que el M3 del OBJ (suavizadas por posición).
- **Errores**: `std::runtime_error` con la ruta dentro del JSON:
  `gltf: accessors[3]: se sale de su bufferView (...)`. Lo que no entendemos se
  rechaza (mejor enterarse que dibujar algo raro):
  - `extensionsRequired` con cualquier extensión (Draco y meshopt, que el editor
    sí admite, quedan fuera);
  - accessors `sparse`, primitivas que no sean triángulos (`mode` 4).
  Lo opcional que no usamos se ignora sin avisar: `COLOR_0`, `TEXCOORD_1` y
  siguientes, `TANGENT`, `KHR_texture_transform` (si no es obligatoria),
  animaciones, pieles, cámaras y luces.
- **Por dentro, `detail::`** (`luxel_3d/src/gltf_*.{h,cpp}`), solo std +
  `luxel_json`: `luxel_3d` enlaza con `luxel_json` en PRIVADO; la cabecera
  pública `luxel/gltf.h` no ve el JSON.

## Sub-hitos

- **GL1: contenedor y datos.** `.glb` (cabecera de 12 bytes y trozos `JSON` y
  `BIN`), base64 de las URI `data:`, `%XX` de las URI relativas, `buffers` por
  callback, `bufferViews` y `accessors` validados (tipos de componente,
  `normalized`, `byteStride`, que nada se salga), y lectura de un accessor como
  `float` o como índices `uint32`. Test nuevo `tests/test_gltf` (sin GPU), con
  bytes hechos a mano y los modelos de Khronos si están.
- **GL2: mallas.** Primitivas -> `MeshData` (`POSITION` obligatorio, `NORMAL`,
  `TEXCOORD_0`), índices u8/u16/u32 o ninguno (0..n-1), normales planas si
  faltan.
- **GL3: materiales, texturas, imágenes y samplers.**
- **GL4: nodos.** TRS (`translation`, `rotation` como cuaternión,
  `scale`) o `matrix`, jerarquía, escena por defecto (`scene`, o la 0), ciclos
  detectados; `instances()` = la escena aplanada.
- **GL5: en el juego.** Cargarlo en `games/iria25d` (o `test_1`): resolver
  ficheros, decodificar imágenes con stb, texturas sRGB, materiales; comprobado
  con capturas.

## Modelos de prueba

En `tests/assets/gltf/` (sin versionar), de
[KhronosGroup/glTF-Sample-Assets](https://github.com/KhronosGroup/glTF-Sample-Assets):
`Box` (`.gltf` + `.bin` y `.glb`), `BoxEmbedded` (el `Box.gltf` con el buffer en
una URI `data:`), `BoxTextured` (`.gltf` + `.bin` + PNG y `.glb`), `Duck`
(ídem), `OrientationTest.glb` y `AlphaBlendModeTest.glb`. Las licencias de cada
uno están en su carpeta del repositorio de Khronos.

## GL1 en detalle

Ficheros (`luxel_3d/src/`):

| Fichero | Qué es |
|---|---|
| `gltf_document.h` | `detail::`: `GltfDocument`, `BufferView`, `Accessor`, `ComponentType`, `gltf_error`, y las funciones de abajo |
| `gltf_container.cpp` | `split_glb` (trozos del `.glb`), `decode_data_uri`, `decode_uri_percent` |
| `gltf_base64.cpp` | `decode_base64` (escrita por el usuario) |
| `gltf_document.cpp` | `read_gltf_document`: JSON, `asset`, `extensionsRequired`, `buffers`, `bufferViews`, `accessors` |
| `gltf_accessor.cpp` | `read_accessor_floats`, `read_accessor_indices` |
| `gltf_element.cpp` | `read_element` (escrita por el usuario): un elemento con `byteStride` y `normalized` |
| `gltf_json.h/.cpp` | ayudantes para leer el JSON (`optional_index`, `optional_string`...): lanzan si la clave está pero es de otro tipo |

Reglas de validación (de la especificación):

- `.glb`: `magic` = `0x46546C67` ("glTF"), `version` = 2, `length` <= tamaño
  del fichero (se usa solo hasta ahí). Trozos de 8 bytes de cabecera (longitud,
  tipo) alineados a 4; el primero TIENE que ser `JSON` (`0x4E4F534A`); el
  segundo, si es `BIN` (`0x004E4942`), es el `buffer` 0 sin `uri`; los trozos de
  tipo desconocido se saltan.
- `asset.version` empieza por `"2."`; `asset.minVersion`, si viene, es `"2.0"`.
- `buffers[i]`: `byteLength` >= 1; sin `uri` solo el 0 y solo en un `.glb` con
  trozo `BIN` (que puede traer hasta 3 bytes de relleno de más); los bytes
  obtenidos tienen que llegar a `byteLength` (lo que sobre se recorta).
- `bufferViews[i]`: `buffer` válido, `byteOffset` (0 por defecto) +
  `byteLength` <= el buffer; `byteStride`, si viene, de 4 a 252 y múltiplo de 4.
- `accessors[i]`: `componentType` 5120 (i8), 5121 (u8), 5122 (i16), 5123 (u16),
  5125 (u32) o 5126 (float); `type` SCALAR, VEC2, VEC3, VEC4, MAT2, MAT3, MAT4;
  `count` >= 1; `normalized` solo con i8/u8/i16/u16; `byteOffset` múltiplo del
  tamaño de la componente; stride = `byteStride` del view o, si no hay, el
  tamaño del elemento, y tiene que ser >= el tamaño del elemento; el último
  elemento acaba dentro del view (`byteOffset + stride * (count - 1) +
  tamaño_elemento <= byteLength`); sin `bufferView` = todo ceros; `sparse` =
  error.
- Lectura como `float` (`read_accessor_floats`): enteros normalizados a [0, 1]
  (`c / 255`, `c / 65535`) o [-1, 1] (`max(c / 127, -1)`, `max(c / 32767, -1)`);
  sin normalizar, el valor entero tal cual. Las matrices (MAT*) no se leen así
  (tienen relleno por columnas con componentes de 1 y 2 bytes).
- Lectura como índices (`read_accessor_indices`): SCALAR, u8/u16/u32, sin
  `normalized`; se lee el entero directamente (un `float` no representa todos
  los `uint32`).

## GL2 en detalle

API pública en `luxel/gltf.h`: `gltf::Primitive { MeshData mesh; optional<uint32_t>
material; }`, `gltf::Mesh { name, primitives }`, `gltf::Model { meshes }` (crecerá en
GL3 y GL4) y `gltf::load_gltf(bytes, load)`. Por dentro, `luxel_3d/src/gltf_mesh.cpp`
(`detail::read_meshes`, `detail::make_flat_shaded`). Escrito por el asistente.

- `mode` (4 por defecto) distinto de 4 = error. Tiras y abanicos (5, 6) se podrían
  convertir; puntos y líneas no son para `Renderer3D`.
- `attributes` obligatorio, `POSITION` obligatorio (VEC3 float). `NORMAL`: VEC3
  float. `TEXCOORD_0`: VEC2 float, o u8/u16 normalizados. Otro formato = fichero
  roto (error). Todos con el mismo `count` que `POSITION`.
- `indices`: SCALAR u8/u16/u32, múltiplo de 3 y cada uno < número de vértices. Sin
  `indices`: 0, 1, 2... y el número de vértices tiene que ser múltiplo de 3.
- `material`: índice válido en `materials` (se comprueba ya con el tamaño del array,
  aunque los materiales se leen en GL3). Sin él, `nullopt` = el material por defecto.
- Una `mesh` sin `primitives` (o con el array vacío) es un error; `name` opcional.
- Normales: si vienen, tal cual (la especificación las exige de longitud 1 y el PS
  normaliza igual). Si no, `make_flat_shaded`: separa los vértices por triángulo
  (3 por triángulo, índices 0, 1, 2...) y pone a cada uno la normal de su plano,
  calculada en `double`; sin área, (0, 1, 0).
- UV sin voltear. Posiciones en el espacio de la malla (sin la matriz de su nodo).

Pruebas (`tests/test_gltf`): 8 primitivas a mano (atributos, índices u8/u16/u32 o
ninguno, sin UV, material y nombre); 9 normales planas (cuadrado compartido -> 6
vértices +Z, triángulo al revés -> -Z, sin área -> (0, 1, 0), diminuto sin perder
longitud, y por `load_gltf`); 10 errores (19); 11 Khronos: las 5 versiones de Box y
BoxTextured con 24 vértices, 36 índices y volumen con signo 1 (miran hacia fuera),
Duck, OrientationTest y AlphaBlendModeTest con normales de longitud 1.

## GL3 en detalle

API pública en `luxel/gltf.h` (escrito por el asistente): `gltf::Material` (`name`,
`base_color` LINEAL tal cual, `base_texture` = número de textura, `alpha_mode`
`Opaque`/`Mask`/`Blend`, `alpha_cutoff` 0,5 por defecto, `double_sided`),
`srgb_base_color(material)`, `gltf::Texture` (`image` y `sampler`, los dos
opcionales), `gltf::Image` (`uri` de un fichero aparte, ya sin `%XX`, o `data` con
los bytes del PNG/JPEG si venía en un `bufferView` o en una URI `data:`;
`mime_type`), `gltf::Sampler` (`mag_filter`, `min_filter` y `mip_filter` opcionales
= decide la aplicación; `wrap_s`/`wrap_t` `Repeat`, `ClampToEdge` o
`MirroredRepeat`) y `Model::warnings`. Por dentro, `src/gltf_material.cpp`;
`load_gltf` pasó a `src/gltf_model.cpp`.

- **Color**: `baseColorFactor` son 4 números en [0, 1] y glTF los define en lineal.
  `srgb_base_color` usa `pow(c, 1 / 2,2)`, la inversa EXACTA de lo que hace
  `Renderer3D` al revés (`pow(c, 2,2)`), no la curva sRGB por tramos: así el
  renderer recupera el color lineal del fichero.
- **Textura base**: `index` obligatorio y válido. Con `texCoord` distinto de 0 (solo
  leemos `TEXCOORD_0`) la textura no se pone y se avisa. `KHR_texture_transform`
  se ignora con aviso (si fuera obligatoria, `extensionsRequired` ya habría
  rechazado el fichero).
- **`alphaMode`**: `OPAQUE` (por defecto), `MASK` o `BLEND` (este con aviso: se
  dibuja opaco); otro valor = error. `alphaCutoff` >= 0.
- **Imágenes**: `uri` o `bufferView`, uno de los dos; con `bufferView`, `mimeType`
  obligatorio. En una URI `data:` sin `mimeType`, se toma el de la cabecera
  (`data:image/png;base64,...`). No se decodifican ni se comprueba la firma.
- **Texturas** sin `source` (imagen en una extensión: KTX2, WebP): aviso.
- **Samplers**: `minFilter` junta dos cosas (el filtro dentro de un nivel y entre
  mipmaps): 9728/9729 = sin mipmaps, 9984-9987 = las cuatro combinaciones.
  `luxel::SamplerDescriptor` no tiene `MirroredRepeat`: lo decidirá la aplicación
  (GL5).
- Lo demás del PBR (metálico, rugosidad, normal, oclusión, emisivo) se ignora sin
  avisar: `Renderer3D` no tiene dónde ponerlo.

Pruebas (`tests/test_gltf`): 12 materiales a mano (por defecto, completo, sRGB,
avisos, texturas, las tres formas de imagen, samplers) y los seis `minFilter`; 13
errores (20); 14 Khronos (BoxTextured y Duck con la imagen fuera en `.gltf` y dentro
en `.glb` con firma PNG; los cortes de AlphaBlendModeTest, su aviso de `BLEND` y sus
3 JPEG + 1 PNG; los colores de OrientationTest).

Trampa vista: en `"vac\xC3\xADa"` la `a` es una cifra hexadecimal más y el escape se
come los dos caracteres (`\xADa`, "fuera de rango"): hay que partir el literal
(`"vac\xC3\xAD" "a"`).

## GL4 en detalle

API pública en `luxel/gltf.h` (escrito por el asistente): `gltf::Node` (`name`,
`local` = `math::Matrix4x4` respecto al padre, `mesh` opcional, `children`),
`gltf::Scene` (`name`, nodos raíz), `Model::nodes`, `Model::scenes`, `Model::scene`
(la escena por defecto, si el fichero la dice), `gltf::Instance { mesh, world, node }`,
`gltf::instances(model, root = identidad)` y `gltf::rotation_from_quaternion(x, y, z, w)`.
Por dentro, `src/gltf_node.cpp` (`detail::read_nodes`, `detail::read_scenes`).

- **Matriz local**: `matrix` (16 números, por columnas como luxel: se copia tal cual)
  o `T * R * S` con `translation`, `rotation` (cuaternión x, y, z, w; se normaliza
  porque los exportadores lo dejan casi unitario; longitud 0 = error) y `scale`.
  Mezclar `matrix` con TRS = error. Sin nada, identidad.
- **Cuaternión -> matriz**: la fórmula de siempre, escrita por columnas. Comprobado
  contra `rotateX/Y/Z` (mano derecha, positivo = antihorario mirando desde el lado
  positivo del eje).
- **Árboles**: cada nodo tiene como mucho un padre (dos padres, o el mismo hijo
  repetido, = error) y no hay ciclos. Para los ciclos se sube de padre en padre
  marcando los nodos que ya llegan a una raíz, así cada nodo se visita una vez
  (O(N)). Trampa vista: subir hasta arriba desde CADA nodo es O(N²) y una cadena de
  100.000 nodos tardaba 30 s.
- **Escenas**: sus nodos tienen que existir y ser raíces. `scene`, si viene, válido.
- **`instances`**: qué escena: `scene`; si no, la 0; sin escenas, todas las raíces;
  sin nodos, cada malla en el origen. Recorrido en profundidad con pila propia (sin
  recursión: una cadena larga no desborda la pila), padre antes que hijos y hermanos
  en el orden del fichero; `world = root * ... * padre * local`. Solo salen los
  nodos con malla.
- Se ignoran `camera`, `skin`, `weights` y las animaciones.

Pruebas (`tests/test_gltf`): 15 cuaterniones (contra `rotateX/Y/Z` en 4 ángulos, 90°
en Y y 120° alrededor de (1,1,1)); 16 nodos a mano (TRS aplicado a puntos, `matrix`,
jerarquía, las tres formas de elegir escena, matriz raíz, cuaternión casi unitario,
cadena de 100.000 nodos); 17 errores (16); 18 Khronos (Box: la matriz de su nodo
raíz es `rotateX(-90°)` y el cubo colocado sigue con volumen 1; Duck, OrientationTest,
AlphaBlendModeTest y BoxTextured sin espejos, determinante > 0).

## GL5 en detalle (hito GL completo)

En `games/iria25d` (escrito por el asistente): `src/gltf_library.*` (`GltfLibrary`,
como `NatureLibrary` de M5c) y `load_texture_from_memory` en `src/image_loading.*`.

- `GltfLibrary::load("gltf/Duck/Duck.glb")` (relativa a `tests/assets`, cacheada por
  ruta; no lanza: si falla, aviso por consola y `nullptr`) lee el fichero, da a
  `load_gltf` un `LoadExternal` que lee `carpeta del .gltf / uri` (ruta construida
  desde `u8string`: las URI son UTF-8) e imprime los `warnings`.
- **Samplers**: uno de luxel por cada uno del fichero; lo que no dice, lineal
  trilineal con anisotropía x8 (también el de las texturas sin sampler).
  `MirroredRepeat` -> `Repeat` con aviso (luxel no lo tiene).
- **Texturas**: solo las que usa algún material, una vez cada una; la imagen, de
  sus bytes (`.glb` o `data:`) o leyendo su `uri`, con `stbi_load_from_memory`, en
  `R8G8B8A8_SRGB` (el color base de glTF va en sRGB) y con mipmaps salvo que el
  `minFilter` diga que no.
- **Materiales**: `Lit`, `srgb_base_color`, la textura y el sampler, `alpha_cutoff`
  con `MASK` (recortado a [0, 1], lo que admite `Renderer3D`) y `two_sided` con
  `doubleSided`. Primitiva sin material = `MaterialHandle{}` (blanco con luz, que es
  también el material por defecto de glTF).
- **Colocación**: `instances(gltf)` se guarda al cargar; `GltfModel::min/max` es la
  caja de la escena YA colocada por sus nodos, y `GltfLibrary::fit(modelo, tamaño)`
  centra en X/Z, apoya en y = 0 y escala el lado más largo (como `fit_model` con los
  OBJ). `submit(renderer, modelo, matriz)` envía cada primitiva con
  `matriz * world`.

En el juego, al fondo del camino y a la vista desde el principio: el pato (textura
dentro del `.glb`), BoxTextured en `.gltf` (`.bin` y PNG aparte, matriz del nodo
raíz), OrientationTest (13 nodos con giros) y AlphaBlendModeTest (recorte por alfa).
La vegetación los esquiva. Comprobado con capturas: el logo de la caja sale derecho
(sol arriba a la izquierda: la V sin voltear es correcta), en OrientationTest la
cara +X es la roja, la +Y la verde y la +Z la azul, y los paneles de recorte de
AlphaBlendModeTest se llenan menos cuanto mayor es el corte; sin avisos de
validación; el único aviso de glTF es el del panel `BLEND`.

## Pendiente

- Transparencia (`BLEND`) en `Renderer3D`; `MirroredRepeat` en el sampler de luxel.
- `TEXCOORD_1`, `COLOR_0`, `KHR_texture_transform`, mapas de normales y el resto del
  PBR; tiras y abanicos (`mode` 5 y 6); accessors `sparse`.
- Animaciones y pieles (no hay esqueletos en el motor).
- Draco y meshopt (los admite el editor de niveles con three.js; aquí son error).
- G4: los niveles de `tools/level_editor` con `.gltf`/`.glb` usan esta biblioteca
  (el editor coloca el modelo con su origen tal cual, sin `fit`).
