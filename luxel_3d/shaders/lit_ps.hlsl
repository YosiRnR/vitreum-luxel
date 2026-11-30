// Pixel shader del material "Lit" de Renderer3D (R5f-2): Lambert + ambiente
// con una luz direccional, como el cubo de R5e.

// Igual que en lit_vs.hlsl.
struct PushConstants
{
    uint frame_slot;
    uint frame_offset;
    uint objects_slot;
    uint object_offset;
    uint vertices_slot;
};

[[vk::push_constant]]
PushConstants push_constants;

[[vk::binding(0, 0)]]
ByteAddressBuffer bindless_buffers[];

// FrameData (renderer3d.cpp).
static const uint k_frame_light_dir   = 64;   // float3: HACIA la luz, normalizada
static const uint k_frame_light_color = 80;   // float3: lineal
static const uint k_frame_ambient     = 96;   // float3: lineal

// ObjectRecord (renderer3d.cpp).
static const uint k_object_base_color = 128;  // float4: YA en lineal (lo pasa submit)

struct PSInput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
};

float4 ps_main(PSInput input) : SV_Target
{
    ByteAddressBuffer frame   = bindless_buffers[push_constants.frame_slot];
    ByteAddressBuffer objects = bindless_buffers[push_constants.objects_slot];
    
    const float4 base_color = asfloat(objects.Load4(push_constants.object_offset + k_object_base_color));
    
    const float3 light_dir = asfloat(frame.Load3(push_constants.frame_offset + k_frame_light_dir));
    const float3 light_color = asfloat(frame.Load3(push_constants.frame_offset + k_frame_light_color));
    const float3 ambient = asfloat(frame.Load3(push_constants.frame_offset + k_frame_ambient));

    // Hay que normalizar: la interpolación acorta la normal y la escala la
    // estira o la encoge (el suelo, aplastado a 0,2 en Y, la recibe de largo 5
    // y sin esto salía blanco puro).
    const float ndotl = max(dot(normalize(input.normal), light_dir), 0.0);
    const float3 lighting = ambient + light_color * ndotl;

    // base_color ya llega en LINEAL (submit lo convierte en la CPU, una vez por
    // objeto): aquí no hay pow.
    return float4((float3)base_color * lighting, base_color.a);
}
