cmake_minimum_required(VERSION 3.21)

project(test_renderer3d LANGUAGES CXX)

# Pruebas de la parte de CPU de luxel_3d (generadores de mallas, orden de dibujo y lector de OBJ), sin GPU ni
# ventana. Como test_renderer2d: no enlaza con luxel_3d (arrastraría la GPU),
# compila aquí el .cpp que prueba y solo necesita ver las cabeceras.
add_executable(test_renderer3d
    src/test_renderer3d.cpp
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/primitives.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/draw_order.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/obj_reader.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/obj_mesh.cpp"
)

target_include_directories(test_renderer3d PRIVATE
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/include"   # luxel/mesh.h
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src"       # draw_order.h, obj_reader.h (caja blanca)
    "$<TARGET_PROPERTY:luxel,SOURCE_DIR>/include"      # lo que incluye mesh.h (device.h, buffer.h...)
)

# Ruta absoluta de tests/assets (sin versionar), para el caso 22: los OBJ de
# Quaternius. Si faltan, el caso se salta. Igual que en test_1.
target_compile_definitions(test_renderer3d PRIVATE
    "LUXEL_TEST_ASSETS_DIR=\"${CMAKE_SOURCE_DIR}/tests/assets\""
)

target_compile_features(test_renderer3d PRIVATE cxx_std_20)

set_target_properties(test_renderer3d PROPERTIES
    CXX_EXTENSIONS OFF
)

add_test(NAME test_renderer3d COMMAND test_renderer3d)
