cmake_minimum_required(VERSION 3.21)

project(luxel_3d LANGUAGES CXX)

# luxel_3d: renderer 3D por encima del RHI (docs/renderers-design.md, R5f).
# Igual que luxel_2d: biblioteca APARTE que enlaza con luxel como una
# aplicación, así que solo ve su API pública (el compilador lo vigila).
#
# R5f-1: mallas (Vertex3D, MeshData, Mesh) y generadores. El Renderer3D y sus
# shaders llegan en R5f-2 (con luxel_embed_shaders, como en luxel_2d).
add_library(luxel_3d STATIC
    "include/luxel/mesh.h"
    "src/mesh.cpp"
    "src/primitives.cpp"
)

target_include_directories(luxel_3d
    PUBLIC
        include
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

# PUBLIC: mesh.h incluye cabeceras de luxel (device.h, buffer.h).
target_link_libraries(luxel_3d PUBLIC luxel)

target_compile_features(luxel_3d PUBLIC cxx_std_20)

set_target_properties(luxel_3d PROPERTIES
    CXX_EXTENSIONS OFF
)
