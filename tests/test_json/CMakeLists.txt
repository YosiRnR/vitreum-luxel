cmake_minimum_required(VERSION 3.21)

project(test_json LANGUAGES CXX)

# Pruebas de luxel_json (hito J), sin GPU ni ventana ni ficheros: todo el JSON va
# escrito en el propio test.
add_executable(test_json
    src/test_json.cpp
)

# Enlazar con luxel_json trae también su carpeta include (es PUBLIC) y C++20.
target_link_libraries(test_json PRIVATE luxel_json)

target_compile_features(test_json PRIVATE cxx_std_20)

set_target_properties(test_json PROPERTIES
    CXX_EXTENSIONS OFF
)

# Para que "ctest" lo ejecute junto a los demás.
add_test(NAME test_json COMMAND test_json)
