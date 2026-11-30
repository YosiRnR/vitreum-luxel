cmake_minimum_required(VERSION 3.21)

project(test_cameras LANGUAGES CXX)

# Test de caja negra: solo usa la API publica de luxel (cameras.h y math),
# asi que no necesita la carpeta src de luxel ni Vulkan.
add_executable(test_cameras
    src/test_cameras.cpp
    # M4: fit_model es de la aplicación (solo API pública); se prueba aquí.
    ${CMAKE_CURRENT_SOURCE_DIR}/../test_1/src/model_fit.cpp
)

target_link_libraries(test_cameras
    PRIVATE
        luxel
        luxel_3d    # MeshData (model_fit.h)
)

# R5c: FlyCameraController es de la aplicacion (solo cabecera, solo API
# publica); se prueba aqui junto a la camara que mueve.
target_include_directories(test_cameras
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../test_1/src
)

target_compile_features(test_cameras PRIVATE cxx_std_20)

set_target_properties(test_cameras PROPERTIES
    CXX_EXTENSIONS OFF
)

add_test(NAME test_cameras COMMAND test_cameras)
