cmake_minimum_required(VERSION 3.21)

project(test_gltf LANGUAGES CXX)

# Pruebas del lector de glTF de luxel_3d (hito GL, docs/gltf-design.md), sin
# GPU ni ventana. Como test_renderer3d: NO enlaza con luxel_3d (arrastraría la
# GPU); compila aquí los .cpp del lector y ve sus cabeceras privadas (caja
# blanca). Sí enlaza con luxel_json, que es solo std.
add_executable(test_gltf
    src/test_gltf.cpp
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_container.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_base64.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_document.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_accessor.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_element.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_json.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_mesh.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_material.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_model.cpp"
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src/gltf_node.cpp"
)

target_include_directories(test_gltf PRIVATE
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/include"   # luxel/gltf.h
    "$<TARGET_PROPERTY:luxel_3d,SOURCE_DIR>/src"       # gltf_document.h (caja blanca)
    "$<TARGET_PROPERTY:luxel,SOURCE_DIR>/include"      # lo que incluye luxel/mesh.h (device.h, buffer.h...)
)

target_link_libraries(test_gltf PRIVATE luxel_json)

# Ruta absoluta de tests/assets (sin versionar): los modelos de Khronos en
# tests/assets/gltf. Si faltan, esos casos se saltan.
target_compile_definitions(test_gltf PRIVATE
    "LUXEL_TEST_ASSETS_DIR=\"${CMAKE_SOURCE_DIR}/tests/assets\""
)

target_compile_features(test_gltf PRIVATE cxx_std_20)

set_target_properties(test_gltf PROPERTIES
    CXX_EXTENSIONS OFF
)

add_test(NAME test_gltf COMMAND test_gltf)
