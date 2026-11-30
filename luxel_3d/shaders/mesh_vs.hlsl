// Vertex shader de Renderer3D, común a todos los materiales (Lit y Unlit):
// el VS no depende de cómo se colorea el píxel (R5f-2, compartido desde R5f-3).
//
// Vertex pulling: con draw_indexed, SV_VertexID es el índice leído del index
// buffer = el número del Vertex3D que hay que leer.

// Debe coincidir con PushConstants de renderer3d.cpp (28 bytes) y con los PS.
struct PushConstants
{
    uint frame_slot;         // FrameData: view_proj y la luz
    uint frame_offset;
    uint objects_slot;       // ObjectRecord de ESTE objeto
    uint object_offset;      // byte donde empieza su registro
    uint vertices_slot;      // Vertex3D de su malla
    uint materials_slot;     // tabla de MaterialRecord
    uint materials_offset;   // byte donde empieza la tabla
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
static const uint k_object_model          = 0;
static const uint k_object_normal_matrix  = 64;
static const uint k_object_material_index = 128;
static const uint k_object_uv_rect        = 144;   // float4: UvRect (min.x, min.y, max.x, max.y), G2

// MaterialRecord (renderer3d.cpp): 48 bytes desde G2.
static const uint k_material_size     = 48;
static const uint k_material_uv_scale = 16;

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

// world_pos (G3b): la posición en el MUNDO, para la niebla del PS; el
// rasterizador la interpola y cada píxel recibe la suya. VS y PS casan salida
// y entrada por la semántica (TEXCOORD1 en los dos PSInput).
struct VSOutput
{
    float4 position  : SV_Position;
    float3 normal    : NORMAL;    // en el MUNDO; el PS la normaliza
    float2 uv        : TEXCOORD0; // ya multiplicada por el uv_scale del material
    float3 world_pos : TEXCOORD1; // posición en el mundo
};

VSOutput vs_main(uint id : SV_VertexID)
{
    ByteAddressBuffer vertices  = bindless_buffers[push_constants.vertices_slot];
    ByteAddressBuffer frame     = bindless_buffers[push_constants.frame_slot];
    ByteAddressBuffer objects   = bindless_buffers[push_constants.objects_slot];
    ByteAddressBuffer materials = bindless_buffers[push_constants.materials_slot];

    // view_proj es del lote (FrameData); model y normal_matrix, de este objeto
    // (su ObjectRecord). Todo offset va sumado al de su reserva.
    const float4x4 view_proj  = load_matrix(frame, push_constants.frame_offset + k_frame_view_proj);
    const float4x4 model      = load_matrix(objects, push_constants.object_offset + k_object_model);
    const float4x4 normal_mat = load_matrix(objects, push_constants.object_offset + k_object_normal_matrix);
    const float4 uv_rect      = asfloat(objects.Load4(push_constants.object_offset + k_object_uv_rect));

    // El material del objeto: aquí solo hace falta su uv_scale (la escala se
    // aplica por vértice; interpolar uv * s es lo mismo que interpolar uv y
    // multiplicar en cada píxel, y más barato).
    const uint material_index  = objects.Load(push_constants.object_offset + k_object_material_index);
    const uint material_offset = push_constants.materials_offset + material_index * k_material_size;
    const float2 uv_scale      = asfloat(materials.Load2(material_offset + k_material_uv_scale));

    const uint byte_offset = id * k_vertex_size;
    const float3 pos    = asfloat(vertices.Load3(byte_offset + k_vertex_position));
    const float3 normal = asfloat(vertices.Load3(byte_offset + k_vertex_normal));
    const float2 uv     = asfloat(vertices.Load2(byte_offset + k_vertex_uv));

    VSOutput output;
    // La matriz más interna se aplica primero: model lleva el vértice al mundo
    // y view_proj, del mundo al recorte (no hay MVP hecha en la CPU).
    float4 position  = mul(model, float4(pos, 1.0));
    output.position  = mul(view_proj, position);
    output.world_pos = float3(position.xyz);
    // La normal es una dirección: solo la 3x3 (sin traslación). Sale con la
    // longitud que le dé la escala; el PS la normaliza.
    output.normal    = mul((float3x3) normal_mat, normal);
    output.uv        = uv * uv_scale;
    

    // El trozo de textura de ESTE objeto (UvRect, G2): la UV ya escalada se
    // lleva a [min, max]:  uv' = min + uv * (max - min). Por defecto
    // (0,0)-(1,1): no cambia. Con min.x > max.x el factor es negativo y la U
    // recorre el trozo de derecha a izquierda: espejo horizontal (Iria
    // mirando a la izquierda). Se aplica DESPUÉS de uv_scale: con escala > 1 y
    // Repeat la UV se saldría del trozo a las celdas vecinas (para sprites,
    // escala 1).
    const float2 uv_min = uv_rect.xy;
    const float2 uv_max = uv_rect.zw;
    output.uv = uv_min + output.uv * (uv_max - uv_min);
   
    
    return output;
}
