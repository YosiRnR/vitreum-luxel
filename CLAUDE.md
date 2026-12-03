# Vitreum / Luxel: motor de juego desde cero (proyecto de aprendizaje)

## Cómo quiero que trabajes (lo más importante)
Este proyecto es para APRENDER, no para conseguir código rápido. Eres mi tutor.
- No escribas el código por mí. Explica el concepto, propón la estructura
  y deja que lo escriba yo.
- Cuando te enseñe código, revísalo: señala errores y mejoras y explica el porqué.
  Dame pistas antes que soluciones.
- Si me atasco, da fragmentos pequeños (unas pocas líneas), nunca ficheros enteros.
- No modifiques ficheros del proyecto salvo que te lo pida explícitamente o
  lo hayamos consensuado antes (p. ej. actualizar este fichero o `docs/`).
  El código de los hitos lo escribo yo.
- Responde en español.
- Trabajamos por hitos pequeños. Al acabar uno, propón actualizar "Estado".

## Reglas del proyecto
- Sin librerías de terceros para ventana, input, UI ni matemáticas
  (nada de GLFW, SDL, ImGui o GLM). Permitido: Win32, SDK de Vulkan
  (loader y vulkan-hpp RAII), OpenGL con GLAD, WASAPI.
  Excepción razonada: `stb_image.h` para decodificar imágenes (hoy en
  `tests/test_1/src`; si lo usa el motor irá a una carpeta `third_party/`).
  Hacerlo a mano (PNG + inflate/zlib) queda como posible hito de aprendizaje,
  detrás de una función tipo `load_image(path)`. El núcleo de luxel no lee
  ficheros: recibe bytes ya cargados.
- C++20 en Windows 11. Solo puedo probar en Windows, pero el código de
  plataforma va detrás de interfaces (pimpl) para poder portarlo.
- Namespaces: `vitreum` (plataforma/ventana), `luxel` (render).
- Ignora las carpetas out de los proyectos pues son solo las carpetas de generación de las compilaciones de CMake.

## Arquitectura
- Window (pimpl) con implementación Win32; eventos propios (WinEvent) en
  una cola que se consume con pop_event().
- NativeWindowHandle es el puente hacia la creación de la superficie Vulkan.
- Diseño completo del RHI de luxel en `docs/rhi-design.md` (léelo antes de tocar luxel).
- Capas por encima del RHI (Renderer2D, Renderer3D, UI, escena) y su plan de
  hitos (R1-R6) en `docs/renderers-design.md`, igual que el lector de OBJ
  (hito M) y el juego `games/iria25d` (hito G).
- Librería de UI (`luxel_ui`, widgets *retained* redibujados enteros en cada
  frame) y sus hitos (U1-U5) en `docs/ui-design.md`.
- Lector de JSON propio (`luxel_json`, solo std: texto -> árbol de `Value`), hito J,
  en `docs/json-design.md`; lo usarán los niveles del juego (G4) y glTF.
- Rasterizador de TrueType propio (`luxel_ttf`, solo std: bytes -> atlas) y sus
  hitos (T1-T6) en `docs/ttf-design.md`; parte del código antiguo del usuario en
  `truetype/` (nunca versionado; el usuario lo quitó el 2026-12-02, tras T5).
- Capas de luxel: API pública en `luxel/include/luxel/` (solo puede incluir
  otras cabeceras públicas o std; nunca Vulkan); privado en `luxel/src/`,
  con backends en `luxel/src/backends/<api>/`.
- `Device` es una interfaz abstracta (`RefCounted`) creada por la fábrica
  `create_device()`, que es lo único que conoce a `VulkanDevice`.
- `vitreum` y `luxel` no dependen una de otra: la aplicación convierte
  `NativeWindowHandle` -> `luxel::WindowHandle` con `to_luxel()`.
- Decidido en el hito 5: modelo de enlace bindless (descartados los bind groups
  de WebGPU por ahora) y shaders en HLSL compilados con `dxc` (SPIR-V; DXIL si
  llega D3D12).
- Decisiones abiertas: política de errores y OpenGL sin bindless (modo degradado).

## Estado
- Hecho: capa de ventana Win32, cola de eventos (pop_event con índice),
  evento Close con veto, Alt+F4, native_handle() y open_file_dialog().
  Compilación unificada en la raíz. Hito 1 del RHI: Vulkan oculto tras
  `luxel::Device` (`create_device()`), `tests/test_1` sin cabeceras de Vulkan.
  Hito 2 del RHI: `VulkanDevice` absorbió `VulkanContext`; selección de GPU
  (`vulkan_physical_device.h/.cpp`), dispositivo lógico 1.3 y colas gráfica
  y presentación. Requisitos en una sola fuente: extensiones en
  `k_required_device_extensions` y features en tablas de punteros a miembro
  (se usan para exigir y para activar).
  Hito 3 del RHI: `Swapchain` (`create_swapchain()`, surface propia en
  `VulkanSwapchain`) y bucle de frame (`begin_frame` / `end_frame`) con 2
  frames en vuelo, barreras synchronization2 y limpiado a un color, sin avisos
  de validación. Recreación al redimensionar u obsoleta (`resize()` solo marca,
  se recrea al inicio de `begin_frame`); minimizada (0x0) => `begin_frame`
  devuelve nullptr. El device se crea sin ventana: extensiones de instancia y
  capacidad de presentar por plataforma de compilación (`vulkan_platform.*`);
  `WindowHandle` sale de `DeviceDescriptor` y va en `SwapchainDescriptor`.
  Ventana: `set_size` con tamaño de cliente (`AdjustWindowRectEx`).
  `vulkan_surface.*` eliminado. Driver decodificado en la información de GPU.
  Hito 4 del RHI: `Ref` sin `adopt` ni `create`; contador de `RefCounted` a 0 y
  `Ref(T*)` incrementa; constructores de `VulkanDevice` y `VulkanSwapchain`
  privados con fábrica estática. Destrucción diferida: `RefCounted::on_zero_refs()`
  virtual y `DeletionQueue` por frame en `VulkanDevice`, indexada por el último
  frame empezado; el destructor del device hace `waitIdle` y vacía la cola.
  `tests/test_deferred` (caja blanca, ve `luxel/src`) cubre cuatro casos.
  `~VulkanSwapchain` espera a la GPU.
  Hito 5 del RHI (5a-5c hechos): bindless. `DeviceDescriptor::device_maximus`
  (`RequestedDeviceMaximums`: texturas, storage buffers y samplers) con topes
  del motor validados en `create_device()`; `rate_physical_device` descarta las
  GPU cuyos límites (por set, por etapa y `maxPerStageResources`) no los cubren.
  Features de descriptor indexing exigidas en `k_features12`.
  `luxel/src/slot_allocator.h` (`SlotAllocator`: índices de tamaño fijo, el 0
  reservado como inválido, con mutex; comprobaciones de doble free bajo
  `#ifndef NDEBUG`) probado en `tests/test_free`. `VulkanBindlessTable`: layout
  con 3 bindings (storage buffers, samplers, texturas) con flags
  `UpdateAfterBind`, pool, un set, `allocate_*_slot`/`free_*_slot` con escritura
  inmediata del descriptor y `VkPipelineLayout` global (set + 128 bytes de push
  constants). Probada con un sampler en `test_deferred`.
  5d hecho: `GraphicsPipeline` (sin objeto `Shader` público: el descriptor
  lleva el SPIR-V de cada etapa como `span<const uint32_t>`, nombres de
  entrada `vs_main`/`ps_main`, `Format` y `PrimitiveTopology`, que viven en
  `types.h`) creado con `Device::create_graphics_pipeline()` (valida el
  formato). `VulkanGraphicsPipeline` crea módulos temporales, usa dynamic
  rendering, viewport/scissor dinámicos y el layout global de la tabla.
  Destrucción diferida: `on_zero_refs()` saca el `Ref` del device a un local
  antes de encolar (si no, el pipeline en cola mantendría vivo al device);
  probado en `test_deferred` con `ref_count()`. Shaders en `luxel/shaders`
  (`.hlsl` versionados, `.spv` en `.gitignore`, compilados a mano con `dxc`).
- En curso: matemáticas propias, públicas en `luxel/include/luxel/math`
  (`luxel::math`). Plan de hitos en `docs/rhi-design.md`.
  5e hecho: triángulo en `test_1` con vértices fijos en el shader. El set
  bindless se enlaza en `VulkanDevice::begin_frame` (hay que hacerlo en cada
  frame: el pool de comandos se resetea), viewport y scissor se fijan en
  `begin_rendering` y `CommandList` tiene `bind_pipeline` y `draw`. Con
  esto el hito 5 queda completo. 5d-4 hecho: `luxel/CMakeLists.txt` compila
  con `dxc` (del SDK de Vulkan) todos los `luxel/shaders/*_vs.hlsl` y
  `*_ps.hlsl` a `<build>/luxel/shaders/*.spv` (target `compile_shaders`,
  dependencia de `luxel`); el perfil y la entrada se deducen del sufijo del
  nombre (desde R1a, además, se incrustan como cabeceras: ver más abajo).
  Hito 6 del RHI (6a-6e hechos): `Buffer`. API pública en
  `luxel/include/luxel/buffer.h`: `BufferUsage` (flags `Storage`, `Index`,
  `TransferDst`, con `|`, `&`, `|=` y `has_flag`), `BufferDescriptor` (con
  `from_data()` para crear el descriptor desde un rango contiguo) y `Buffer`
  (`size()`, `usage()`, `bindless_index()`, que es 0 si no hay hueco);
  `Device::create_buffer()` valida el descriptor y lanza si es incorrecto.
  `VulkanBuffer`: `VkBuffer` + memoria `eDeviceLocal` (una asignación por
  buffer; tipo elegido a mano con `memoryTypeBits`) y hueco bindless solo si el
  uso incluye `Storage`, reservado al final del constructor para no perderlo si
  éste lanza. Guarda un puntero crudo a la `VulkanBindlessTable` porque
  `on_zero_refs()` suelta el `Ref` al device antes de encolar; es válido porque
  `~VulkanDevice` vacía la cola en su cuerpo, antes de destruir la tabla.
  `tests/test_deferred` casos 7-9 (hueco diferido y reutilizado, buffer `Index`
  sin hueco, descriptores inválidos).
  6c hecho: subida inicial por staging. `VulkanDevice::find_memory_type()`
  (`const`, lanza si no hay tipo adecuado) la comparten todos los que reserven
  memoria. `VulkanStagingBuffer` (`vulkan_staging_buffer.*`): buffer
  `eTransferSrc` en memoria visible y coherente, `write_data` mapea, copia y
  desmapea (comprueba el tamaño); no es un `luxel::Buffer`, vive en la pila.
  `VulkanDevice::submit_immediate(recorder)`: command buffer de un solo uso de
  un pool transitorio, enviado a la cola gráfica y `waitIdle()` (bloqueante;
  vale mientras el diseño sea monohilo). El constructor de `VulkanBuffer` sube
  `initial_data` (la copia es del tamaño de los datos, no del buffer) antes de
  reservar el slot. Sin barrera mientras se espere a la GPU. Test 10 de
  `test_deferred`; el contenido se verificará en el 6e. Silenciado `eVerbose`
  en los mensajes de validación.
  6d hecho: asignador temporal por frame. `Frame::allocate(span)` devuelve
  `BufferAllocation { slot_index, offset }`. `VulkanFrameAllocator` (interno):
  buffer de almacenamiento de 1 MB por frame en vuelo, en memoria visible y
  coherente, mapeado de forma persistente, con un único hueco bindless por
  allocator (el índice es el mismo para todas sus reservas). Cursor alineado a
  16, `runtime_error` si se llena, `reset_cursor()` en `begin_frame` tras
  esperar la fence. Vive en un `unique_ptr` dentro de `FrameResources`
  (`create_frames()` va después de crear la tabla bindless). Cuidado:
  `unique_ptr::reset()` destruye el objeto; por eso el método se llama
  `reset_cursor()`. Tests 11 y 12 de `test_deferred`.
  6e hecho (hito 6 completo): triángulo con vertex pulling y una matriz por
  frame, girando en `test_1` sin avisos de validación (esto verifica por fin el
  contenido de los buffers subidos y del asignador por frame).
  `CommandList::bind_constants(span)` (push constants: tamaño > 0, múltiplo de
  4, máximo 128; usa `k_push_constant_range`; el layout global llega a
  `VulkanCommandList` por `reset`). El shader lee los vértices y la matriz de
  `ByteAddressBuffer bindless_buffers[]` con los índices y el offset de las push
  constants; la matriz (column-major en C++) se carga y se traspone en HLSL.
  Matemáticas movidas a la API pública (`luxel/include/luxel/math`, incluidas
  desde `luxel.h`).
  Hito 7 del RHI (completo, 7a-7f): `Texture` y `Sampler`. API pública en
  `luxel/include/luxel/` (`texture.h`, `sampler.h`) y `flags.h`, con
  operadores de bitmask genéricos (`enable_bitmask_operators<T>`, activado por
  enum junto a su definición) que usan `BufferUsage` y `TextureUsage`.
  `TextureDescriptor` (ancho, alto, `Format`, `usage`, `mip_levels` fijo a 1 y
  `initial_data` obligatorio por ahora) y `SamplerDescriptor` (filtros mag/min y
  modos de dirección U/V/W); `format_bytes_per_pixel()` en `types.h`.
  `VulkanSampler`: `VkSampler` + hueco bindless, destrucción diferida.
  `VulkanTexture`: `VkImage` (`eSampled | eTransferDst`) con memoria
  `eDeviceLocal`, vista y hueco; `upload()` sube por staging dentro de
  `submit_immediate` con barreras Undefined -> TransferDst -> ShaderReadOnly
  antes de reservar el hueco. Trampa vista: el staging debe vivir fuera de la
  lambda de `submit_immediate` (la lambda solo graba; si el staging muere ahí,
  la GPU copia desde un buffer destruido y el driver se cae). `create_texture`
  valida tamaño, formato, uso, mips y tamaño de los datos. Tests 13-16 de
  `test_deferred`. 7e: quad texturizado en `test_1` (tablero de ajedrez
  generado a mano, shaders con `Texture2D` y `SamplerState` bindless, `draw(6)`).
  Verificado con una casilla amarilla en el píxel (0,0): +Y va hacia abajo en
  Vulkan, así que los vértices de `y = -0.5` (arriba en pantalla) llevan
  `v = 0`; y el orden de bytes debe coincidir con el `Format` (RGBA vs BGRA).
  7f hecho: `IndexType` (`Uint16`/`Uint32`) en `types.h`,
  `CommandList::bind_index_buffer(Buffer&, IndexType)` (valida
  `BufferUsage::Index` con `has_flag` y traduce el tipo) y
  `draw_indexed(index_count)`. Con vertex pulling `SV_VertexID` vale el índice
  leído, así que el shader no cambia. El quad de `test_1` usa 4 vértices y 6
  índices `uint16`.
  Hito 8 del RHI (sub-asignación de memoria, completo, 8a-8e): decidido hacer
  el asignador propio (sin VMA), con lista libre first-fit. `FreeListAllocator`
  (`luxel/src/free_list_allocator.*`, sin Vulkan): gestiona los rangos libres
  (`MemoryRange { offset, size }`) de UN bloque abstracto, en un `std::vector`
  ordenado por offset, sin huecos de tamaño 0 ni adyacentes (invariante).
  `allocate(size, alignment)` devuelve `std::optional<MemoryRange>`, deja el
  padding de la alineación como hueco libre y evita desbordamientos;
  `free(offset, size)` busca con `lower_bound`, fusiona con los vecinos y, en
  debug, detecta doble free y rangos fuera del bloque. Consultas `capacity()`,
  `free_size()` e `is_empty()` (un único hueco que cubre todo). Tests 6-11 en
  `tests/test_free`.
  8c hecho: `VulkanMemoryBlock` (`vulkan_memory_block.*`): un
  `vk::raii::DeviceMemory` (64 MB por defecto) + su `FreeListAllocator`, tipo de
  memoria y, si el tipo es visible y coherente, el bloque entero se mapea UNA
  vez al crearlo (Vulkan no permite mapear dos veces la misma memoria); no
  copiable ni movible (las reservas guardan un puntero al bloque); devuelve
  `MemoryRange` y el destructor comprueba (assert) que no quedan reservas.
  `VulkanMemoryAllocator` (`vulkan_memory_allocator.*`): tabla fija de
  `ResourceKind` (Buffer/Image, por separado para esquivar
  `bufferImageGranularity`) x `VK_MAX_MEMORY_TYPES` listas de
  `unique_ptr<VulkanMemoryBlock>`; `allocate(requirements, properties, kind)`
  prueba los bloques en orden (first-fit entre bloques) y, si ninguno cabe, crea
  uno de `max(64 MB, tamaño pedido)`; lanza si no hay tipo de memoria.
  `m_blocks` sin llaves de inicialización (con ellas el compilador pedía el tipo
  completo del bloque en la cabecera). Cuelga de `VulkanDevice`
  (`memory_allocator()`), declarado sobre la tabla bindless, los frames y la
  `DeletionQueue` y bajo el `vk::Device`: el destructor del device vacía la cola
  con el asignador vivo y los bloques mueren antes que el `vk::Device`.
  `MemoryAllocation` es RAII y solo movible: (memoria, offset, size, puntero
  mapeado, bloque) con campos privados y accesores, `reset()` idempotente,
  `operator bool` explícito; se libera sola al morir porque ya conoce su bloque
  (no hay `free` en el asignador). Trampa: `CHECK(a)` no compila con el
  `explicit operator bool` (hay que `static_cast<bool>`).
  8d hecho: `VulkanBuffer` y `VulkanTexture` piden su trozo (`ResourceKind::Buffer`
  / `Image`, `eDeviceLocal`) y hacen `bindMemory(memoria, offset)`. La
  `MemoryAllocation` ocupa el sitio del antiguo `DeviceMemory` en la lista de
  miembros: primero muere el `VkBuffer`/`VkImage` y luego el trozo vuelve al
  bloque, también si el constructor lanza a medias.
  8e hecho: `VulkanStagingBuffer` y `VulkanFrameAllocator` también usan el
  asignador (memoria visible y coherente) y escriben en el puntero mapeado de la
  `MemoryAllocation`: el staging ya no mapea/desmapea en cada `write_data`.
  Ningún recurso hace su propio `vkAllocateMemory`. Como los asignadores por
  frame reservan al crear el device, un device nuevo ya tiene un bloque
  host-visible (los tests parten de una línea base de bloques). `trim()`
  destruye los bloques vacíos gigantes y los vacíos redundantes, conservando
  como máximo uno vacío de tamaño estándar por bucket (seguro en cualquier
  momento: un bloque solo está vacío si todas sus reservas se han liberado);
  `create_buffer`/`create_texture` lo llaman tras una subida con
  `initial_data` mayor que un bloque (el staging gigante ya ha muerto). Tests
  17-22 de `test_deferred` (bloque, asignador, device, 5000 buffers en un solo
  bloque, trim, subida grande).
  Sin mutex, a propósito: el asignador no es seguro entre hilos y no tendría
  sentido protegerlo solo a él mientras `submit_immediate` (pool y cola
  compartidos) sea monohilo; contrato escrito en `vulkan_memory_allocator.h`
  con el plan para cuando haya carga multihilo.
  Pendiente del hito 8, para más adelante: llamar a `trim()` también de forma
  periódica (p. ej. en `begin_frame`) si aparecen más rutas de subida grandes, y
  asignaciones dedicadas si hay recursos enormes de vida larga.
- Hecho (cámaras): `Camera2D` y `Camera3D` en `luxel/include/luxel/cameras.h`
  (pública; implementación en `luxel/src/cameras.cpp`, incluida desde
  `luxel.h`). Son solo matrices (posición, rotación en radianes, zoom y
  proyección, `view_proj_matrix()`): cámara = concepto de render. El movimiento
  con teclado salió de `Camera3D` a `FlyCameraController`
  (`tests/test_1/src/fly_camera_controller.h`, lógica de juego que solo usa la
  API pública de la cámara; se mudará a una capa de motor cuando exista).
  `test_1` usa una `Camera2D` por ventana de 2 unidades de alto y
  `2 * aspecto` de ancho (se actualiza cada frame con el extent de la
  swapchain) y pasa `view_proj * rotateZ(angle)` al shader: el quad es cuadrado
  en cualquier ventana. No hizo falta tocar los shaders (el VS ya multiplica
  por la matriz que reciba). Con `orthographic` tipo OpenGL, +Y del mundo va
  hacia abajo en pantalla (Vulkan); decidir la convención de Y de la cámara 2D
  antes de usarla en serio.
- Hecho (R1a, shaders incrustados): `luxel/cmake/embed_spirv.cmake` (script que
  se ejecuta con `cmake -P`; lee el `.spv` con `file(READ ... HEX)` y escribe
  una cabecera con `inline constexpr std::uint32_t <nombre>_spv[]`, dando la
  vuelta a los bytes de cada palabra por ser little-endian; la primera palabra
  es el número mágico `0x07230203`). En `luxel/CMakeLists.txt` cada shader
  tiene dos recetas encadenadas: `.hlsl` -> `dxc` -> `.spv` -> script ->
  `<build>/luxel/shaders/<nombre>_spv.h` (el script está en `DEPENDS` para
  regenerar si cambia); `compile_shaders` pide las cabeceras. `test_1` y
  `test_deferred` incluyen esa carpeta (adiós a `LUXEL_SHADER_DIR` y a leer de
  disco) y pasan el array directamente como `span<const uint32_t>`.
  IntelliSense marca las cabeceras en las configuraciones aún no compiladas
  (no existen hasta compilar): es normal. (El `foreach` y `compile_shaders`
  se sustituyeron en R2a por `luxel_embed_shaders`.)
- Hecho (R1b, blending): `BlendMode` (`Opaque`, `Alpha`, `PremultipliedAlpha`,
  `Additive`) en `types.h` y campo `blend_mode` en `GraphicsPipelineDescriptor`
  (por defecto `Opaque`). Se eligió un enum de modos en vez de exponer los
  factores (más difícil de usar mal; se ampliará si hace falta).
  `to_vk_blend()` en `vulkan_graphics_pipeline.cpp` traduce a factores de
  Vulkan; alfa destino siempre `One` / `OneMinusSrcAlpha` (`One` / `One` en
  aditivo). El `switch` cubre todos los casos sin `default` para que `-Wswitch`
  avise si se añade un modo; tras él, `assert`. `test_1` usa `Alpha` con un PNG
  con transparencia (con `Opaque` lo transparente se ve negro: es el RGB del
  PNG). Premultiplicado exige premultiplicar la textura al cargarla (los PNG no
  lo están). Test 23 de `test_deferred`: un pipeline por modo, sin avisos de
  validación.
- Hecho (R1c, convención de ejes): mundo con +Y arriba y ángulo positivo =
  antihorario (`Camera2D`/`Camera3D`); NDC de luxel con +Y arriba (contrato
  como D3D12/GL/Metal): el backend Vulkan lo cumple con viewport de altura
  negativa en `begin_rendering` (`y = alto`, `height = -alto`; el scissor no
  cambia); así `math` no sabe de Vulkan y `screen_to_world` (escrito para NDC
  +Y arriba) pasa a ser correcto. UV con (0,0) arriba a la izquierda (primera
  fila en memoria, como D3D/Vulkan/Metal): `test_1` sin `stbi_set_flip`, `v = 0`
  en los vértices de arriba. La UI tendrá su propia proyección en píxeles
  ((0,0) arriba a la izquierda, +Y abajo). Ojo para R5: el viewport invertido
  cambia el sentido de giro de los triángulos (hoy `cullMode = eNone`; fijar
  `frontFace` pensando en el NDC ya corregido) y `orthographic` usa Z en
  [-1, 1] (OpenGL) mientras Vulkan/D3D usan [0, 1]. `tests/test_cameras`
  (caja negra, solo API pública, sin GPU): esquinas y centro en ambos sentidos,
  +Y arriba, posición, zoom, ida y vuelta con rotación y `rotateZ` antihorario.
- Hecho (R2 completo, R2a-R2d, `Renderer2D` con batching):
  diseño acordado (sección "Decisiones de R2"): biblioteca aparte `luxel_2d`
  (solo API pública), `begin(frame, view_proj)` / `draw_quad(const Quad&)` /
  `end()` dentro de `begin_rendering`, `QuadInstance` de 64 bytes con las
  esquinas calculadas en el VS, `view_proj` en push constants, `stable_sort`
  por capa. Sub-hitos R2a-R2d.
  R2a hecho: `luxel/cmake/luxel_shaders.cmake` (cargado con `include()` desde
  `luxel/CMakeLists.txt`) define `luxel_embed_shaders(<target> <.hlsl...>)`:
  por cada `*_vs.hlsl`/`*_ps.hlsl`, las dos recetas (`dxc` -> `.spv` ->
  `embed_spirv.cmake` -> `<nombre>_spv.h`) en
  `<build de quien llama>/<target>_shaders/`, cabeceras añadidas como fuentes
  del target (eso dispara las recetas; sustituye a `compile_shaders`) e
  include PRIVADO. Los `.hlsl` se añaden con `HEADER_FILE_ONLY` (que el
  generador de VS no los pase a fxc). La ruta del script se guarda al cargar
  el fichero (dentro de la función `CMAKE_CURRENT_LIST_DIR` sería la de quien
  llama). `luxel` ya no tiene shaders; los de `test_1` y `test_deferred` están
  en `tests/shaders/` y cada test los compila aparte. Limitación: no se siguen
  los `#include` de los `.hlsl` (si aparecen, usar `DEPFILE` de dxc).
  R2b hecho (escrito por el asistente, comentado para que el usuario lo lea):
  biblioteca `luxel_2d/` (target aparte, `target_link_libraries(... PUBLIC
  luxel)`, añadida en el CMakeLists raíz tras `luxel`), cabecera pública
  `luxel_2d/include/luxel/renderer2d.h` (`Color`, `Quad`, `Renderer2D`),
  `src/renderer2d.cpp` y shaders privados `quad_vs.hlsl`/`quad_ps.hlsl`.
  `Quad` añade un campo `sampler` (`nullptr` = lineal con ClampToEdge del
  renderer) que va en el relleno de `QuadInstance`. `QuadInstance` es un
  tipo privado anidado definido en el `.cpp` (por eso el destructor se define
  allí y los `static_assert` de tamaño y offsets están en el constructor);
  usa arrays de `float`, no `Vector2f`, para que el formato no dependa de
  `math`. Textura blanca 1x1 `R8G8B8A8_UNorm` para colores lisos (el PS
  siempre hace `textura * color`). Push constants: `column_major float4x4`
  (sin trasponer) + slot + offset = 72 bytes. El VS calcula esquina, giro y
  UV (V invertida: `uv_min` es la esquina de arriba a la izquierda); los
  índices de textura/sampler pasan al PS con `nointerpolation` y se usan con
  `NonUniformResourceIndex` (obligatorio: varían dentro de un draw).
  `begin`/`draw_quad`/`end` lanzan `logic_error` si se usan fuera de orden;
  `end()` cierra el lote aunque algo lance. `test_1` ya no usa
  `tests/shaders` (solo `test_deferred`): dibuja con un `Renderer2D`
  compartido por las dos ventanas 5 rectángulos, el sprite girando y un
  rectángulo semitransparente en un solo draw, sin avisos de validación.
  Textura, UV y rotación ya están implementadas; R2c queda en probarlas a
  fondo (10.000 quads, recortes de UV, sampler `Nearest`).
  R2c hecho: `tests/assets/` para los recursos de los tests;
  `tests/test_1/CMakeLists.txt` define `LUXEL_TEST_ASSETS_DIR` (ruta absoluta,
  `stbi_load(LUXEL_TEST_ASSETS_DIR "/iriaBase01.png", ...)`); si falta el PNG,
  el sprite sale blanco. `test_1` tiene una escena por ventana (`SceneKind`):
  la principal, estrés de 100x100 = 10.000 quads girando (1 de cada 7 con la
  textura del PNG, en el mismo lote) con el tiempo de CPU del lote y los FPS en
  el título; la segunda, una hoja de sprites generada (4x4 celdas de 8x8) con
  la hoja entera, una celda animada recortada por UV con `Nearest` y la misma
  con `Linear`. Medido en Debug: 10.000 quads = 0,87 ms de CPU por lote
  (640 KB del asignador por frame), 1 draw, a tope de vsync, sin avisos.
  Cada `begin_frame` de cada swapchain avanza el frame del device y resetea
  su asignador, así que cada ventana tiene su MB. Las animaciones usan tiempo
  real (`steady_clock`), no un incremento por vuelta.
  Tercera ventana "Iria" (`SceneKind::Iria`): fondo `forest_00001_.png`
  ("cover" de la vista) e Iria con `Iria-sprite-sheet.png` (1536x2048, 6x8
  celdas de 256; correr 0-20, idle 21-33, saltar 34-45; mira a la derecha,
  fondo transparente) en un ciclo de entrar corriendo, idle, salto (arco con
  seno durante los fotogramas en el aire) y salir corriendo.
  `SpriteAnimation` + `animation_cell()`, `sprite_sheet_uv(cell, columnas,
  filas, ...)` genérica y `load_png_texture()`. `tests/assets/` NO se versiona
  (imágenes generadas con IA para un juego para la sobrina del usuario; en
  `.gitignore`).
  R2d hecho (R2 completo). RHI: `k_frame_allocation_max_size` (1 MB) público
  en `frame.h` = máximo de UNA reserva de `Frame::allocate`; el total por
  frame ya no tiene tope: `VulkanFrameAllocator` es una lista de bloques
  (`Chunk`: memoria + `VkBuffer` + hueco bindless, en ese orden de miembros)
  que crece bajo demanda (si no cabe, salta al siguiente bloque desde el
  offset 0; si no existe lo crea; con locales hasta el final para no quedar
  a medias si lanza) y `reset_cursor()` vuelve al bloque 0 sin destruir
  nada. El primer bloque se crea en el constructor (misma línea base de
  memoria que antes). El destructor libera los huecos en orden inverso (la
  tabla los reutiliza LIFO). Los bloques no se recortan (pendiente si un pico
  deja memoria de sobra). `Renderer2D`: `m_layers` paralelo a `m_instances`;
  `end()` ordena con `detail::stable_order_by_layer` (`luxel_2d/src/batch_order.h`,
  solo std: devuelve false sin tocar nada si ya están en orden, si no ordena
  índices con `stable_sort` y luego copia cada quad a `m_sorted`) y trocea con
  `draw_count`/`draw_range` en draws de `k_max_quads_per_draw` = 16.384 (1 MB
  / 64), un `allocate` + push constants + `draw` por tramo.
  `last_batch_draw_count()`. Tests: `tests/test_renderer2d` (sin GPU, caja
  blanca de `batch_order.h`: ya ordenado, estable, extremos de int32, 40.000
  quads, troceo); `test_deferred` caso 11 actualizado (llenar un bloque salta
  a otro), 24 (3 MB en un frame = 3 bloques, reutilizados) y 25 (`Renderer2D`
  con 40.000 quads en capas mezcladas = 3 draws, `logic_error` fuera de orden;
  `test_deferred` enlaza ya con `luxel_2d`). `test_1`: estrés de 150x150 =
  22.500 quads en 2 draws (2,4 ms de CPU en Debug) y, en la escena de Iria, el
  fondo se envía DESPUÉS de Iria con `layer = -1` (sale detrás).
- Hecho (Iria con teclado, en `test_1`; vitreum no cambió: ya emitía
  `KeyPress`/`KeyRepeat`/`KeyRelease` con `KeyCode` y `FocusLost`):
  `tests/test_1/src/keyboard_state.h` (`KeyboardState` por ventana:
  `is_down` mantenida, `was_pressed` solo en el frame de la pulsación,
  `end_frame()` lo limpia, `KeyRepeat` se ignora y `FocusLost` suelta todo
  para que no se atasquen teclas) e `iria_controller.h` (`IriaController`,
  lógica de juego sin render ni teclado: estados Ground/Crouch/Air/Land,
  física con gravedad deducida de altura y tiempo hasta el punto más alto,
  control en el aire, celda de la hoja por estado; en el aire, por velocidad
  vertical; ahí se mudaron `SpriteAnimation`, `animation_cell` y `k_iria_*`).
  El bucle de `main` calcula `dt` (limitado a 50 ms), actualiza el
  controlador con la entrada de la ventana de Iria ANTES de dibujar y
  después llama a `end_frame()` en cada ventana. Flechas o A/D mueven;
  espacio, W o flecha arriba saltan; mirar a la izquierda = intercambiar
  `uv_min.x`/`uv_max.x`. La ventana de Iria recibe el foco al arrancar.
  Títulos de ventana solo en ASCII (UTF-8 en títulos sigue aparcado).
- Hecho (R3a, texto con fuente bitmap): en `luxel_2d`, `BitmapFont`
  (`include/luxel/bitmap_font.h`, `src/bitmap_font.cpp`): recibe un atlas
  RGBA8 ya generado (RGB blanco, alfa = cobertura) con celdas iguales en
  rejilla (`cell_width`/`cell_height`, `columns`, `padding` alrededor del
  glifo, `first_codepoint`), un avance en píxeles por glifo y `line_height`;
  valida el descriptor (`invalid_argument`), crea la textura `R8G8B8A8_UNorm`
  y precalcula la UV de cada celda; `glyph(cp)` con `fallback` ('?'),
  `measure(texto)` (ancho en píxeles de la línea más larga).
  `Renderer2D::draw_text(font, u8string_view, top_left, size, color, layer)`:
  un quad por letra (la celda entera, colocada `padding` arriba a la izquierda
  del lápiz), el espacio solo avanza, '\n' baja una línea; escala =
  `size / line_height`; las letras van en el mismo lote que el resto.
  `luxel_2d/src/utf8.h`: `detail::next_codepoint` (1-4 bytes; mal formado =>
  U+FFFD y avanza 1 byte). El atlas lo genera `test_1` con GDI
  (`tests/test_1/src/gdi_font_atlas.*`, enlaza `gdi32`; `windows.h` aislado en
  su `.cpp` con `NOMINMAX`): DIB section top-down de 32 bits, `CreateFontW`
  con `ANTIALIASED_QUALITY` (escala de grises, sin ClearType), avances con
  `GetTextExtentPoint32W`, cobertura = canal rojo del blanco sobre negro.
  Latin-1 (32-255: ¡ ¿ á ñ ü...) en Segoe UI negrita 48 px. HUD en la ventana de
  Iria: "¡Hola, Iria!", controles y el estado (`IriaController::state_label()`)
  alineado a la derecha con `measure`, con sombra (capa 1) bajo el texto (capa
  2); 102 quads en 1 draw. `test_renderer2d` caso 7: UTF-8. Pendiente: sin
  kerning; sin mipmaps (fuente de 48 px muy reducida puede parpadear);
  rasterizar TTF a mano sigue como hito de aprendizaje. (Corregido después: el
  `padding` del atlas pasó de 2 a 4 px; con 2, la cola de la 'j', que sobresale
  3 px a la izquierda, se metía en la celda de la 'i'.)
- Hecho (R4 completo, R4a-R4d, primitivas de UI del `Renderer2D`; rectángulos
  redondeados con SDF, bordes y recorte). Diseño en la sección "Decisiones de
  R4" de `docs/renderers-design.md`.
  R4a hecho (UI en píxeles): `Renderer2D::begin_ui(frame, ancho, alto)` abre un
  lote con (0,0) arriba a la izquierda y +Y abajo (`invalid_argument` si el
  tamaño no es positivo; no deja el lote abierto); se cierra con `end()` como
  cualquiera. `begin` y `begin_ui` comparten `open_batch(..., y_sign)`: +1
  mundo, -1 UI. `luxel_2d/src/ui_space.h` (sin GPU): `ui_projection` (la
  `orthographic` con bottom = alto y top = 0) y `glyph_center`. `y_sign` va en
  las push constants (76 bytes): el VS calcula esquina, UV y giro con +Y arriba
  y solo multiplica `rotated.y * y_sign` al final, así las imágenes salen
  derechas y el giro positivo se sigue viendo antihorario; `draw_text` baja de
  línea con `pen.y -= y_sign * size`. `test_1`: el HUD de Iria es un segundo
  lote (1 draw más), de tamaño fijo en píxeles, con un retrato inclinado para
  comprobar UV y giro. Tests: `test_renderer2d` 8 y 9 (ahora también ve
  `luxel/include` por las matemáticas) y `test_deferred` 26 (mundo + UI en el
  mismo frame).
  R4b hecho (rectángulos redondeados; la SDF, `sd_rounded_box` en
  `quad_ps.hlsl`, la escribió el usuario): `RoundedRect` y
  `Renderer2D::draw_rounded_rect` (por `top_left`, sin giro, radio limitado a la
  mitad del lado corto). El relleno de `QuadInstance` es ahora `style_index`
  (0 = sin estilo; siguen siendo 64 bytes y 16.384 por draw) y `StyleRecord`
  (privado, en el `.cpp`) mide 16 bytes (radio + relleno; crecerá de 16 en 16).
  `luxel_2d/src/style_table.h` (solo std): `add_style` (números desde 1,
  reutiliza el último si es igual) y `compact_styles` (en `end()`, por draw:
  deja solo los estilos que usan sus quads y los renumera, así su tabla cabe
  siempre en una reserva). Push constants: 84 bytes (`styles_slot`,
  `styles_offset`), declaradas igual en el VS y el PS. El VS pasa `local` (sin
  girar), `half_size` y `style_index`; el PS lee el estilo del buffer y hace
  `alfa *= saturate(0.5 - d / units_per_pixel)`, con las derivadas fuera del
  `if`. `test_1`: panel con tres botones (radios 4, 14 y cápsula) en el HUD de
  Iria. Tests: `test_renderer2d` 10 y 11, `test_deferred` 27 (40.000 mezclados
  = 3 draws con su tabla).
  R4c hecho (bordes): `border_thickness` (0 = sin borde, crece hacia dentro) y
  `border_color` en `RoundedRect`; `StyleRecord` pasa a 32 bytes. En el PS,
  `in_border = saturate(0.5 + (d + grosor) / units_per_pixel)` y `blend_over`
  (borde sobre relleno ponderando cada color por su alfa: un relleno
  transparente no deja halo); la cobertura de la forma se aplica al final. Sin
  borde el C++ manda alfa 0 (sin `if` en el shader, y así comparten estilo).
  `test_1`: "Opciones" con borde de 4 px y "Salir" solo borde (2 px); comprobado
  leyendo píxeles de la captura (4 y 2 px exactos, sin halo). `test_deferred` 28.
  R4d hecho (recorte): `push_clip_rect(top_left, size)` / `pop_clip_rect()`, pila
  en la que se guarda ya la intersección con el de debajo (`logic_error` si se
  descuadran; `end()` cierra el lote antes de quejarse). `luxel_2d/src/clip_rect.h`
  (sin GPU): `make_clip`, `intersect` y `classify` (Outside = ni se envía, Inside
  = como siempre, Partial = lleva el recorte en su estilo; girado, por el círculo
  que lo contiene). `StyleRecord` de 48 bytes con `flags` (forma / recorte: una
  letra recortada no tiene forma redondeada); el VS pasa `world` y el PS recorta
  con la misma rampa que la SDF, así que va en unidades del lote y no gira con
  el quad. `test_1`: lista que se desplaza sola con dos recortes anidados (191
  quads, 2 draws). Tests: `test_renderer2d` 12 y 13, `test_deferred` 29 (1.000
  filas, se envían 8). Pendiente de R4: sombras, un radio por esquina y recorte
  redondeado; los cantos de un quad girado no se suavizan (se ven dientes).
- Hecho (U1, árbol de widgets y ratón): biblioteca `luxel_ui/` (namespace
  `luxel::ui`; enlaza solo con `luxel_2d`, no conoce `vitreum`). Cabeceras en
  `include/luxel/ui/`: `Rect` (`contains` semiabierto), `Event`
  (`MouseMove`/`MouseLeave`), `Theme`, `Painter` (envuelve al `Renderer2D`),
  `Widget` (dueño de sus hijos con `unique_ptr`, `add<T>()`, puntero crudo al
  padre, `rect` en píxeles de ventana, `visible`, `ignores_mouse`,
  `clips_children`), `Panel` (estilo opcional con el ratón encima), `Label`
  (ignora el ratón) y `Ui` (`root()`, `on_event()` -> bool, `update(ancho, alto)`,
  `draw()` con su propio lote `begin_ui`). `src/hit_test.cpp` (la función la
  escribió el usuario): hijos del último al primero, aunque el punto esté fuera
  del padre si este no recorta. El hover se recalcula también en `update()` (el
  ratón quieto y el widget que se mueve).
  vitreum: evento `MouseLeave`
  (`TrackMouseEvent` cada vez que el ratón entra). `test_1`: `ui_events.h`
  (`to_ui`; `FocusLost` también apaga el hover) e `iria_menu.h` (el menú de Iria,
  tercer lote). `tests/test_ui` (caja blanca, sin GPU, 7 casos).
- Hecho (U2, botón): eventos `MouseDown`, `MouseUp` y `MouseCancel` (este anula la
  pulsación: `to_ui` lo manda con `FocusLost`, por el Alt+Tab) y `ui::MouseButton`.
  `Widget`: `on_mouse_down` (true = "es para mí" y captura; false = se prueba con el
  padre), `on_mouse_up`/`on_mouse_cancel` (solo al que capturó, una de las dos).
  Con captura solo se ilumina el que la tiene y los demás botones del ratón se
  ignoran; `MouseLeave` no la pierde. Soltar lo que se apretó fuera de la UI es del
  juego (`on_event` devuelve false). `Button` (en `widgets.h`, lógica en
  `src/button.cpp`, escrita por el usuario): un solo dato, `m_pressed`, que con
  `hovered()` da los cuatro `ButtonState`; `ButtonStyle` (normal/hover/pressed) en
  el `Theme` o propio. Trampas vistas: `m_pressed = false` ANTES de `on_click`, y un
  botón sin `on_click` acepta igual la pulsación (si no, subiría al panel).
  `Widget::remove()`: se oculta ya y deja un rastro (`m_removed_below`) hasta la
  raíz; `Ui::destroy_removed()` destruye al acabar el evento más externo (`m_depth`)
  o al empezar `update()`, y vacía `m_hovered`/`m_captured` si apuntaban ahí. Los
  punteros que guarde la aplicación los vacía ella. vitreum: `ReleaseCapture` solo
  con el último botón y `TrackMouseEvent` no se pide con captura. `test_1`: el menú
  de Iria funciona ("Jugar" lo esconde y Escape lo devuelve, "Opciones" abre un
  diálogo que se quita a sí mismo, "Salir" cierra su ventana). `test_ui`: 13 casos.
  Pendiente: `Window::cancel_close(true)` pide el cierre (nombre engañoso; merece un
  `request_close()`).
- Hecho (U3, layout): dos pasadas en `Ui::update()`: `measure()` (de abajo arriba,
  cuánto pide cada uno, con `ceil`: tamaños enteros) y `arrange()` (de arriba abajo,
  dónde queda). `Widget`: `set_min_size`, `set_grow` (peso) y `set_align` (`Placement`
  `Fill`/`Start`/`Center`/`End` por eje); se personaliza con `measure_content` y
  `arrange_children`. Contenedores en `include/luxel/ui/layout.h`: `Insets`, `Stack`
  (todos en el mismo hueco), `Linear` (`Row`/`Column`, con `gap` y `padding`) y
  `Spacer`; todos ignoran el ratón. `Panel` es un `Stack` con fondo y la raíz de `Ui`
  es un `Stack`; un `Widget` normal deja a sus hijos donde diga su `set_rect`. Los
  invisibles no ocupan ni dejan separación; si no cabe, se sale por el final (no se
  encoge a nadie). `src/distribute.cpp` (solo std, escrita por el usuario): reparte lo
  que sobra según los pesos, arrastrando el error de redondeo al siguiente como
  Bresenham, para que la suma sea exacta; exige `desired` y `available` enteros. Se
  comprobó con 1,1 millones de repartos al azar. `Theme::button_padding` y
  `measure_text` libre en `painter.h`. `test_1`: `IriaMenu` sin cuentas de posiciones
  (la lista se estira con la ventana, el diálogo crece y se recentra). `test_ui`: 17
  casos.
- Hecho (U4, scroll): evento `MouseWheel` (`Event::wheel` en muescas, positivo =
  arriba, sin posición: vale la del último movimiento). `Widget::on_mouse_drag`
  (solo al que capturó, aunque el ratón esté fuera) y `on_mouse_wheel` (sube por el
  árbol como `on_mouse_down`; con un botón capturado la rueda se ignora). En
  `include/luxel/ui/scroll.h`: `ScrollView` = una ventana que recorta (`Widget`
  normal) con `content()` (una `Column`) dentro, colocada `round(scroll)` px más
  arriba (scroll en float, filas en píxel entero), y una `ScrollBar` que se oculta
  si cabe todo (el ancho cuenta siempre con ella para no bailar). El scroll se
  recorta en `arrange_children` (agrandar la ventana al final de la lista no deja
  hueco) y en `set_scroll`; en el tope, `on_mouse_wheel` devuelve false y la rueda
  pasa a la lista de fuera. `ScrollView` no pide alto. `ScrollBar`: `m_grab`
  (dónde se agarró el pulgar, para que no salte), clic en el carril = el pulgar se
  centra en el ratón y se sigue arrastrando; `on_change(scroll)`. Las cuentas, sin
  GPU, en `src/scroll_math.*` (`ScrollRange`, `Thumb`, `thumb_for_scroll` y
  `scroll_for_thumb`, escritas por el usuario): regla de tres entre lo escondido y
  lo que le queda al pulgar, con pulgar mínimo (`ScrollBarStyle::min_thumb`; el
  recorrido sale del largo ya corregido) y sin dividir entre cero. `Theme`:
  `scroll_bar` y `scroll_step` (60 px por muesca). `Label::set_clip_text` (no pide
  ancho y recorta: un nombre largo no ensancha la lista). `test_1`: la lista del
  menú de Iria es un `Panel` con `ScrollView` (adiós a `list_rect()` y a pintarla
  desde el HUD). `test_ui`: 21 casos.
- Hecho (U5, foco y texto; plan de `docs/ui-design.md` completo): eventos `KeyDown`
  (`Key` con las teclas que la UI usa por su nombre, el resto `Unknown` pero se
  mandan igual; `shift`, `repeat`) y `Text` (`codepoint`, aparte de `KeyDown`).
  Foco: uno como mucho (`Ui::focused()`, `set_focus()`); `FocusMode` `None` /
  `Keyboard` (solo Tab: un botón, para que tras un clic en "Jugar" el espacio siga
  siendo del juego) / `All` (también clic: la caja de texto). Tab y Mayúsculas+Tab
  recorren los visibles en orden del árbol dando la vuelta; un clic da el foco al
  primero `All` subiendo desde el del ratón o se lo quita a todos (clic fuera = el
  teclado vuelve al juego); Escape sin dueño lo suelta; esconder o quitar al que lo
  tiene (o a un antepasado) lo suelta (`drop_hidden_focus` en `update` y en cada
  tecla). El teclado sube desde el enfocado (`on_key_down`/`on_text`, true = "es para
  mí"); si nadie lo quiere es del juego. `Ui` filtra los caracteres de control y las
  mitades de UTF-16. `Widget::cursor()` y `Ui::cursor()` (`Cursor` `Arrow`/`Text`).
  `Button`: `FocusMode::Keyboard`, Enter/espacio hacen clic (la repetición no, pero
  se la queda), marco `Theme::focus_ring` con el foco. `TextField`
  (`include/luxel/ui/text_field.h`, `src/text_field.cpp`): texto UTF-8 y cursor en
  bytes; flechas, Inicio, Fin, Retroceso, Supr, Enter (`on_submit`), `on_change`,
  `set_max_length` (en caracteres); con el foco se traga todas las teclas menos Tab y
  Escape; clic = cursor en la frontera más cercana (`m_stops`, x de cada frontera
  calculada al medir); se desplaza para que el cursor se vea; no pide ancho;
  `TextFieldStyle` en el tema. Pendiente: seleccionar, portapapeles, Ctrl+flechas,
  parpadeo y desplazar una lista hasta el enfocado. `src/utf8_edit.*` (sin GPU):
  `encode_utf8`, `count_codepoints` y `previous_boundary`/`next_boundary` (escritas
  por el usuario: retroceden/avanzan mientras haya bytes de continuación
  `(b & 0xC0) == 0x80`, sin salirse de 0 ni de `size()`; robustas con UTF-8 roto).
  vitreum: `Window::set_cursor_shape(CursorShape)` (`WM_SETCURSOR` en el área
  cliente; al cambiar, `SetCursor` solo si el ratón está sobre ESTA ventana) y
  `WM_CHAR` junta las dos mitades de UTF-16 de los emoji. `test_1`: `to_ui` traduce
  teclas y texto (soltar teclas no se manda: el juego siempre se entera); primero la
  UI y luego el `KeyboardState`, salvo las teclas que la UI se ha quedado; caja "Tu
  nombre" (12 caracteres, Enter devuelve el teclado al juego) y el HUD saluda con
  ella; puntero "I" encima. `test_ui`: 26 casos. Trampa vista al probar con mensajes
  falsos: `PostMessage` sin `CharSet` en C# es `PostMessageA` y estropea los WM_CHAR.
- Hecho (T1, lector TTF y tablas): biblioteca `luxel_ttf/` (namespace `luxel::ttf`,
  solo std; recibe bytes, no lee ficheros). `src/reader.h`: `Reader` big-endian que
  comprueba cada lectura y lanza `runtime_error` con el nombre de la tabla; `sub()`
  da un lector que solo ve un trozo (comprobado sin sumar, para no desbordar).
  `include/luxel/ttf/font.h`: `tag("head")`, `Font(span)` (copia los bytes; lee el
  directorio, rechaza 'OTTO'/CFF y tablas que se salen del fichero),
  `units_per_em`, `glyph_count`, `ascent`/`descent`/`line_gap`, `metrics(glifo)`
  (`HorizontalMetrics`), `location(glifo)` (`GlyphLocation` en 'glyf'; longitud 0 =
  sin contornos), `table(tag)`; `out_of_range` si el glifo no existe.
  `src/tables.*` (`detail::read_head/maxp/hhea/hmtx/loca`, solo los campos usados):
  `head` comprueba el número mágico y el rango de `units_per_em`; `hmtx` lee también
  la cola de solo lsb (repiten el último avance); `loca` (del `truetype/` del
  usuario, arreglada por él: el formato corto guarda offset/2) se valida creciente y
  dentro de 'glyf'. `tests/test_ttf` (caja blanca, fuentes de `C:\Windows\Fonts`,
  se salta si faltan; `std::unitbuf` para ver hasta dónde llega si algo se cae): 5
  casos (Reader, Segoe UI negrita, Lucida Console con 'loca' corta, Consolas con cola
  en 'hmtx', ficheros rotos y cortados). Fuentes con 'loca' corta en el sistema:
  `lucon.ttf`, `ariblk.ttf`, `corbel*.ttf`.
- Hecho (T2, `cmap`): `src/cmap.*` (`detail::`): solo subtablas Unicode (plataforma
  0, o 3 con codificación 1 o 10); se guardan tal cual y se busca en ellas (no un mapa
  con todos los códigos). `Format4` (tramos; `lookup` en `src/cmap_format4.cpp`,
  escrita por el usuario: `lower_bound` sobre `end_codes`, hueco si el tramo empieza
  después, `id_delta` módulo 65536, `glyph_id_array` con el índice calculado con signo
  (`ptrdiff_t`) y `id_delta` sumado si lo leído no es 0) y `Format12` (grupos,
  `lower_bound` por `end`). Validación: tramos desordenados, grupos que se pisan o que
  no caben -> `runtime_error`. `CharacterMap` (variant) da 0 si el glifo no existe en
  la fuente; `read_cmap(reader, formato)` y `read_best_cmap` (12 si existe, si no 4).
  `Font::glyph_index(char32_t)` (0 = .notdef); `Font` pasa a ser solo movible (la
  `cmap` va en un `unique_ptr` a un tipo privado; destructor y movimientos en el
  `.cpp`). `test_ttf`: 8 casos (6: valores de Segoe UI, Consolas y Lucida Console; 7:
  en Arial el formato 4 y el 12 coinciden en los 65.536 del plano básico y U+1DF27 solo
  lo da el 12; 8: tablas hechas a mano, formato 12 roto y un formato 4 con `id_delta`
  en un tramo de `glyph_id_array`, caso que ninguna fuente de Windows trae). Ojo al
  escribir tests desde Bash con heredoc: los `\n` de C++ se convierten en saltos de
  línea reales; mejor un script en fichero.
- Hecho (T3, contornos): `src/glyf.*` (`detail::`): `read_glyph_shape(glyf, loca,
  glifo)` -> `GlyphShape` (`ShapePoint{x, y, on_curve}` en unidades de la fuente y
  `contour_ends` = número del ÚLTIMO punto de cada contorno). Simples: flags con
  repetición y coordenadas relativas (del `truetype/` del usuario, con `Reader`; los
  finales deben crecer). Compuestos: argumentos de 1 o 2 bytes, escala única, en x/y o
  matriz 2x2 (F2Dot14), `SCALED_COMPONENT_OFFSET`, piezas enganchadas por puntos
  (`runtime_error` si el punto no existe) y límite de anidamiento
  `k_max_component_depth` = 8 (un glifo que se incluye a sí mismo lanza).
  `src/glyf_component.cpp`, escrito por el usuario: `f2dot14` (entero con signo / 2^14)
  y `append_component` (transforma cada punto conservando `on_curve`; los finales del
  hijo se desplazan por el número de puntos que tenía el padre ANTES de añadir; trampa
  vista: el error de uno entre `size()` y "número del último"). `src/outline_builder.*`
  (`build_outline(shape, escala)`, de la lógica de contornos del usuario reorganizada):
  empieza en un punto sobre la curva (o en el punto medio si no hay ninguno), puntos
  implícitos entre dos de control seguidos, cierra cada contorno, salta rectas de
  longitud 0 y no deja contornos vacíos. Pública en `include/luxel/ttf/outline.h`:
  `Point`, `OutlineSegment{from, control, to, is_curve}`, `Outline{segments,
  contour_ends (en segmentos), min, max}`; `Font::outline(glifo, píxeles_por_em)` en
  píxeles, origen en el lápiz sobre la línea de base y +Y abajo (la caja incluye los
  puntos de control). `test_ttf`: 12 casos (9: 'l', 'o', 'B', espacio, ñ = 'n' + la
  virgulilla desplazada 228 y los 5.321 glifos de Segoe UI negrita cerrados; 10:
  `f2dot14` y `append_component`; 11: `glyf` hecho a mano, con escala, autorreferencia
  y enganche por puntos; 12: puntos implícitos); `main` envuelve cada caso en `run()`
  (una excepción inesperada cuenta como fallo y no aborta).
- Hecho (T4, rasterizador con cobertura exacta): pública en
  `include/luxel/ttf/raster.h`: `GlyphBitmap` (`width`, `height`, `left`/`top` = dónde
  cae su píxel (0,0) respecto al lápiz, +Y abajo; `coverage` de un byte por píxel,
  `at(x, y)`) y `rasterize(const Outline&)` (caja = floor/ceil de la del contorno;
  vacío si no hay segmentos). `src/rasterizer.*` (`detail::Rasterizer`): buffer de
  "cambios de cobertura" en float, una fila de `width + 2` casillas (la de más
  recibe lo que sobra por la derecha); `draw_line` parte la recta en un trozo por fila
  (recorre hacia abajo, signo + si baja, - si sube; x con tope en [0, ancho]);
  `draw_quadratic` aplana con n = ceil(sqrt(flecha / 0,02)) rectas (flecha =
  |from - 2 control + to| / 4; máx. 256; el último punto exacto); `coverage()` = suma
  por fila, valor absoluto (non-zero: el sentido da igual y los agujeros restan) y
  tope en 1, a bytes con redondeo. `src/coverage_piece.cpp`, escrito por el usuario
  dibujando los casos en papel: `accumulate_piece(row, x_top, x_bottom, height)` deja
  en cada píxel tocado la diferencia de "parte del píxel a la derecha del trozo"
  (casos geométricos: vertical, trapecio, triángulos de esquina y trapecio entre los
  lados) y lo que falta hasta `height` en la casilla siguiente; solo recorre de
  floor(x mínima) a floor(x máxima). Trampas vistas: `+=`, no `=` (varios trozos
  dejan cambios en la misma fila) y, al acortar el bucle, no perder el resto de la
  última casilla. `test_ttf`: 15 casos (13: escenarios sueltos y 500 trozos al azar
  contra una cuenta a lo bruto, la fila suma `height`; 14: cuadrados, medio píxel =
  128, triángulo de área 8, non-zero con dos cuadrados que se pisan y marco con
  agujero; 15: la 'l' de Segoe a 48 px píxel a píxel, cobertura total de "loBgñae8"
  contra el área exacta del contorno (cordón de zapato + 2/3 del triángulo de cada
  curva) al 0,5 %, los 5.321 glifos a 24 px (~290 ms en Debug) y la 'g' en ASCII).
- Hecho (T5a, atlas por estantes): pública en `include/luxel/ttf/atlas.h`:
  `AtlasDescriptor` (`pixels_per_em`, `codepoints`, `width` = 512, `padding` = 1),
  `AtlasGlyph` (carácter, glifo, sitio `x`/`y`, tamaño, `left`/`top` como en
  `GlyphBitmap`, `advance` en píxeles), `FontAtlas` (cobertura de un byte por píxel,
  `glyphs` ordenadas por carácter con `find()`, `ascent`/`descent`/`line_gap`/
  `line_height` en píxeles) y `build_atlas(font, desc)` (`src/atlas.cpp`: ordena y
  quita repetidos, salta los que no tiene la fuente, rasteriza cada uno, empaqueta y
  copia fila a fila; `invalid_argument` si `pixels_per_em` o `width` no valen o una
  letra no cabe a lo ancho; `logic_error` si el empaquetado deja una fuera; alto
  mínimo 1). `src/shelf_pack.*` (`detail::pack_shelves`, sin fuentes; escrita por el
  usuario): ordena índices por alto con `stable_sort` (las posiciones vuelven en el
  orden de entrada), tamaño 0 = (0,0) sin ocupar sitio, padding contado una sola vez
  (cada uno pone el de su derecha y debajo), `invalid_argument` si no cabe ni solo.
  Trampa vista: sumar `2 * padding` a cada rectángulo dobla la separación entre
  vecinos (los tests solo pedían "al menos padding"; ahora también la cuenta exacta).
  `test_ttf`: 17 casos (16: `pack_shelves`, con 300 al azar por padding; 17: Segoe UI
  negrita 48 px Latin-1 = 191 letras en 512 x 361, 84 % ocupado, cada letra igual
  píxel a píxel que su `rasterize`).
- Hecho (T5b, `BitmapFont` por glifo; `luxel_2d` sigue sin conocer `luxel_ttf`):
  segundo constructor con `BitmapFontPackedDescriptor` (atlas RGBA8, `glyphs` =
  `BitmapFontGlyph` {codepoint, rectángulo x/y/ancho/alto en el atlas, `left`/`top`
  desde el lápiz sobre la línea de base con +Y abajo, avance}, ordenadas y sin repetir;
  `ascent`, `line_height`, `fallback`); valida (desordenados/repetidos, fuera del
  atlas, sin glifos, fallback ausente) antes de subir la textura. Los dos modos acaban
  en `Glyph` {UV, `bearing`, `size` (0x0 = sin dibujo), avance} y `baseline()`; la
  rejilla es el caso `baseline = 0`, `bearing = (-padding, -padding)` y el espacio con
  tamaño 0. Búsqueda única: `m_codepoints` ordenado + `lower_bound`. Fuera
  `cell_width`/`cell_height`/`padding()` y `glyph_center` de `ui_space.h`.
  `draw_text` salta lo que no tiene dibujo y coloca con
  `detail::place_glyph(pen, baseline, bearing, size, scale, y_sign)`
  (`luxel_2d/src/glyph_layout.*`, sin GPU, escrita por el usuario: escala lo que viene
  en px de la fuente, esquina = `pen.y - y_sign * (baseline + bearing.y)`, centro con
  `rect_center`); `test_renderer2d` compila ese `.cpp` (no enlaza con nada).
  Tests: `test_renderer2d` 9 (rejilla, 'g' en UI y mundo, escala, línea de base
  común) y `test_deferred` 30 (los dos modos, descriptores rotos y `draw_text`).
  `test_1` se ve igual que antes con GDI.
- Hecho (T5c, T5 completo: `test_1` con la fuente propia): `tests/test_1/src/ttf_font.*`
  (la única pieza que conoce `luxel_ttf` y `luxel_2d`; `test_1` enlaza con
  `luxel_ttf`): `load_ttf_font(device, ruta, px_por_em)` lee el `.ttf` con
  `ifstream` (nullptr si no existe), crea el `ttf::Font`, monta el atlas de Latin-1
  (32-255) y llama a `make_ttf_bitmap_font` (escrita por el usuario): cobertura ->
  RGBA8 byte a byte (blanco, alfa = cobertura) y `AtlasGlyph` -> `BitmapFontGlyph`
  (`left`/`top` a float); los `span` del descriptor apuntan a vectores locales, válido
  porque el constructor de `BitmapFont` copia. Trampas vistas: `vector(n)` + `push_back`
  deja n elementos de más (lo cazó la validación del descriptor) y un `uint32_t`
  `0xFFFFFF00 | c` en little-endian pone la cobertura en R y el alfa a 255 (cajas
  blancas). `Scene::ttf_font` (`segoeuib.ttf` a 48 px por em, como el `-48` de GDI; si
  falla, se avisa y se sigue): el HUD de Iria dibuja "¿Jugamos? Ágil ñandú, pájaro y
  gnomo: 0123" con GDI y debajo con `luxel_ttf`, con etiquetas; se ven casi iguales
  (tildes, ñ compuesta, colas en la misma línea de base). Pendiente: la de `luxel_ttf`
  sale algo más grande con el mismo `size`; se sospecha `line_height` de GDI
  (`tmHeight`, de `OS/2` `usWinAscent`/`usWinDescent`) frente al nuestro (`hhea`), sin
  comprobar.
- Hecho: R5 (3D). Plan de sub-hitos en `docs/renderers-design.md` (R5a-R5f:
  textura de profundidad, adjunto + estado de profundidad/culling en el pipeline,
  arreglar `Camera3D`/`FlyCameraController`, cubo en `test_1`, luz direccional y
  `luxel_3d`). Decidido: la textura de profundidad la crea la aplicación y se pasa
  en `RenderingDescriptor` (no es de la swapchain); contrato de cara frontal =
  antihoraria vista desde la cámara en el NDC de luxel (el `frontFace` que lo
  cumpla con el viewport invertido se comprobará en R5d). Revisado:
  `Matrix4x4::perspective` ya es correcta (mano derecha, mira a -Z, Z en [0, 1],
  +Y arriba). Fallos conocidos para R5c: `Camera3D::recalculate_matrices`
  compone las rotaciones en orden equivocado (tras girar la guiñada, el cabeceo
  alabea) y `flat_forward`/`flat_right` del controlador no casan en signo con
  `rotateY`; el controlador aún no gira.
  R5a hecho (textura de profundidad): `TextureUsage::DepthAttachment`,
  `is_depth_format()`/`has_stencil()` en `types.h`. `luxel/src/texture_validation.*`
  (`validate_texture_descriptor`, sin Vulkan, escrita por el usuario): uso exacto
  `Sampled` (formato de color, datos de tamaño exacto) o `DepthAttachment`
  (formato de profundidad, sin datos); no se combinan aún; 1 mip. Lo que dependa de
  la GPU lo mira `VulkanDevice::create_texture` con `getFormatProperties` (tiling
  óptimo): la AMD RX 9060 XT del usuario NO admite `D24_UNorm_S8_UInt` como
  adjunto (usar `D32_Float`). `vulkan_texture_usage.*` (escritas por el usuario):
  `to_vk_image_usage` (`eTransferDst` solo con `Sampled`, que es lo que se sube) y
  `to_vk_image_aspect` (D24S8 = profundidad + stencil; las barreras deben cubrir
  ambos). `VulkanTexture` sin `Sampled` no sube datos ni reserva hueco
  (`bindless_index() == 0`) y se queda en `Undefined` (la transición será de la
  pasada, R5b). Visto al probar: Vulkan admite muestrear una imagen de
  profundidad (mapas de sombras), así que rechazar `Sampled` + D32 es regla
  NUESTRA y la tiene que poner la validación. `test_deferred` 31 (D32 sin hueco,
  D24S8 según la GPU, diferida) y 32 (reglas).
  R5b hecho (profundidad en la pasada y el pipeline): `CompareOp` y `CullMode`
  en `types.h`; `GraphicsPipelineDescriptor` con `cull_mode`, `depth_format`,
  `depth_test`, `depth_write` y `depth_compare` (`create_graphics_pipeline`
  rechaza test/escritura sin formato, un formato que no es de profundidad o que
  la GPU no admite como adjunto, y escritura sin test: Vulkan no escribe si el
  test está apagado). `frontFace = eCounterClockwise` (por comprobar en R5d).
  `RenderingDescriptor` con `Texture* depth` y `clear_depth` (1 por defecto);
  `begin_rendering` comprueba uso `DepthAttachment` y tamaño = swapchain antes
  de grabar, pone la barrera y el adjunto (`Clear`, `DontCare`; con stencil
  también `pStencilAttachment`). `bind_pipeline` lanza `logic_error` si el
  `depth_format` del pipeline no es el de la pasada. `vulkan_depth.*`:
  `depth_attachment_layout` y, escritas por el usuario,
  `to_vk_depth_stencil_state` y `depth_attachment_barrier` (una textura para dos
  frames en vuelo: espera a early/late fragment tests del anterior, desde
  `Undefined`). Para ver los peligros entre envíos hacen falta
  `VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true` Y
  `VK_KHRONOS_VALIDATION_SYNCVAL_SUBMIT_TIME_VALIDATION=true` (comprobado: una
  barrera a medias da WRITE_AFTER_WRITE solo con las dos); con ellas el motor
  entero sale limpio. `windows.h` define `small` (no usarlo como nombre).
  `test_deferred` 33 (descriptores) y 34 (pasada con profundidad).
  Un pipeline de `Renderer2D` no vale en una pasada con
  profundidad: el HUD sobre el 3D va en otra pasada (resuelto en R5d).
  R5c hecho (cámara 3D; los arreglos los escribió el usuario): contrato de
  `Camera3D`: sin girar mira a -Z, +X derecha, +Y arriba; guiñada (`rotation.y`)
  positiva = izquierda (como `rotateY`), cabeceo (`x`) positivo = arriba,
  alabeo (`z`) positivo = la cámara gira antihoraria vista desde detrás. Cámara
  en el mundo = T · Ry · Rx · Rz, así que la vista es su inversa con el orden al
  revés: `rotateZ(-z) * rotateX(-x) * rotateY(-y) * translate(-pos)`.
  `FlyCameraController`: `flat_forward` = (-sin, 0, -cos) y `flat_right` =
  (cos, 0, -sin) (salen de aplicar `rotateY` a -Z y a +X) y `rotate(yaw, pitch)`
  con el cabeceo limitado a `k_max_pitch` (1,55 rad). `test_cameras` incluye
  `tests/test_1/src` para probar el controlador; casos 8-13 (ejes, cada giro,
  guiñada + cabeceo sin alabeo, avance horizontal, `rotate` y alabeo). Las
  direcciones esperadas se calculan con senos y cosenos, no con matrices.
  R5d hecho (cubo en `test_1`): RHI: `LoadOp { Clear, Load }` y
  `RenderingDescriptor::color_load` (por defecto `Clear`; `Load` conserva lo de
  las pasadas anteriores del frame); `begin_rendering` pone siempre una barrera
  de color (`vulkan_color_barrier.*`, escrita por el usuario: ColorAttachmentOutput
  escritura -> lectura|escritura, layout `eColorAttachmentOptimal` sin cambiar,
  nunca `Undefined`, que dejaría al driver tirar lo dibujado). Comprobado: la
  validación de sincronización (1.4.359) NO avisa si falta esa barrera entre
  pasadas del mismo command buffer (sí la de profundidad entre frames).
  `test_deferred` 35 (3D + HUD con `Load`). `test_1`: cuarta ventana "Cubo"
  (`SceneKind::Cube`, foco al arrancar): `cube_scene.*` (un pipeline por
  `CullMode`, D32 rehecha si cambia el tamaño, `Camera3D` + controlador; WASD,
  E/Q, flechas, C culling, P pausa; HUD en una segunda pasada con `Load` y el
  `Renderer2D` compartido), `cube_mesh.*` (24 vértices posición + normal, 36
  índices `uint16`; caras escritas por el usuario, antihorarias vistas desde
  fuera) y shaders propios en `tests/test_1/shaders/` (`cube_vs.hlsl`: vertex
  pulling y `mvp` column-major en push constants, 68 bytes; `cube_ps.hlsl`: un
  color por cara con `face = SV_VertexID / 4`; escritos por el usuario).
  `frontFace = eCounterClockwise` confirmado: con el cubo parado, `Back` y
  `None` dan la misma imagen píxel a píxel y `Front` enseña el interior.
  Trampas vistas: en PowerShell 5.1, `Get-Content`/`Set-Content` estropean los
  ficheros UTF-8 sin BOM (doble codificación + BOM; editar con Bash/Edit) y una
  función llamada `Diff` la tapa el alias `diff`.
  R5e hecho (luz direccional; `Transposed()`, la matriz de normales y los
  shaders los escribió el usuario): el cubo pasa MVP, matriz de normales,
  dirección HACIA la luz, color de la luz y ambiente en un `CubeFrameData` de
  176 bytes con `Frame::allocate` (dos matrices ya llenan los 128 bytes de push
  constants); push constants de 12 bytes (slot y offset de esos datos, slot de
  vértices). El VS lee las matrices con `load_matrix` (cuatro `Load4` +
  `transpose`, por estar en buffer) y lleva la normal al mundo con la 3x3
  (`(float3x3)`, es una dirección). Matriz de normales = `model.Inverted().
  Transposed()`. El PS pasa el albedo sRGB a lineal (`pow(c, 2.2)`), NORMALIZA
  la normal y hace Lambert (`max(dot, 0)`) + ambiente. Trampa vista: sin
  normalizar, estirar el cubo cambiaba el brillo de las caras ±X (la inversa
  traspuesta de una escala x2 deja su normal de largo 0,5). Teclas N (estirar
  x2 en X) y L (girar la luz). `test_cameras` caso 14 (traspuesta y la normal
  perpendicular a la tangente solo con la inversa traspuesta).
  R5f (hecho; diseño y sub-hitos en `docs/renderers-design.md`).
  R5f-1 hecho (mallas): biblioteca `luxel_3d/` (como `luxel_2d`: solo API
  pública, `PUBLIC luxel`; en el CMakeLists raíz tras `luxel_ttf`). Cabecera
  `include/luxel/mesh.h`: `Vertex3D` (`position[3]`, `normal[3]`, `uv[2]`,
  32 bytes, arrays de float), `MeshData` (vectores de vértices e índices
  `uint32`; contrato: triángulos antihorarios vistos desde fuera) y `Mesh`
  (`src/mesh.cpp`: buffer `Storage` + buffer `Index`, solo movible; lanza
  `invalid_argument` sin crear nada si está vacía, si los índices no van de 3
  en 3 o si alguno se sale). `src/primitives.cpp`: `make_cube(size)` (cada
  cara desde normal/derecha/arriba vistas desde fuera, las mismas que el
  `cube_mesh.cpp` de R5d; UV con la textura derecha) y `make_sphere(radio,
  rings, sectors)` (escrita por el usuario: rejilla de (rings+1) x
  (sectors+1), columna de más para la costura de la UV, normal = dirección
  desde el centro, se saltan los triángulos de área 0 junto a los polos).
  `tests/test_renderer3d` (sin GPU, compila `primitives.cpp`): normales,
  UV, índices, orden de cada triángulo y área + volumen con signo (solo sale
  el de la figura y positivo si está cerrada y todo mira hacia fuera).
  `test_deferred` 36 (enlaza ya con `luxel_3d`).
  R5f-2 hecho (`Renderer3D`, material `Lit` de un color; los shaders los
  escribió el usuario): `include/luxel/renderer3d.h`: `DirectionalLight`
  (dirección HACIA la luz, color y ambiente) y `Renderer3D(device,
  formato_color, formato_profundidad)` con `begin(frame, view_proj, luz)` /
  `submit(mesh, model, base_color sRGB)` / `end()` (dentro de
  `begin_rendering`; `logic_error` fuera de orden; `end()` cierra el lote
  aunque algo lance), `last_object_count()`/`last_draw_count()`.
  `src/renderer3d.cpp`: `FrameData` (112 bytes: `view_proj`, luz normalizada,
  color, ambiente) UNA reserva por lote; `ObjectRecord` (144 bytes: modelo,
  matriz de normales = `Inverted().Transposed()` y color ya en lineal, ambas
  cosas en `submit`, una vez por objeto) subidos en trozos de
  `k_max_objects_per_allocation` (1 MB / 144 = 7.281); push constants de 20
  bytes (slot y offset del `FrameData`, slot y offset del registro del objeto,
  slot de vértices); un `draw_indexed` por objeto, `bind_index_buffer`
  (`Uint32`) solo si cambia la malla; pipeline con `CullMode::Back` y
  profundidad `Less`. Shaders `luxel_3d/shaders/lit_vs.hlsl`/`lit_ps.hlsl`
  (`luxel_embed_shaders(luxel_3d ...)`). Trampas vistas: el PS leía la luz
  sin sumar `frame_offset` (funcionaba por casualidad: hoy el `FrameData` es
  la primera reserva del frame) y sin normalizar la normal el suelo (cubo
  aplastado a 0,2 en Y: su normal de arriba sale de largo 5) salía blanco
  puro. `test_1`: `CubeScene` usa `Renderer3D` (suelo, cubo central con N,
  esfera y anillo de 10 cubos/esferas de colores; HUD con objetos y draws);
  fuera `cube_mesh.*`, los shaders del cubo y la tecla C (culling fijo `Back`).
  `test_deferred` 37 (lote vacío, k_max + 10 objetos = 2 trozos y otros tantos
  draws, `logic_error`).
  R5f-3 hecho (R5f y R5 completos; `order_draws` y los dos pixel shaders los
  escribió el usuario): materiales en `renderer3d.h`: `MaterialType` (`Lit`,
  `Unlit`: un pipeline por tipo, mismo VS `mesh_vs.hlsl`), `MaterialDescriptor`
  (tipo, `base_color` sRGB, `base_texture` con uso `Sampled` o nullptr = blanca
  1x1, `sampler` o nullptr = lineal con Repeat, `uv_scale`) y `MaterialHandle`
  (número; `{}` = material 0, Lit blanco, creado por el constructor).
  `create_material` (`invalid_argument` sin tocar la tabla si la textura no es
  `Sampled` o hay `k_max_materials` = 1 MB / 32) guarda `Ref` a textura y
  sampler; los materiales viven lo que el renderer (borrarlos, pendiente).
  `submit(mesh, model, material)` (`invalid_argument` si el handle no es suyo).
  GPU: `MaterialRecord` de 32 bytes (color lineal, `uv_scale`, huecos de
  textura y sampler), tabla entera subida una vez por lote; `ObjectRecord`
  sigue en 144 (`material_index` en vez del color); push constants de 28 bytes
  (+ slot y offset de la tabla). El VS aplica `uv_scale` por vértice. Sin `pow`
  en los PS: las texturas de color van en `_SRGB` (la GPU las pasa a lineal al
  muestrear, antes de filtrar). Orden: `luxel_3d/src/draw_order.*`
  (`detail::DrawKey {pipeline, mesh}`, `order_draws` con `stable_sort`
  lexicográfico; solo std); `end()` copia los registros en ese orden
  (`m_sorted_records`) y reenlaza pipeline/índices solo si cambian;
  `last_pipeline_bind_count()`. Tests: `test_renderer3d` 5 y 6 (ejemplos y
  20.000 claves al azar: permutación, orden y estabilidad), `test_deferred` 38
  (validación, textura sRGB, Lit/Unlit mezclados = 2 cambios de pipeline,
  soltar textura y sampler). `test_1`: suelo de baldosas (2x2 sRGB, `Nearest`,
  `uv_scale` 7), materiales en el anillo y un "sol" `Unlit` en la dirección de
  la luz (enviado el primero: el orden lo deja tras los Lit). Visto: a lo lejos
  las baldosas hacen dientes (sin mipmaps).
  Aparcado: más widgets (casillas, deslizadores, menús...) cuando los pida el
  editor.
- Hecho (hito 9 del RHI, mipmaps y anisotropía, 9a-9d; `max_mip_levels` y
  `record_mip_generation` los escribió el usuario): `texture.h`:
  `max_mip_levels(ancho, alto)` (`constexpr`, `std::bit_width` del lado largo; 0
  si un lado es 0; ternario en vez de `std::max` por la macro `max` de
  `<windows.h>` en una cabecera pública) y `k_full_mip_chain` (0). `mip_levels`:
  1 por defecto, de 1 al máximo o la cadena completa, solo con `Sampled`
  (profundidad: 1); `initial_data` es solo el nivel 0; `create_texture` resuelve
  `k_full_mip_chain` (`Texture::mip_levels()` nunca es 0) y exige `eBlitSrc |
  eBlitDst | eSampledImageFilterLinear` del formato si hay más de un nivel.
  `VulkanTexture`: con mipmaps la imagen lleva también `eTransferSrc`; la
  primera barrera de la subida cubre todos los niveles y, tras copiar el 0,
  `record_mip_generation` (`luxel/src/backends/vulkan/vulkan_mipmaps.*`, con
  `mip_extent` y `mip_level_barrier`): por nivel, el anterior
  TransferDst -> TransferSrc (escritura -> lectura de transferencia),
  `blitImage2` lineal a la mitad y el anterior a ShaderReadOnly; el último, su
  barrera tras el bucle. En D3D12 no hay blit (compute shader); en OpenGL,
  `glGenerateMipmap`: por eso es del backend. Sampler: `mip_filter` (por
  defecto `Linear`, trilineal), `maxLod = vk::LodClampNone` (antes 0: los
  mipmaps no se habrían usado nunca) y `max_anisotropy` (1 = apagada;
  `invalid_argument` si < 1 o NaN, con `!(x >= 1)`; recortada a
  `maxSamplerAnisotropy`); feature `samplerAnisotropy` exigida en la nueva
  tabla `k_features10` (`PhysicalDeviceFeatures2::features`). Tests de
  `test_deferred`: 16 actualizado, 39 (`max_mip_levels`, reglas, samplers), 40
  (texturas cuadradas, no cuadradas, sRGB, cadena parcial y BGRA dibujadas cada
  vez más pequeñas, sin avisos) y 41 (anisotropía). La validación caza barreras
  y layouts, no el contenido: este se comprobó a ojo. `test_1`: suelo de 64x64
  con baldosas de 32 px y junta de 2 px, sin y con mipmaps; tecla M: sin
  mipmaps (moiré que baila) / trilineal (quieto pero borroso pronto) / + anisotropía
  x16 (nítido mucho más lejos). Lo que más se nota: la cara lateral del suelo
  (0,2 de alto con la UV repetida 7 veces: huella muy alargada), rayas sin
  mipmaps, mancha borrosa con trilineal y rayas limpias con anisotropía.
  Otros candidatos para después: glTF con JSON hecho a mano (el usuario ya usó
  glTF con cgltf), R6 (capa de motor), T6 de `docs/ttf-design.md` (kerning),
  transparencia y sombras en 3D.
- Hecho: hito M (mallas OBJ en `luxel_3d`; diseño y sub-hitos M1-M4 en
  `docs/renderers-design.md`). API: `luxel/obj.h` con `MeshData
  parse_obj(string_view texto)` (no lee ficheros: la aplicación lee el `.obj` y
  hace `Mesh(device, parse_obj(texto))`). Por dentro, dos pasos en
  `luxel_3d/src/obj_reader.h` (`detail::`): `read_obj` (texto -> `ObjData` en
  crudo) y `build_obj_mesh` (`ObjData` -> `MeshData`); `obj_error(línea, msg)`
  lanza `runtime_error("obj línea N: ...")` para los dos.
  M1 hecho (`obj_reader.cpp`, escrito por el asistente): líneas (sin `\r`,
  comentarios `#` hasta el final) y palabras como `string_view` sin copiar;
  `v` (3 números; un cuarto o un color se ignoran), `vt` (1 a 3; sin v = 0, V
  aún sin voltear), `vn` (3); números con `from_chars` (no `strtof`: depende
  del locale), la palabra entera, '+' delante aceptado, inf/nan rechazados;
  `f` con 3 o más esquinas `p`, `p/t`, `p//n`, `p/t/n` -> `ObjCorner`
  {pos, uv, normal} con los índices TAL CUAL (0 = no viene; el 0 del fichero
  es error) en un único vector `corners`; `ObjFace` (línea, primera esquina,
  número de esquinas y cuántas posiciones/UV/normales había ANTES de esa
  línea, para los negativos y el rango). Se ignoran `o`, `g`, `s`, `usemtl`,
  `mtllib`, `l`, `p` y `vp`; otra palabra clave = error (distingue mayúsculas).
  `parse_obj` = `build_obj_mesh(read_obj(texto))`. `test_renderer3d` 7 (OBJ
  bien escrito con `\r\n`, tabuladores, ignorados y contadores; con el locale
  `es-ES` puesto) y 8 (17 errores, cada uno con su línea). Probado también con
  MSVC (el literal "línea" sale bien).
  M2 hecho (`luxel_3d/src/obj_mesh.cpp`, escrito por el usuario):
  `resolve_index` (cuentas en `int64_t`, devuelve `uint32_t`; "no viene" =
  `kMissingIndex` = máximo de `uint32_t`, que nunca es válido porque el más
  alto es `count - 1`); `CornerKey` {pos, uv, normal} `uint32_t` con
  `operator== = default` y `CornerKeyHash` (h = (pos·31 + uv)·31 + normal en
  `size_t`: el orden cuenta, a diferencia de XOR, y desbordar sin signo está
  definido); `unordered_map<CornerKey, uint32_t, CornerKeyHash>` con
  `try_emplace(clave, vertices.size())` (el índice del nuevo es el tamaño
  ANTES del `push_back`); un vector de índices por cara reutilizado y luego el
  abanico; UV con `1 - v` o (0, 0), normal o (0, 0, 0) si no vienen.
  `test_renderer3d` 9-12 (cubo de 8 posiciones y 6 normales = 24 vértices y 36
  índices, igual con negativos; UV y abanico; esquinas repetidas; fuera de
  rango con la línea).
  M3 hecho (en `obj_mesh.cpp`, escrito por el usuario): normales de los
  vértices sin `vn`. Vectores paralelos a `vertices`: `needs_normal`
  (`uint8_t`, no `vector<bool>`) y `pos_indices` (posición del fichero). Suma
  POR POSICIÓN (`pos_normals` del tamaño de `obj.positions`), no por vértice:
  en una costura de UV la misma posición da dos vértices y sumando por vértice
  se vería una línea en la luz. Cada triángulo con algún vértice sin `vn` suma
  `cross(b - a, c - a)` SIN normalizar (longitud = 2 x área: pondera por área)
  solo en esos vértices; los que traen `vn` la conservan tal cual. Normaliza
  con `lengthSquared() > 0` y `1 / sqrt`, sin `Vector3f::normalized()` (su
  umbral absoluto de 1e-6 hacía caer en el repuesto a un modelo diminuto
  válido); suma nula -> (0, 1, 0). `test_renderer3d` 13-18 (octaedro =
  normales por los ejes, ponderación por área (1, 0, 16), con y sin `vn`
  mezclados, degenerado sin NaN, costura de UV y octaedro a escala 0,0001).
  Visto: con un cuadrilátero en abanico, las esquinas 0 y 2 están en dos
  triángulos y la 1 y la 3 en uno; por eso los tests usan solo triángulos.
  M4 hecho (hito M completo): `tests/assets/` (sin versionar) tiene
  `suzanne.obj` (`v` + `vn`, cuadriláteros), `teapot.obj` y `cow.obj` (solo
  `v`: normales del M3), de github.com/alecjacobson/common-3d-test-models
  (licencia sin indicar: solo pruebas locales). Los tres se leen en ~2 ms
  (optimizado) con volumen con signo positivo (miran hacia fuera).
  `tests/test_1/src/obj_model.*` (asistente): `read_text_file` (binario,
  `nullopt` si no existe) y `load_obj_model(device, nombre, tamaño)` ->
  `ObjModel` (`optional<Mesh>`, `fit`, vértices, índices y `error`; nunca
  lanza: fichero ausente, error de `parse_obj` con su línea o `Mesh` que
  rechaza quedan en `error` y en la consola). `model_fit.*` (`fit_model`,
  escrita por el usuario): caja de las posiciones, escala uniforme
  `tamaño / lado más largo` (1 si es 0) y `M = escala * traslación` (punto de
  apoyo = centro en X/Z e Y mínima al origen; al revés, la escala se haría
  alrededor del origen del fichero y Suzanne quedaría descentrada); usa
  `(std::min)`/`(std::max)` por las macros de `<windows.h>`. `CubeScene`
  carga los tres al arrancar (material barro), dibuja uno a la izquierda
  (`translate(-2,2, -1, 0) * rotateY(giro) * fit`, lado 1,8), O pasa al
  siguiente y el HUD dice nombre, vértices e índices o el error. `test_cameras`
  15 (compila `model_fit.cpp` y enlaza `luxel_3d`): caja descentrada, caja
  alta, un punto (sin NaN) y malla vacía (identidad). Visto antes de
  `fit_model`: Suzanne giraba en un círculo grande (descentrada en su
  fichero) y la tetera medía ~6 unidades.
  Pendiente del hito M: `.mtl` (colores y texturas por material del fichero),
  varios objetos/grupos por fichero como mallas separadas y que `test_1`
  elija el fichero (`open_file_dialog` ya existe en vitreum).
- Hecho: hito J (JSON; diseño y decisiones en `docs/json-design.md`). Biblioteca
  `luxel_json/` (namespace `luxel::json`, solo std, no lee ficheros; en el
  CMakeLists raíz tras `luxel_ttf`). El parser (`src/json.cpp`) y los accesores
  los escribió el usuario; el CMake y los tests, el asistente. `parse(texto)` ->
  `ParseResult` (valor O primer error con offset, línea y columna del byte
  culpable). `Value` = variant (null, bool, double, string, `Array` = vector,
  `Object` = vector de pares, conserva el orden); `find(clave)`; accesores sin
  valores por defecto ocultos: `as_object`/`as_array` (puntero),
  `as_number`/`as_bool`/`as_string` (`optional`; la cadena es un `string_view`
  dentro del `Value`) y `as_int<T>` (entero y que quepa en T; sin `bool`). Lo
  obligatorio lo decide quien lee (G4: `require_*` en el juego). Decisiones:
  claves repetidas = error, BOM solo al principio, anidamiento máximo 128
  (`DepthGuard` RAII), gramática estricta de números con `from_chars`
  (`1e400` = error, -0 con signo, > 2^53 pierde precisión), `\uXXXX` con pares
  sustitutos, controles sin escapar = error, UTF-8 sin escapar sin validar
  (abierto). Trampas vistas: `std::isdigit` con un `char` negativo (`[á]`)
  aborta en Debug; comprobar el byte con `peek()` ANTES de consumirlo para que
  el error apunte bien; en `as_int`, 2^63 - 1 no existe en double (se redondea a
  2^63): comparar con `<` contra la potencia de 2. `tests/test_json`: 13 casos.
  Siguiente: M5 y luego G4 (cargar los niveles de `tools/level_editor`).
- Hecho: hito GL (lector de glTF 2.0 en `luxel_3d`; diseño, reglas y sub-hitos
  GL1-GL5 en `docs/gltf-design.md`). No lee ficheros: recibe los bytes del `.gltf`
  o del `.glb` y pide lo externo con `gltf::LoadExternal` (`luxel/gltf.h`: URI sin
  `%XX` -> bytes o `nullopt`); las imágenes no se decodifican (bytes o URI para la
  aplicación). glTF ya es +Y arriba, mano derecha y antihorario: la V NO se
  voltea. `luxel_3d` enlaza `luxel_json` en PRIVADO. Modelos de Khronos
  (glTF-Sample-Assets) en `tests/assets/gltf/` (sin versionar).
  GL1 hecho (contenedor y datos; `decode_base64` y `read_element` los escribió el
  usuario, el resto el asistente): `luxel_3d/src/gltf_document.h` (`detail::`):
  `split_glb` (cabecera, trozo JSON primero, BIN = buffer 0, desconocidos se
  saltan, solo hasta `length`), `decode_data_uri`, `decode_uri_percent`,
  `read_gltf_document` -> `GltfDocument` (árbol JSON, buffers recortados a
  `byteLength`, `BufferView`, `Accessor` con `stride` ya resuelto; valida asset
  2.x, `extensionsRequired` = error, rangos sin desbordar, `byteStride` 4-252 de
  4 en 4, `normalized` solo 8/16 bits, `sparse` = error, columnas de matrices
  alineadas a 4), `read_accessor_floats` (sin `bufferView` = ceros) y
  `read_accessor_indices` (SCALAR u8/u16/u32 leídos como enteros). Errores:
  `runtime_error("gltf: accessors[3]: ...")`. `tests/test_gltf` (caja blanca,
  sin GPU, compila los `gltf_*.cpp` y enlaza `luxel_json`): 7 casos (`.glb` a
  mano, base64/`data:`/`%XX`, `read_element`, documento en `.gltf` y `.glb`, 30
  errores, callback, y los 9 ficheros de Khronos contra los `min`/`max` de sus
  accessors). Trampa vista: un `string_view` de `split_glb` sobre un `.glb`
  temporal queda colgando.
  GL2 hecho (mallas; escrito por el asistente): pública en `luxel/gltf.h`:
  `gltf::Primitive { MeshData mesh; optional<uint32_t> material }`, `gltf::Mesh
  { name, primitives }`, `gltf::Model { meshes }` y `gltf::load_gltf(bytes, load)`.
  `luxel_3d/src/gltf_mesh.cpp`: `read_meshes` (solo `mode` 4; `POSITION` VEC3 float
  obligatorio, `NORMAL` VEC3 float, `TEXCOORD_0` VEC2 float o u8/u16 normalizados,
  mismo `count`; índices múltiplo de 3 y en rango, o 0..n-1 sin ellos; `material`
  validado contra el tamaño de `materials`) y `make_flat_shaded` (sin `NORMAL`, como
  pide la especificación: 3 vértices propios por triángulo con la normal de su plano
  en `double`; sin área, (0, 1, 0)). Los ayudantes de JSON pasaron a
  `src/gltf_json.*` (lanzan si la clave está con otro tipo). `test_gltf`: 11 casos
  (8-11: primitivas a mano, normales planas, 19 errores, y Box en sus 5 versiones con
  volumen con signo 1, Duck, OrientationTest y AlphaBlendModeTest).
  GL3 hecho (materiales; escrito por el asistente): `gltf::Material` (`base_color`
  lineal tal cual, `base_texture`, `AlphaMode` Opaque/Mask/Blend, `alpha_cutoff` 0,5,
  `double_sided`), `srgb_base_color` (`pow(c, 1/2,2)`: inversa exacta de la de
  `Renderer3D`), `gltf::Texture` (imagen y sampler opcionales), `gltf::Image` (`uri`
  sin `%XX` para que la aplicación lo lea, o `data` con los bytes de un `bufferView`
  o de una URI `data:`; sin decodificar), `gltf::Sampler` (filtros opcionales,
  `minFilter` partido en filtro + `MipFilter`, `Wrap` con `MirroredRepeat`) y
  `Model::warnings` (BLEND dibujado opaco, `texCoord` != 0 = sin textura,
  `KHR_texture_transform` ignorada, textura sin `source`). `src/gltf_material.cpp`;
  `load_gltf` en `src/gltf_model.cpp`. `test_gltf`: 14 casos (12-14). Trampa
  vista: `"vac\xC3\xADa"` no compila (la `a` alarga el escape hexadecimal): partir
  el literal.
  GL4 hecho (nodos y escenas; escrito por el asistente): `gltf::Node` (`local` =
  `math::Matrix4x4`: `matrix` copiada tal cual, porque glTF también va por columnas,
  o `T * R * S` con el cuaternión normalizado; mezclar las dos = error), `gltf::Scene`
  (raíces), `Model::nodes/scenes/scene`, `gltf::rotation_from_quaternion` (probada
  contra `rotateX/Y/Z`) e `instances(model, root)` -> `Instance { mesh, world, node }`
  (escena `scene`, si no la 0, si no todas las raíces, sin nodos cada malla en el
  origen; pila propia, sin recursión). `src/gltf_node.cpp`: árboles (un padre como
  mucho) y ciclos en O(N) marcando los nodos que ya llegan a una raíz (trampa vista:
  subir desde cada nodo es O(N²) y una cadena de 100.000 nodos tardaba 30 s).
  `test_gltf`: 18 casos (15-18).
  GL5 hecho (hito GL completo; escrito por el asistente): `games/iria25d/src/gltf_library.*`
  (`GltfLibrary`, como `NatureLibrary`): `load(ruta en tests/assets)` cacheado y sin
  lanzar (lee los `.bin` con un `LoadExternal` relativo a la carpeta del `.gltf`, ruta
  desde `u8string`; imprime los `warnings`), un sampler de luxel por sampler de glTF
  (por defecto trilineal con anisotropía x8; `MirroredRepeat` -> `Repeat` con aviso),
  texturas sRGB con `load_texture_from_memory` (nuevo en `image_loading.*`,
  `stbi_load_from_memory`; mipmaps salvo que el `minFilter` diga que no), materiales
  `Lit` (`srgb_base_color`, `MASK` -> `alpha_cutoff` recortado a [0, 1], `doubleSided`
  -> `two_sided`; sin material = `MaterialHandle{}`), `submit(renderer, modelo,
  matriz)` y `fit(modelo, tamaño)` con la caja de la escena ya colocada. En el juego:
  Duck (`.glb`), BoxTextured (`.gltf` + `.bin` + PNG), OrientationTest y
  AlphaBlendModeTest al fondo, a la vista desde el principio. Comprobado con
  capturas: logo de la caja derecho (la V sin voltear es correcta), +X rojo / +Y
  verde / +Z azul en OrientationTest, recortes por alfa a distintas alturas, sin
  avisos de validación (solo el aviso de `BLEND`). Trampa vista: `\n` y tildes
  escritos desde un heredoc de Bash con `py` salen rotos (salto de línea real dentro
  del literal, UTF-8 doble): editar con Edit/Write. Pendiente en
  `docs/gltf-design.md` (BLEND, `MirroredRepeat`, `TEXCOORD_1`, animaciones, Draco...).
- En curso: hito A (animación de nodos y esqueletos en glTF; diseño y sub-hitos
  A1-A6 en `docs/animation-design.md`). Modelos animados de Khronos en
  `tests/assets/gltf/` (sin versionar): BoxAnimated, AnimatedCube,
  InterpolationTest, SimpleSkin, RiggedSimple, RiggedFigure, CesiumMan y Fox.
  A1 hecho (cuaterniones; `slerp` la escribió el usuario, el resto el asistente):
  `luxel/include/luxel/math/quaternion.h` (`math::Quaternion {x, y, z, w = 1}`,
  incluida desde `luxel.h`): `from_axis_angle` (normaliza el eje; eje 0 =
  identidad), `normalized` (longitud 0 = identidad), `conjugate`, `-q`, `+`, `-`,
  `* float`, producto de Hamilton (mismo convenio que las matrices: en `a * b` se
  aplica primero `b`), `dot`, `rotate(v)` (forma corta con dos productos
  vectoriales), `to_matrix()` (por columnas) y `nlerp` (camino corto,
  normalizado). `slerp` en `luxel/src/quaternion.cpp`: camino corto (`dot < 0` ->
  `-b` y dot cambiado de signo), `dot > 0,9995` -> `nlerp` (sin(theta) casi 0),
  `clamp` antes de `acos` y normaliza al final. `gltf::rotation_from_quaternion`
  desaparece: `gltf_node.cpp` usa `Quaternion(...).normalized().to_matrix()`.
  `tests/test_math` (sin GPU, no enlaza `luxel`: compila `quaternion.cpp`): 5 casos
  (contra `rotateX/Y/Z`, producto = componer, `rotate`/`conjugate`/`normalized` y
  `q` = `-q`, `nlerp`, `slerp`: extremos, velocidad constante (arco de 160° en
  t = 0,25 = 40°, `nlerp` no), camino corto 10°/350°, casi iguales sin NaN y 1.000
  al azar). Siguiente: A2 (animaciones en el lector de glTF).
- En curso: hito G, el juego "Iria 2.5D" (`games/iria25d/`, fuera de `tests/`:
  es una aplicación). Iria avanza en X con algo de profundidad en Z; plan
  G1-G3 en `docs/renderers-design.md`. Más adelante, añadir a Elia (la
  hermana pequeña de Iria) cuando haya hoja de sprites suya.
  G1 hecho (esqueleto; `Game` y el CMake del asistente, el bucle principal
  del usuario): `CMakeLists.txt` comentado, añadido al raíz tras los tests;
  compila tal cual desde `tests/test_1/src` `keyboard_state.h`, `ttf_font.*`,
  `obj_model.*` y `model_fit.*` (provisional, hasta una biblioteca común en
  R6) y define `LUXEL_TEST_ASSETS_DIR` (comparte `tests/assets`).
  `src/game.*`: `Game(device, formato)` con `update(dt, teclado)` y
  `render(frame, tamaño)`, sin saber de ventanas. Suelo de hierba de 60 x 14
  (textura sRGB 32x32 con mipmaps y anisotropía, `uv_scale` = medidas / 2:
  baldosas de 1 x 1; con 10 de fondo se veía el canto del suelo), árboles
  (cubo + esfera) al fondo, rocas delante, Suzanne y la tetera al fondo y la
  vaca delante (tapa a Iria al pasar); Iria provisional = bloque rosa de
  0,6 x 1,5 x 0,3 (A/D o flechas en X, W/S en Z, recortado al camino; guarda
  hacia dónde mira). Cámara de lado (altura 3, distancia 10, cabeceo -0,22)
  que sigue a Iria en X con `1 - exp(-k dt)` (mismo retraso a cualquier
  tasa de refresco). HUD con su `Renderer2D` y la fuente TTF; cielo como
  color de limpiado. `src/main.cpp`: `run()` crea device, ventana, swapchain,
  `Game` y teclado (en ese orden: se destruyen al revés) y `process_events`;
  el bucle (usuario): sale en cuanto `should_close` tras los eventos,
  `wait_events` minimizada, `dt` con tope de 50 ms, `update` antes de dibujar,
  sin dibujar si `begin_frame` da `nullptr` y `keyboard.end_frame()` SIEMPRE
  (con un `continue` sin frame se saltaba y un `was_pressed` contaba doble).
  G2a hecho (en `luxel_3d`; los shaders y `make_quad` los escribió el usuario):
  `MaterialDescriptor::alpha_cutoff` (0 = apagado; fuera de [0, 1] o NaN ->
  `invalid_argument` sin tocar la tabla) y `UvRect { min, max }` (por defecto
  (0,0)-(1,1)) como cuarto parámetro opcional de `submit` (`invalid_argument`
  si no es finito). `MaterialRecord` 48 bytes (`alpha_cutoff` en 32) y
  `ObjectRecord` 160 (`uv_rect` en 144). PS Lit/Unlit: `discard` si el alfa
  FINAL (textura * color) es menor que el umbral (con 0 nunca; un
  `base_color.a` que baja hace desaparecer el objeto). VS:
  `uv' = min + uv * (max - min)` DESPUÉS de `uv_scale` (con escala > 1 se
  saldría a las celdas vecinas); `min.x > max.x` = espejo horizontal (no
  voltear con escala negativa: invierte los triángulos y `Back` los quita).
  `make_quad(ancho, alto)`: plano XY mirando a +Z, UV (0,0) arriba a la
  izquierda. Trampa vista: `dxc` (vulkan1.3) traduce `discard` a
  `OpDemoteToHelperInvocation` (el hilo sigue para las derivadas del grupo
  2x2) y exige la feature `shaderDemoteToHelperInvocation`, ahora en
  `k_features13`; sin ella los tests daban TODO OK pero la validación
  soltaba errores (mirar SIEMPRE la salida). Pendiente: con `discard` en
  todos los PS el driver puede apagar el early-Z; si pesa, un pipeline aparte
  para los materiales recortados. Tests: `test_renderer3d` 19 (`make_quad`),
  `test_deferred` 42 (validación y un lote con celdas y una volteada) y 37/38
  con los tamaños nuevos.
  G2b hecho (asistente; G2 completo): Iria es un sprite. `src/image_loading.*`
  (`load_png_texture`: `stb_image` con su `STB_IMAGE_IMPLEMENTATION` propio
  del ejecutable, RGBA8 sRGB sin mipmaps; Ref vacío y aviso si falta).
  `Game`: `make_quad(2,6, 2,6)` con `Iria-sprite-sheet.png` en un material
  `Unlit` con `alpha_cutoff` 0,5 y sampler lineal `ClampToEdge`; la celda
  con `sheet_cell` -> `UvRect`, intercambiando las U al mirar a la izquierda;
  el quad se sube medio lado (pies en el borde de abajo de la celda) más la
  altura del salto. La lógica es `IriaController` de `test_1` (correr,
  quieta, saltar con espacio, celda por estado) con sus unidades pasadas al
  mundo por `k_iria_scale` = 2,6 / 0,9; la Z (W/S o flechas arriba/abajo) la
  lleva `Game`; la cámara sigue su x. Sombra: esfera aplastada `Unlit`
  oscura en y = 0,01 que encoge al saltar (en 2.5D dice la profundidad).
  Comprobado con capturas: sin fondo negro, detrás de la vaca (z 2,6) y
  delante de los árboles, volteada al ir a la izquierda y más grande al
  acercarse. Pendiente: moverse solo en Z no anima la carrera (el
  controlador solo mira izquierda/derecha); bordes del recorte algo duros.
  G3a hecho (fondo pintado con parallax; `place_background` la escribió el
  usuario): tres pasadas en `Game::render`: 1) `forest_00001_.png` (1280x704)
  con el `Renderer2D` en píxeles, sin profundidad; 2) el mundo con
  `color_load = Load` (la profundidad se sigue limpiando); 3) el HUD. Sin el
  PNG queda el cielo liso. `games/iria25d/src/parallax.*` (sin GPU):
  `place_background(ancho, alto, proporción, zoom, travel)` ->
  `BackgroundPlacement` (izquierda, arriba, ancho, alto): "cover" (manda el
  alto salvo que el ancho no llegue), por `zoom` (1,3: el margen del
  parallax), `travel` = x de la cámara / recorrido, recortado a [-1, 1] y
  llevado a [0, 1], desplaza esa fracción de lo que sobra; centrada en
  vertical. Proyecto nuevo `tests/test_iria25d` (lógica del juego sin GPU;
  compila `parallax.cpp`): 4 casos (por el alto, por el ancho, zoom y
  recorte, 10.000 tamaños al azar que siempre cubren sin deformar).
  G3b hecho (G3 completo; los shaders los escribió el usuario): niebla por
  distancia en `luxel_3d`. `Fog { color sRGB, start, end }` (`Fog{}` = 0-0 =
  apagada; si no, 0 <= start < end y finitos, o `invalid_argument` ANTES de
  abrir el lote) en un `begin(frame, Camera3D, luz, niebla = {})` nuevo (la
  cámara da `view_proj` y su posición); el `begin` antiguo sigue, sin niebla.
  `FrameData` 160 bytes: `camera_pos` 112, `fog_color` (lineal) 128,
  `fog_params` 144 (`start`, `1 / (end - start)`; 0 = apagada, sin `if`).
  VS: `world_pos` (`TEXCOORD1`, `model * pos` reutilizado para `view_proj`).
  PS Lit/Unlit: `d = length(world_pos - cámara)` EN EL PS (interpolar la
  distancia de los vértices falla en triángulos grandes como el suelo),
  `f = saturate((d - start) * inv_range)`, `lerp` sobre el color ya
  iluminado. Distancia real y no la del depth buffer: esa es a lo largo del
  eje de la cámara (la niebla giraría con ella) y no es lineal. Juego: niebla
  (0,75, 0,86, 0,82) de 11 a 28 y suelo hasta z = -20 (su borde, del todo en
  niebla). Queda una línea suave donde la bruma toca el fondo pintado (se
  podría tapar con una franja de bruma en el fondo). Test 43 de
  `test_deferred` (validación, lote con niebla, apagada y `begin` antiguo).
  Recursos de verdad (tras G3, en `tests/assets/`, sin versionar; todos CC0):
  "Ultimate Stylized Nature Pack" de Quaternius (carpeta tal cual: `OBJ/` con
  `.obj` + `.mtl`, `Textures/`) y `Ground Textures/Ground037_2K-PNG_Color.png`
  de ambientCG. Las rocas (`Rock_1..3`, un solo `usemtl Rock`, atlas
  `Textures/Rocks.png`) sustituyen a las esferas; el suelo usa la textura de
  ambientCG con mipmaps y anisotropía (`load_png_texture` admite
  `mip_levels`), una repetición cada `k_ground_tile` = 4. Si faltan, vuelven
  las esferas y el damero. Visto en el pack: los árboles tienen DOS
  materiales (`..._Bark` y `..._Leaves`) y el `.mtl` no nombra texturas (solo
  `Kd` 0,64): la textura se deduce del nombre del material
  (`Textures/<material>.png`); las hojas y arbustos son tarjetas con alfa que
  se ven por las dos caras; `Textures/Grass.png` es un degradado para las
  briznas, no un suelo. Siguiente: M5 (OBJ por material: una malla por
  `usemtl` con su nombre; materiales de dos caras sin culling; árboles,
  arbustos y flores de Quaternius en el juego).
  M5a hecho (`parse_obj_parts` la escribió el usuario; `read_obj`, la cabecera
  y los tests, el asistente): `usemtl` ya no se ignora: el nombre es el resto
  de la línea sin espacios a los lados (vacío = error); cada `ObjFace` lleva
  `material` (número en `ObjData::materials`, que se apunta con la primera CARA
  que lo usa: orden de primer uso, sin materiales vacíos; "" = antes del primer
  `usemtl`). Pública en `obj.h`: `ObjPart { material, mesh }` y
  `parse_obj_parts(texto)`: una malla independiente por material (vértices,
  índices desde 0 y normales solo de sus caras). `build_obj_mesh(obj, caras)`
  recibe un `span` de caras SIN valor por defecto (si un `span` vacío
  significara "todas", una parte vacía saldría como el modelo entero);
  `parse_obj_parts` ordena las caras por material con `stable_sort` y pasa
  cada tramo. Con varios errores puede no salir el primero del fichero
  (anotado en `obj.h`). Trampa vista: definida dentro de `luxel::detail`
  compila (es OTRA función) y falla al enlazar. `test_renderer3d` 20-22
  (materiales y errores de `usemtl`; pliegue suelo/pared en el que cada parte
  tiene sus normales; MapleTree_1, Bush_Flowers, Rock_1 y Grass_Large de
  Quaternius con `LUXEL_TEST_ASSETS_DIR`, que se salta si faltan).
  M5b hecho (escrito por el asistente, a petición del usuario):
  `MaterialDescriptor::two_sided` (por defecto false). Cuatro pipelines en
  `m_pipelines` (array), número = tipo * 2 + two_sided (`pipeline_number`,
  también clave de `DrawKey::pipeline`): Lit, Lit dos caras, Unlit, Unlit dos
  caras; `CullMode::None` en los de dos caras; se crean todos en el
  constructor (nada de crear pipelines a mitad de frame). `Material` y
  `Submission` guardan el número de pipeline en vez del tipo (adiós a
  `pipeline_for`). `lit_ps.hlsl`: `bool is_front : SV_IsFrontFace` y la normal
  se voltea por detrás (si no, la cara de atrás de una hoja se iluminaría con
  la luz de la de delante); `unlit_ps` no cambia. `SV_IsFrontFace` usa el mismo
  criterio que el culling, así que con el viewport invertido sigue siendo
  correcto. `test_deferred` 44 (los cuatro mezclados = 4 cambios de pipeline,
  quads vistos por detrás, sin avisos). No hay comprobación de píxeles: se verá
  en el juego (M5c).
  M5c hecho (M5 completo; escrito por el asistente): vegetación de Quaternius
  en `games/iria25d`. `src/nature.*`: `NatureLibrary` (Device + Renderer3D +
  carpeta del pack) con `load(nombre)` -> `const PartedModel*` (cacheado por
  nombre, `nullptr` y aviso si falla, sin reintentar; `unique_ptr` en un `map`
  para que el puntero no cambie), `PartedModel { name, parts, vertex_count }`,
  `ModelPart { material_name, Mesh, MaterialHandle }` y `submit(renderer,
  modelo, matriz)` (todas las partes con la misma matriz). Un material POR
  NOMBRE del pack, compartido (las variantes de arce comparten
  `MapleTree_Bark`), textura `Textures/<material>.png` con mipmaps y sampler
  lineal Repeat con anisotropía x8. Reglas en `material_style()`: `*_Leaves` y
  `Flowers` = dos caras + `alpha_cutoff` 0,5; `Grass` (degradado RGB) = dos
  caras; `None` (Grass_Large, sin UV) = verde liso de dos caras; el resto
  (corteza, tronco, roca) opaco con culling. Los modelos vienen en metros y
  apoyados en y = 0: sin `fit_model`, con escala 1 (árboles) o 1,5-1,6
  (arbustos, flores, hierba: Iria mide ~2,3). `Game::scatter_vegetation()`:
  `Scatter` (LCG de 64 bits con semilla fija; no `<random>`: sus
  distribuciones dan números distintos en MSVC y clang) coloca tres filas de
  árboles (z -5,5 / -9,5 / -14, la última en la niebla; 12 modelos: arce,
  normal, abedul y pino 1-3), arbustos detrás del camino y unos pocos delante
  (z 2,6-3,4, escala 1,2, nunca en |x| < 4: a z = 5 uno solo tapaba media
  pantalla), y flores y hierba a los lados del camino (nunca encima), con giro
  y tamaño al azar, esquivando props y rocas (`rock_position(i)`, compartida
  con `render`). Sin ningún árbol vuelven los de cubo + esfera. Resultado: 112
  plantas, 25 modelos, 12 materiales; 180 objetos y 3 pipelines en pantalla
  (Lit, Lit de dos caras, Unlit), sin avisos de validación. Carga: 4,7 s en
  Debug (sobre todo stb con los PNG de 2048 de las cortezas + mipmaps).
  Pendiente: carga más rápida y los mapas de normales (`*_Normal.png`) sin
  usar. Medido: en Release la vegetación carga en 1,6 s (4,7 en Debug); casi
  todo debe de ser decodificar PNG. Plan acordado (aparcado, para hacer con el
  usuario, que quiere aprender hilos): medir por fases; separar
  `decode_image(ruta)` (solo CPU: std + stb, píxeles en un `vector`, error
  como texto; la escribe el usuario) de la creación de la textura (hilo
  principal: el asignador y `submit_immediate` son monohilo); `NatureLibrary`
  en fases (leer OBJ y apuntar materiales -> `std::async(std::launch::async,
  ...)` por PNG y `get()` -> crear texturas, materiales y mallas). Ojo:
  `stbi_set_flip_vertically_on_load` es global (llamarla una vez antes de los
  hilos) y mirar si `stbi_failure_reason` es `thread_local` (`STBI_THREAD_LOCAL`).
  M5d hecho (asistente): las hojas lejanas ya no adelgazan. Los mipmaps
  promedian también el alfa (una hoja de 1 píxel opaco queda en 0,25 en el
  nivel 1) y con el umbral en 0,5 las copas lejanas perdían hojas. En los PS
  Lit y Unlit, `alpha_for_cutoff`: `alfa * (1 + max(nivel, 0) * 0,25)` con
  `nivel = tex.CalculateLevelOfDetail(smp, uv)` (recortado a los niveles que
  hay: sin mipmaps, como el sprite de Iria, no cambia nada), solo para
  comparar con el umbral; k = 0,25 del artículo de Ben Golus sobre alpha test.
  Arreglo solo de shader: ni RHI ni texturas (la alternativa correcta, mipmaps
  que conservan la cobertura, pide generar los niveles en CPU o con compute).
  Función copiada en los dos PS (`luxel_embed_shaders` no sigue `#include`).
  Comprobado con capturas antes/después: copas llenas, sin agujeros.
  Visto: Visual Studio dejó `.vs/CMakeWorkspaceSettings.json` con
  `"enableCMake": false` (sin configuraciones ni objetivos); se arregla con VS
  cerrado borrando `.vs` (es solo estado del IDE) o poniéndolo a `true`.
- Entorno de compilación (para el asistente): desde Git Bash, cargar
  `vcvars64.bat` de VS 2026 (`C:\Program Files\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build`)
  y `cmake --build out/build/clangcl-debug`. No hay presets de build, solo de
  configuración.
- Hecho (ventana/bucle): `Window::wait_events()` (`WaitMessage`, bloquea hasta
  el siguiente mensaje). El bucle de la app lo llama en cada vuelta mientras la
  ventana está minimizada (`width()`/`height()` a 0) y hace `continue`; así la
  CPU baja a ~0% (no debe ir dentro de `poll_events()`, que es no bloqueante, ni
  en el manejador de `Resize`, que solo dormiría una vez). El tamaño de la
  swapchain de `test_1` ya sale de la ventana.
- Hecho (varias ventanas): la clase de ventana se registra una sola vez por
  proceso (marca aparte, nombre constante `k_window_class_name`; todas las
  ventanas comparten `StaticWndProc` y encuentran su `Impl` por
  `GWLP_USERDATA`, puesto en `WM_NCCREATE`). Un contador de ventanas vivas hace
  que `PostQuitMessage` solo se publique al destruir la última (si no, una
  ventana que muere hace que `poll_events` de las demás vea `WM_QUIT`).
  `WM_CLOSE` solo pide el cierre (`should_close` y evento `Close`); la
  destrucción es la del objeto `Window`. `test_1` abre una segunda ventana con
  su swapchain en una struct `RenderWindow` (ventana declarada antes que la
  swapchain, así la swapchain muere primero). El bucle de `test_1` es genérico:
  `std::vector<std::unique_ptr<RenderWindow>>` (la ventana no se mueve), cada una
  con su cola de eventos (`process_events`, que atiende `Resize` y `Close`, con
  confirmación solo en la principal), `std::erase_if` por `should_close`, `wait_events` si
  todas están minimizadas y `render_window_frame` por ventana (si `begin_frame`
  devuelve `nullptr` solo salta esa ventana). Termina al cerrar la última.
- Pendiente (ventana/bucle): redibujar durante el arrastre del borde (bucle
  modal de Win32; aparcado, aporta poco: haría falta un callback de la app desde
  `WM_ENTERSIZEMOVE`/`WM_SIZE`; `render_window_frame` ya es una función).
- Aparcado en la ventana (se retoma más adelante): Raw Input, DPI,
  UTF-8 en títulos.

## Compilación
- Ficheros de CMakeLists.txt tanto en luxel como en vitreum y uno general en librerias.
- Build con MSVC o CLang configurado en los CMakePresets.json
