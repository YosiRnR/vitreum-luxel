// Vertex shader del cubo (R5d, luz en R5e).
//
// Vertex pulling, como en el 6e: no hay vertex buffer "de verdad". Con un
// draw_indexed, SV_VertexID vale el ÍNDICE leído del index buffer, así que es
// directamente el número del CubeVertex que hay que leer.

// Debe coincidir con CubePushConstants (cube_scene.cpp): 12 bytes. Lo mismo en
// cube_ps.hlsl (las push constants son las mismas para las dos etapas).
struct PushConstants
{
    uint frame_data_slot;     // buffer con CubeFrameData (mvp, normales, luz)
    uint frame_data_offset;   // byte donde empieza dentro de ese buffer
    uint vertices_slot;       // hueco bindless del buffer de CubeVertex
};

[[vk::push_constant]]
PushConstants push_constants;

[[vk::binding(0, 0)]]
ByteAddressBuffer bindless_buffers[];

// Tamaño de CubeVertex en bytes (static_assert en cube_mesh.h).
static const uint k_vertex_size = 24;

// Offsets dentro de CubeFrameData (static_assert en cube_scene.cpp).
static const uint k_mvp_offset           = 0;
static const uint k_normal_matrix_offset = 64;

// Lee una Matrix4x4 de luxel de un buffer. Está guardada por columnas, y
// float4x4(a, b, c, d) toma a, b, c, d como FILAS: hay que trasponer (como en
// el 6e). En push constants no hacía falta porque `column_major` lo hacía solo.
float4x4 load_matrix(ByteAddressBuffer buffer, uint offset)
{
    const float4 c0 = asfloat(buffer.Load4(offset + 0));
    const float4 c1 = asfloat(buffer.Load4(offset + 16));
    const float4 c2 = asfloat(buffer.Load4(offset + 32));
    const float4 c3 = asfloat(buffer.Load4(offset + 48));
    return transpose(float4x4(c0, c1, c2, c3));
}

struct VSOutput
{
    float4 position : SV_Position;
    // Normal en el MUNDO (la luz está en el mundo). Se interpola entre los 3
    // vértices; en un cubo los 3 de un triángulo tienen la misma, pero en una
    // esfera no, y por eso el PS la vuelve a normalizar.
    float3 normal : NORMAL;
    // La cara (0..5) para elegir el color en el PS. nointerpolation: es un
    // entero, no tiene sentido mezclarlo entre vértices.
    nointerpolation uint face : FACE_INDEX;
};

VSOutput vs_main(uint id : SV_VertexID)
{
    ByteAddressBuffer vertices   = bindless_buffers[push_constants.vertices_slot];
    ByteAddressBuffer frame_data = bindless_buffers[push_constants.frame_data_slot];

    const uint byte_offset = id * k_vertex_size;
    const float3 pos = asfloat(vertices.Load3(byte_offset));
    const float3 normal = asfloat(vertices.Load3(byte_offset + 12));

    const float4x4 mvp = load_matrix(frame_data, push_constants.frame_data_offset + k_mvp_offset);
    const float4x4 normal_mat = load_matrix(frame_data, push_constants.frame_data_offset + k_normal_matrix_offset);

    VSOutput output;
    output.position = mul(mvp, float4(pos, 1.0));
    // La normal es una DIRECCIÓN: solo la 3x3 de arriba a la izquierda (sin
    // traslación). Puede salir sin longitud 1: el PS la normaliza.
    output.normal = mul((float3x3)normal_mat, normal);
    output.face = id / 4;
    return output;
}
