# luxel_json: lector de JSON (hito J)

Lector de JSON (RFC 8259) hecho a mano, sin librerías de terceros. Biblioteca
`luxel_json/` (namespace `luxel::json`), **solo std**, como `luxel_ttf`: no
depende de luxel ni de vitreum y **no lee ficheros**. La aplicación carga el texto
y llama a `parse(texto)`.

Para qué sirve:
- **G4**: el juego `games/iria25d` carga los niveles que guarda
  `tools/level_editor` (formato `luxel-scene`, descrito en su README).
- Más adelante, **glTF**: el `.gltf` es JSON, y el `.glb` lleva un trozo de JSON
  y otro binario.

## Ficheros

| Fichero | Qué es |
|---|---|
| `luxel_json/include/luxel/json/json.h` | API pública: `Value`, `Array`, `Object`, `ParseError`, `ParseResult`, `parse` |
| `luxel_json/src/json.cpp` | `Parser` (privado, en un namespace anónimo) |
| `tests/test_json/` | pruebas sin GPU ni ficheros (13 casos) |

El parser lo escribió el usuario, y lo revisó el asistente. El CMake y los tests
son del asistente.

## API

```cpp
luxel::json::ParseResult r = luxel::json::parse(texto);
if (!r) { /* r.error->message, offset, line, column */ }
const luxel::json::Value& root = *r.value;
```

- `Value` = `std::variant<nullptr_t, bool, double, std::string, Array, Object>`
  en el miembro público `data` (se puede usar `std::visit`).
- `Array` = `std::vector<Value>`. `Object` = `std::vector<pair<string, Value>>`:
  conserva el orden del fichero y, para objetos pequeños, buscar en un vector es
  tan rápido como en un mapa.
- `is_null/is_bool/is_number/is_string/is_array/is_object`.
- `find(clave) -> const Value*`: `nullptr` si no existe o si el valor no es un
  objeto.
- Accesores (todos `noexcept` y `[[nodiscard]]`). Devuelven `nullptr`/`nullopt` si
  el valor es de otro tipo:
  - `as_object() -> const Object*` y `as_array() -> const Array*` (sin copiar);
  - `as_number() -> optional<double>`, `as_bool() -> optional<bool>`;
  - `as_string() -> optional<string_view>`: apunta dentro del `Value`, así que solo
    vale mientras este viva;
  - `as_int<T>() -> optional<T>` para cualquier entero menos `bool`: solo si el
    número es finito, entero (`3.0` sí, `3.5` no) y cabe en `T`.
- **No hay valores por defecto ocultos.** El antiguo `as_float(fallback)` hacía que
  una clave mal escrita ("positon") pasara sin ningún aviso. El valor por defecto,
  si lo hay, se escribe al llamar: `v.as_number().value_or(1.0)`.
- Lo que es obligatorio en cada formato no lo decide la biblioteca. Lo decide quien
  lo lee, por ejemplo el cargador de niveles de G4 con funciones del estilo
  `require_vec3(obj, "position")`, que lanzan con el nombre del objeto y de la clave.

## Decisiones

- **Errores**: `ParseResult` lleva siempre una de las dos cosas, el valor o el
  error. Solo se guarda el **primer** error, con `offset` (en bytes), `line` y
  `column` (desde 1) del byte culpable; los tests comprueban las tres. La columna
  cuenta bytes, así que tras una "á" va una por delante.
- **Claves repetidas = error** en la posición de la segunda. JSON no dice qué
  hacer en ese caso, y `JSON.parse` (el editor) se queda con la última; rechazarlas
  evita que el juego y el editor vean cosas distintas. La búsqueda es O(n²) por
  objeto, aceptable con objetos pequeños.
- **BOM UTF-8**: se salta si está al principio (lo añaden el Bloc de notas y el
  `Set-Content` de PowerShell). En cualquier otro sitio es un error.
- **Anidamiento máximo de 128** arrays u objetos (`k_max_depth`; un `DepthGuard`
  RAII baja el contador en todas las salidas). Sin límite, 100.000 `[` desbordan
  la pila y el programa muere sin mensaje.
- **Números**: se comprueba la gramática estricta de JSON (nada de `01`, `.5`,
  `+1`, `1.`, `NaN` ni `Infinity`) y se convierten con `std::from_chars`, que no
  depende del locale. Fuera del rango de `double` (`1e400`) = error, en vez de
  infinito. `-0` conserva el signo. Los enteros con valor absoluto mayor que 2^53
  pierden precisión sin avisar (`9007199254740993` se lee como `...992`): no
  importa para niveles ni para glTF.
- **`as_int` y los límites de 64 bits**: 2^63 − 1 no se puede representar en
  `double` (se redondea a 2^63, que ya no cabe en `int64_t`). Por eso se compara
  con `<` contra la potencia de 2, que es exacta, y no con `<=` contra
  `numeric_limits<T>::max()`. Con `!(d < límite)` también se rechaza el NaN.
- **Cadenas**:
  - escapes `\" \\ \/ \b \f \n \r \t` y `\uXXXX` pasado a UTF-8, con los pares
    sustitutos UTF-16 (`😀` = 😀); una mitad suelta o mal emparejada es
    un error;
  - un carácter de control sin escapar (< 0x20) es un error. Así, una comilla
    olvidada se detecta en el primer salto de línea y no al final del fichero;
  - el UTF-8 que viene sin escapar **pasa tal cual, sin validarlo** (decisión
    abierta). Si algún día hace falta, se valida aquí; de momento, `draw_text` ya
    convierte lo que esté roto en U+FFFD.
- **Fuera de las cadenas, nada de `<cctype>`**: con `std::isdigit` y un `char`
  negativo (cualquier byte de UTF-8 no ASCII, por ejemplo `[á]`) el resultado es
  indefinido, y en Debug el CRT de MSVC aborta. Se usa un `is_digit` propio.
- **Sin escritura (serializar) por ahora**: el juego solo lee. Si hiciera falta
  (guardar partida, herramientas en C++), se añadiría `to_string(Value)`.

## Pruebas (`tests/test_json`)

1 literales y estructura · 2 errores de sintaxis con línea y columna (comas
sobrantes, comentarios) · 3 números (gramática, `-0`, rango, 2^53, locale `es-ES`)
· 4 escapes simples · 5 controles y cadenas sin cerrar · 6 `\u` y pares
sustitutos · 7 UTF-8 sin escapar · 8 claves repetidas · 9 BOM · 10 una escena del
editor · 11 posiciones exactas y bytes no ASCII fuera de las cadenas · 12
accesores (también `as_int` en los bordes de 8, 32 y 64 bits, infinito y NaN, y
que `as_int<bool>` no exista) · 13 anidamiento profundo. El 13 va el último:
si la pila se desborda, el programa muere ahí, y los demás casos ya se han visto.

## Pendiente

- G4: cargador de niveles en el juego, probado con una escena real guardada por el
  editor (aún no hay ninguna en `tests/assets/`).
- Validar el UTF-8 sin escapar, si llega a hacer falta.
- glTF: leerá `accessors`/`bufferViews`/`buffers`, y en el `.glb` el trozo binario.
