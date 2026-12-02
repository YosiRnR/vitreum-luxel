cmake_minimum_required(VERSION 3.21)

# Iria 2.5D: el primer juego sobre el motor (hito G). Iria (sprite 2D, desde
# G2) avanza en X por un mundo 3D con algo de profundidad en Z: suelo,
# decorado en OBJ y cámara que la sigue de lado.
#
# No es un test: vive en games/ y es una aplicación más, como lo sería un juego
# de verdad. Solo usa la API pública de las bibliotecas.
project(iria25d LANGUAGES CXX)

# Algunas piezas de aplicación ya escritas para test_1 (teclado, fuente TTF,
# carga de OBJ, fit_model, el controlador de Iria y stb_image) se compilan
# también aquí, tal cual, desde su carpeta. Es provisional: cuando haya capa
# de motor (R6) se mudarán a una biblioteca común y este bloque desaparecerá.
# Así no hay dos copias que mantener mientras tanto.
set(TEST_1_SRC "${CMAKE_SOURCE_DIR}/tests/test_1/src")

add_executable(iria25d
    src/main.cpp
    src/game.h
    src/game.cpp
    src/image_loading.h
    src/image_loading.cpp
    src/parallax.h
    src/parallax.cpp
    src/nature.h
    src/nature.cpp
    src/gltf_library.h
    src/gltf_library.cpp
    # Prestadas de test_1 (ver arriba):
    "${TEST_1_SRC}/keyboard_state.h"
    "${TEST_1_SRC}/iria_controller.h"
    "${TEST_1_SRC}/stb_image.h"
    "${TEST_1_SRC}/ttf_font.h"
    "${TEST_1_SRC}/ttf_font.cpp"
    "${TEST_1_SRC}/obj_model.h"
    "${TEST_1_SRC}/obj_model.cpp"
    "${TEST_1_SRC}/model_fit.h"
    "${TEST_1_SRC}/model_fit.cpp"
)

# Para que '#include "keyboard_state.h"' encuentre las prestadas.
target_include_directories(iria25d PRIVATE "${TEST_1_SRC}")

target_link_libraries(iria25d
    PRIVATE
        vitreum     # ventana y teclado
        luxel_2d    # HUD (arrastra luxel)
        luxel_3d    # Renderer3D, Mesh, parse_obj
        luxel_ttf   # la fuente del HUD con el rasterizador propio
)

target_compile_features(iria25d PRIVATE cxx_std_20)

target_compile_definitions(iria25d PRIVATE
    UNICODE
    _UNICODE
    # obj_model.cpp busca los ficheros en LUXEL_TEST_ASSETS_DIR. Por ahora el
    # juego comparte los recursos de los tests (sprites de Iria, OBJ...);
    # si el juego llega a tener los suyos, tendrá su propia carpeta.
    "LUXEL_TEST_ASSETS_DIR=\"${CMAKE_SOURCE_DIR}/tests/assets\""
)

set_target_properties(iria25d PROPERTIES
    CXX_EXTENSIONS OFF
)
