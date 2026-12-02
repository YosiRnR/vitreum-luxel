# Visor de modelos

Herramienta auxiliar para explorar packs de recursos (OBJ + MTL, glTF, GLB). No es
parte del motor: usa three.js 0.160 desde un CDN (hace falta internet la primera vez).

## Abrirlo

Doble clic en `index.html` (se abre en el navegador por defecto; mejor **Chrome o
Edge**, que tienen la API de acceso a carpetas). O desde PowerShell:

    start chrome tools\model_viewer\index.html

1. **Abrir carpeta…** y elige la carpeta del pack (se recorre con subcarpetas).
   También vale arrastrar la carpeta a la ventana. **Alternativa…** usa
   `<input webkitdirectory>` (Firefox, o si la otra falla).
2. Doble clic (o Enter) en un modelo para cargarlo; ↑/↓ pasa al anterior/siguiente.
3. La próxima vez, **Reabrir «carpeta»** (se recuerda en el navegador) y vuelve a
   cargar el último modelo visto.

Ratón: izquierdo gira, derecho o Mayús+arrastrar desplaza, rueda acerca.
Teclas: F encuadra, I oculta el panel de información.

## Texturas

- Si el `.mtl` nombra texturas (`map_Kd`, `bump`...), se usan (rutas relativas al
  `.mtl`; si no existen, se buscan por nombre en toda la carpeta).
- Si no, se busca por el **nombre del material**: `<material>.png/.jpg/.tga`, también
  `<material>s`, `_BaseColor`, `_Albedo`... primero junto al OBJ y en `Textures/`
  vecinas, luego en cualquier sitio. Y `<material>_Normal` como normal map.
  En el panel sale "(por nombre)" cuando la textura se encontró así.
- Materiales OBJ con textura: recorte por alfa (deslizador, 0,5 por defecto).
  "Dos caras" fuerza `DoubleSide` en todo (también en glTF; al quitarlo vuelve lo que
  diga el fichero).
- glTF: materiales PBR tal cual, Draco y meshopt; animaciones en el desplegable.
  KTX2 no está soportado.

## Información

Vértices y triángulos (los vértices son los de GPU: OBJLoader no comparte vértices,
así que salen 3 por triángulo), y para OBJ los contadores del fichero (`v`, `vt`, `vn`,
caras y triángulos tras el abanico), `.mtl`, caja (tamaño, mínimo y máximo),
tamaño de celda de la rejilla y, por material, triángulos y texturas.
