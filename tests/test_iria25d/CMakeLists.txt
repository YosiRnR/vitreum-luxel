cmake_minimum_required(VERSION 3.21)

project(test_iria25d LANGUAGES CXX)

# Pruebas de la lógica del juego Iria 2.5D (games/iria25d) que no necesita GPU
# ni ventana: cuentas como el parallax del fondo (G3a). Como test_renderer2d,
# no enlaza con el juego (es un ejecutable, no una biblioteca): compila aquí
# el .cpp que prueba y solo necesita ver su carpeta para las cabeceras.
set(IRIA25D_SRC "${CMAKE_SOURCE_DIR}/games/iria25d/src")

add_executable(test_iria25d
    src/test_iria25d.cpp
    "${IRIA25D_SRC}/parallax.cpp"
)

target_include_directories(test_iria25d PRIVATE "${IRIA25D_SRC}")

target_compile_features(test_iria25d PRIVATE cxx_std_20)

set_target_properties(test_iria25d PROPERTIES
    CXX_EXTENSIONS OFF
)

add_test(NAME test_iria25d COMMAND test_iria25d)
