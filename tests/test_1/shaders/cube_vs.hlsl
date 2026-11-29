// Vertex shader del cubo (R5d).
//
// Vertex pulling, como en el 6e: no hay vertex buffer "de verdad". Con un
// draw_indexed, SV_VertexID vale el ÍNDICE leído del index buffer, así que es
// directamente el número del CubeVertex que hay que leer.

// Debe coincidir con CubePushConstants (cube_scene.cpp): 68 bytes.
struct PushConstants
{
    // column_major: Matrix4x4 de luxel guarda por columnas; se usa tal cual
    // (igual que view_proj en quad_vs.hlsl). Es proyección * vista * modelo.
    column_major float4x4 mvp;
    uint vertices_slot;     // hueco bindless del buffer de CubeVertex
};

[[vk::push_constant]]
PushConstants push_constants;

[[vk::binding(0, 0)]]
ByteAddressBuffer bindless_buffers[];

// Tamaño de CubeVertex en bytes (static_assert en cube_mesh.h).
static const uint k_vertex_size = 24;

struct VSOutput
{
    float4 position : SV_Position;
    // La cara (0..5) para colorear en el PS. nointerpolation: es un entero,
    // no tiene sentido mezclarlo entre vértices (y los 3 son de la misma cara).
    nointerpolation uint face : FACE_INDEX;
};

// La posición está al principio del CubeVertex (la normal, 12 bytes después).
VSOutput vs_main(uint id : SV_VertexID)
{
    const uint byte_offset = id * k_vertex_size;
    const float3 pos    = asfloat(bindless_buffers[push_constants.vertices_slot].Load3(byte_offset));

    VSOutput output;
    output.position = mul(push_constants.mvp, float4(pos, 1.0));
    output.face = id / 4;
    return output;
}
