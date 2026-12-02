cmake_minimum_required(VERSION 3.21)

project(luxel_json LANGUAGES CXX)

# luxel_json: lector de JSON hecho a mano (hito J). Igual que luxel_ttf, solo usa la
# biblioteca estándar y no lee ficheros: recibe el texto ya cargado (string_view) y
# devuelve un árbol de Value o un error con línea y columna. Lo usarán el juego
# (niveles del editor, hito G4) y, más adelante, un lector de glTF.
#
# STATIC = una biblioteca .lib que se mete dentro de cada ejecutable que la enlaza.
# Las cabeceras se listan también (no se compilan) para que aparezcan en el IDE.
add_library(luxel_json STATIC
    "include/luxel/json/json.h"
    "src/json.cpp"
)

# PUBLIC: quien enlace con luxel_json ve "include" y escribe <luxel/json/json.h>.
# PRIVATE: "src" solo lo ve la propia biblioteca (sus cabeceras internas, si llega a
# tenerlas). Los tests de caja blanca la añaden a mano, como test_ttf.
target_include_directories(luxel_json
    PUBLIC
        include
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

# PUBLIC también aquí: quien incluya json.h necesita C++20 para compilarla.
target_compile_features(luxel_json PUBLIC cxx_std_20)

# Sin extensiones del compilador (-std=c++20, no gnu++20).
set_target_properties(luxel_json PROPERTIES
    CXX_EXTENSIONS OFF
)
