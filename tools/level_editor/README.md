# Editor de niveles (provisional)

Compone escenas para Iria 2.5D con modelos OBJ/glTF/GLB y las guarda en JSON.
Herramienta auxiliar, NO es parte del motor: usa three.js 0.160 desde un CDN.
La carga de modelos es una copia de la de `tools/model_viewer` (un módulo JS
compartido no se puede importar abriendo la página con doble clic, desde `file://`).

## Abrirlo

Doble clic en `index.html` (Chrome o Edge), o:

    start chrome tools\level_editor\index.html

1. **Abrir carpeta…** -> elige **`tests/assets`** (no la del pack): así las rutas de
   los modelos en el JSON son relativas a la misma carpeta que usa el juego
   (`LUXEL_TEST_ASSETS_DIR`), y el editor encuentra también el suelo de ambientCG y
   la hoja de Iria para las guías.
2. Añade modelos: doble clic o Enter en la lista, o arrástralos a la vista (caen
   en el suelo donde los sueltes).
3. **Guardar** (Ctrl+S) escribe el `.json` donde elijas; luego Ctrl+S lo sobrescribe
   sin preguntar. Ctrl+Mayús+S = guardar como. **Abrir…** (o soltar el `.json` en la
   ventana) lo vuelve a cargar.

Si cierras sin guardar, la escena se recupera sola al volver a abrir el editor
(autoguardado en el navegador); los modelos aparecen como cubos rojos de alambre
hasta que abras la carpeta de recursos.

## Controles

| | |
|---|---|
| Clic izquierdo | seleccionar (en vacío: deseleccionar) |
| Ctrl/Mayús+clic | añadir o quitar de la selección |
| Alt+arrastrar | seleccionar con un rectángulo (con Ctrl/Mayús, añade) |
| Ctrl+A | seleccionar todo |
| Flechas / RePág, AvPág | mover lo seleccionado un paso en X/Z / en Y (Mayús: x4) |
| `,` / `.` | girar lo seleccionado un paso en Y |
| Arrastrar izq. / der. / rueda | girar / desplazar / acercar la vista |
| G / R / S | gizmo de mover / girar / escalar |
| L | ejes del mundo o del objeto |
| Ajuste | pasos de 0,5 u, 15° y 0,1 de escala (cambiables) |
| B | apoyar en el suelo (la y mínima del modelo a 0) |
| Ctrl+D / Supr | duplicar / borrar |
| Ctrl+Z / Ctrl+Y | deshacer / rehacer |
| F | encuadrar la selección (o toda la escena) |
| V | vista del juego (cámara a 3 de alto, 10 en Z, cabeceo -0,22, 50° de FOV) |
| Esc | deseleccionar (o salir del pincel) |
| P | pincel de esparcir (ver abajo) |

## Esparcir (hierba, flores, piedrecitas...)

Panel "Esparcir", abajo a la izquierda:

1. **Paleta**: selecciona un modelo en la lista y pulsa **+ Modelo seleccionado**
   (o arrástralo a la paleta). Cada uno tiene un **peso**: con 2 sale el doble de veces
   que con 1; con 0 no sale.
2. **Pincel** (tecla P): arrastrar con el botón izquierdo pinta; con **Mayús** borra
   (solo modelos de la paleta, salvo que marques "Borrar cualquier objeto").
   `[` `]` o `+` `-` cambian el radio. Mientras está activo, girar la vista va con el
   botón central (el derecho sigue desplazando y la rueda acerca). Esc o P para salir.
3. Ajustes:
   - **Densidad**: objetos por m² como máximo; pasar dos veces por el mismo sitio no
     amontona más.
   - **Separación**: distancia mínima a cualquier otro objeto (también a los árboles y
     rocas colocados a mano).
   - **Escala** al azar entre dos valores, **giro al azar** en Y.
   - **Fuera del camino de Iria** (x ±28, z ±1,5) y **solo dentro del suelo**.

Cada pincelada entera es un solo paso de deshacer. Lo pintado son objetos normales de
la escena, así que el JSON no cambia de formato (miles de líneas si pintas mucho). La
paleta y los ajustes se recuerdan en el navegador.

Rendimiento: los objetos se dibujan con instancing (un `InstancedMesh` por malla de
cada modelo), así que miles de hierbas son unas pocas llamadas de dibujo (1.377 objetos
= 11 llamadas, menos de 1 ms por frame en la RX 9060 XT). Los modelos con esqueleto
(glTF animados) no se instancian.

## Varios objetos a la vez

Con más de uno seleccionado, el gizmo mueve, gira o escala el grupo alrededor de su
centro, y Supr, Ctrl+D, B (al suelo) y las flechas actúan sobre todos. En
Propiedades: **Seleccionar iguales** (todos los objetos con ese modelo: útil para
retocar toda la hierba de un tipo), **A la paleta** y, con varios, **Giro al azar**.
La lista de la escena tiene un filtro (Enter selecciona todo lo filtrado), Ctrl+clic
para sumar y Mayús+clic para un tramo.

## Miniaturas

La lista de recursos y la paleta muestran una miniatura de cada modelo. Se generan al
verse en la lista (una por frame, cuando el modelo y sus texturas han cargado) con un
segundo renderer pequeño, y se pierden al recargar la página.

El panel de la derecha lista los objetos (doble clic: encuadrar) y permite escribir
nombre, posición, giro (en grados) y escala a mano.

Guías (medidas de `games/iria25d/src/game.cpp`, solo visuales, no se guardan): el
suelo de 60 x 27 (x de -30 a 30, z de -20 a 7), el camino de Iria en amarillo
(x ±28, z ±1,5) e Iria a escala (2,6 de alto) en el origen. "Niebla" imita la del
juego (de 11 a 28), aunque three.js la mide en profundidad y el motor en distancia.

## Formato del JSON

    {
      "format": "luxel-scene",
      "version": 1,
      "assets_root": "assets",
      "rotation_order": "YXZ",
      "objects": [
        { "name": "MapleTree_1", "model": "Quaternius Ultimate Stylized Nature Pack/OBJ/MapleTree_1.obj",
          "position": [-0.5, 0, -5], "rotation": [0, 1.5708, 0], "scale": [1, 1, 1] }
      ]
    }

- `model`: ruta relativa a la carpeta de recursos abierta (`assets_root` es solo
  informativo: el nombre de esa carpeta). Separador `/`.
- Unidades del mundo del juego; +Y arriba, mano derecha (como luxel).
- `rotation` en **radianes**; orden `YXZ`: la matriz del objeto es
  `T * Ry * Rx * Rz * S` (la misma composición que `Camera3D`). Casi todo lo que se
  coloca solo gira en Y.
- El modelo se usa con su origen tal cual viene en el fichero (sin `fit_model`).
- Una línea por objeto, para que los diffs de git se lean bien.

Si una escena se guardó con otra carpeta raíz, el editor acepta modelos cuya ruta
termine en la guardada (o al revés), pero los nuevos se guardarán con la ruta de la
carpeta abierta: mejor abrir siempre la misma.
