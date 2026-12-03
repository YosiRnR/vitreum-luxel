cmake_minimum_required(VERSION 3.21)

project(test_math LANGUAGES CXX)

# Pruebas de las matemáticas de luxel (hito A: cuaterniones), sin GPU. NO
# enlaza con luxel (arrastraría Vulkan): ve sus cabeceras públicas y compila
# aquí el único .cpp de matemáticas que hace falta (slerp).
add_executable(test_math
    src/test_math.cpp
    "$<TARGET_PROPERTY:luxel,SOURCE_DIR>/src/quaternion.cpp"
)

target_include_directories(test_math PRIVATE
    "$<TARGET_PROPERTY:luxel,SOURCE_DIR>/include"
)

target_compile_features(test_math PRIVATE cxx_std_20)

set_target_properties(test_math PROPERTIES
    CXX_EXTENSIONS OFF
)

add_test(NAME test_math COMMAND test_math)
