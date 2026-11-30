cmake_minimum_required(VERSION 3.21)

project(luxel_3d LANGUAGES CXX)

# luxel_3d: renderer 3D por encima del RHI (docs/renderers-design.md, R5f).
# Igual que luxel_2d: biblioteca APARTE que enlaza con luxel como una
# aplicación, así que solo ve su API pública (el compilador lo vigila).
#
# R5f-1: mallas (Vertex3D, MeshData, Mesh) y generadores.
# R5f-2: Renderer3D con el material "Lit".
add_library(luxel_3d STATIC
    "include/luxel/mesh.h"
    "src/mesh.cpp"
    "src/primitives.cpp"
    "include/luxel/renderer3d.h"
    "src/renderer3d.cpp"
)

# Shaders de Renderer3D, incrustados como cabeceras privadas (lit_vs_spv.h y
# lit_ps_spv.h), igual que los del Renderer2D.
luxel_embed_shaders(luxel_3d
    shaders/lit_vs.hlsl
    shaders/lit_ps.hlsl
)

target_include_directories(luxel_3d
    PUBLIC
        include
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

# PUBLIC: mesh.h y renderer3d.h incluyen cabeceras de luxel (device.h, math...).
target_link_libraries(luxel_3d PUBLIC luxel)

target_compile_features(luxel_3d PUBLIC cxx_std_20)

set_target_properties(luxel_3d PROPERTIES
    CXX_EXTENSIONS OFF
)
