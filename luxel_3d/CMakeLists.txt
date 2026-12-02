cmake_minimum_required(VERSION 3.21)

project(luxel_3d LANGUAGES CXX)

# luxel_3d: renderer 3D por encima del RHI (docs/renderers-design.md, R5f).
# Igual que luxel_2d: biblioteca APARTE que enlaza con luxel como una
# aplicación, así que solo ve su API pública (el compilador lo vigila).
#
# R5f-1: mallas (Vertex3D, MeshData, Mesh) y generadores.
# R5f-2: Renderer3D con el material "Lit".
# R5f-3: materiales (Lit y Unlit, color y textura) y orden de dibujo.
# M: lector de OBJ (parse_obj: texto -> MeshData; no lee ficheros).
# GL: lector de glTF (docs/gltf-design.md; tampoco lee ficheros).
add_library(luxel_3d STATIC
    "include/luxel/mesh.h"
    "src/mesh.cpp"
    "src/primitives.cpp"
    "include/luxel/renderer3d.h"
    "src/renderer3d.cpp"
    "src/draw_order.h"
    "src/draw_order.cpp"
    "include/luxel/obj.h"
    "src/obj_reader.h"
    "src/obj_reader.cpp"
    "src/obj_mesh.cpp"
    "include/luxel/gltf.h"
    "src/gltf_document.h"
    "src/gltf_container.cpp"
    "src/gltf_base64.cpp"
    "src/gltf_document.cpp"
    "src/gltf_accessor.cpp"
    "src/gltf_element.cpp"
    "src/gltf_json.h"
    "src/gltf_json.cpp"
    "src/gltf_mesh.cpp"
    "src/gltf_material.cpp"
    "src/gltf_model.cpp"
    "src/gltf_node.cpp"
)

# Shaders de Renderer3D, incrustados como cabeceras privadas (mesh_vs_spv.h,
# lit_ps_spv.h...), igual que los del Renderer2D. El VS es común a los dos
# materiales; cada tipo de material tiene su PS (y su pipeline).
luxel_embed_shaders(luxel_3d
    shaders/mesh_vs.hlsl
    shaders/lit_ps.hlsl
    shaders/unlit_ps.hlsl
)

target_include_directories(luxel_3d
    PUBLIC
        include
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

# PUBLIC: mesh.h y renderer3d.h incluyen cabeceras de luxel (device.h, math...).
target_link_libraries(luxel_3d PUBLIC luxel)

# PRIVATE: el lector de glTF usa luxel_json por dentro; la cabecera pública
# luxel/gltf.h no lo ve.
target_link_libraries(luxel_3d PRIVATE luxel_json)

target_compile_features(luxel_3d PUBLIC cxx_std_20)

set_target_properties(luxel_3d PROPERTIES
    CXX_EXTENSIONS OFF
)
