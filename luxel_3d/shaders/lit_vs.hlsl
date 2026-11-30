// Vertex shader del material "Lit" de Renderer3D (R5f-2).
//
// Vertex pulling: con draw_indexed, SV_VertexID es el índice leído del index
// buffer = el número del Vertex3D que hay que leer.

// Debe coincidir con PushConstants de renderer3d.cpp (20 bytes) y con lit_ps.hlsl.
struct PushConstants
{
    uint frame_slot;      // FrameData: view_proj y la luz
    uint frame_offset;
    uint objects_slot;    // ObjectRecord de ESTE objeto
    uint object_offset;   // byte donde empieza su registro
    uint vertices_slot;   // Vertex3D de su malla
};

[[vk::push_constant]]
PushConstants push_constants;

[[vk::binding(0, 0)]]
ByteAddressBuffer bindless_buffers[];

// Vertex3D (luxel/mesh.h): position[3], normal[3], uv[2] = 32 bytes.
static const uint k_vertex_size     = 32;
static const uint k_vertex_position = 0;
static const uint k_vertex_normal   = 12;
static const uint k_vertex_uv       = 24;

// FrameData (renderer3d.cpp).
static const uint k_frame_view_proj = 0;

// ObjectRecord (renderer3d.cpp).
static const uint k_object_model         = 0;
static const uint k_object_normal_matrix = 64;

// Una Matrix4x4 de luxel guardada en un buffer (por columnas): float4x4(a, b,
// c, d) toma sus argumentos como FILAS, así que hay que trasponer (como en R5e).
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
    float3 normal   : NORMAL;     // en el MUNDO; el PS la normaliza
    float2 uv       : TEXCOORD0;  // sin usar hasta R5f-3 (texturas), pero ya viaja
};

VSOutput vs_main(uint id : SV_VertexID)
{
    ByteAddressBuffer vertices = bindless_buffers[push_constants.vertices_slot];
    ByteAddressBuffer frame    = bindless_buffers[push_constants.frame_slot];
    ByteAddressBuffer objects  = bindless_buffers[push_constants.objects_slot];

    VSOutput output;

    // view_proj es del lote (FrameData); model y normal_matrix, de este objeto
    // (su ObjectRecord). Todo offset va sumado al de su reserva.
    const float4x4 view_proj  = load_matrix(frame, push_constants.frame_offset + k_frame_view_proj);
    const float4x4 model      = load_matrix(objects, push_constants.object_offset + k_object_model);
    const float4x4 normal_mat = load_matrix(objects, push_constants.object_offset + k_object_normal_matrix);
    
    const uint byte_offset = id * k_vertex_size;
    const float3 pos    = asfloat(vertices.Load3(byte_offset));
    const float3 normal = asfloat(vertices.Load3(byte_offset + k_vertex_normal));
    const float2 uvs    = asfloat(vertices.Load2(byte_offset + k_vertex_uv));
    
    // La matriz más interna se aplica primero: model lleva el vértice al mundo
    // y view_proj, del mundo al recorte (no hay MVP hecha en la CPU).
    output.position = mul(view_proj, mul(model, float4(pos, 1.0)));
    // La normal es una dirección: solo la 3x3 (sin traslación). Sale con la
    // longitud que le dé la escala; el PS la normaliza.
    output.normal   = mul((float3x3) normal_mat, normal);
    output.uv       = uvs;
    return output;
}
