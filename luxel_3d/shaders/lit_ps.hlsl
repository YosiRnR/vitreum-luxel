// Pixel shader del material "Lit" de Renderer3D: Lambert + ambiente con una
// luz direccional (R5f-2), con el color del material y su textura (R5f-3).

// Igual que en mesh_vs.hlsl.
struct PushConstants
{
    uint frame_slot;
    uint frame_offset;
    uint objects_slot;
    uint object_offset;
    uint vertices_slot;
    uint materials_slot;
    uint materials_offset;
};

[[vk::push_constant]]
PushConstants push_constants;

[[vk::binding(0, 0)]]
ByteAddressBuffer bindless_buffers[];

[[vk::binding(1, 0)]]
SamplerState bindless_samplers[];

[[vk::binding(2, 0)]]
Texture2D<float4> bindless_textures[];

// FrameData (renderer3d.cpp).
static const uint k_frame_light_dir   = 64;   // float3: HACIA la luz, normalizada
static const uint k_frame_light_color = 80;   // float3: lineal
static const uint k_frame_ambient     = 96;   // float3: lineal

// ObjectRecord (renderer3d.cpp).
static const uint k_object_material_index = 128;

// MaterialRecord (renderer3d.cpp): 48 bytes desde G2.
static const uint k_material_size          = 48;
static const uint k_material_base_color    = 0;    // float4: YA en lineal
static const uint k_material_texture_index = 24;   // uint: hueco bindless
static const uint k_material_sampler_index = 28;   // uint: hueco bindless
static const uint k_material_alpha_cutoff  = 32;   // float: 0 = sin recorte (G2)

struct PSInput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;   // ya escalada por el uv_scale del material
};

float4 ps_main(PSInput input) : SV_Target
{
    ByteAddressBuffer frame     = bindless_buffers[push_constants.frame_slot];
    ByteAddressBuffer objects   = bindless_buffers[push_constants.objects_slot];
    ByteAddressBuffer materials = bindless_buffers[push_constants.materials_slot];

    // El material de este objeto (el mismo en todo el draw: no hace falta
    // NonUniformResourceIndex, a diferencia del Renderer2D).
    const uint material_index   = objects.Load(push_constants.object_offset + k_object_material_index);
    const uint material_offset  = push_constants.materials_offset + material_index * k_material_size;
    const float4 base_color     = asfloat(materials.Load4(material_offset + k_material_base_color));
    const uint texture_index    = materials.Load(material_offset + k_material_texture_index);
    const uint sampler_index    = materials.Load(material_offset + k_material_sampler_index);
    const float material_cutoff = asfloat(materials.Load(material_offset + k_material_alpha_cutoff));

    const float3 light_dir   = asfloat(frame.Load3(push_constants.frame_offset + k_frame_light_dir));
    const float3 light_color = asfloat(frame.Load3(push_constants.frame_offset + k_frame_light_color));
    const float3 ambient     = asfloat(frame.Load3(push_constants.frame_offset + k_frame_ambient));

    // Hay que normalizar: la interpolación acorta la normal y la escala la
    // estira o la encoge (el suelo, aplastado a 0,2 en Y, la recibe de largo 5
    // y sin esto salía blanco puro).
    const float ndotl     = max(dot(normalize(input.normal), light_dir), 0.0);
    const float3 lighting = ambient + light_color * ndotl;

    // Albedo = textura * color del material. Sin pow: una textura _SRGB ya
    // llega en lineal (la GPU la convierte al muestrear, antes de filtrar) y
    // la blanca por defecto vale 1 en los dos espacios.
    Texture2D<float4> tex = bindless_textures[texture_index];
    SamplerState smp      = bindless_samplers[sampler_index];
    const float4 albedo   = tex.Sample(smp, input.uv) * base_color;
    
    // Recorte por alfa (G2): por debajo del alpha_cutoff del material, el
    // píxel se descarta (ni color ni profundidad). Se compara el alfa FINAL
    // (textura * color): un base_color.a que baja hace desaparecer el objeto
    // aunque la textura sea opaca. Con 0 no descarta nunca. dxc lo traduce a
    // OpDemoteToHelperInvocation (feature shaderDemoteToHelperInvocation).
    if (albedo.a < material_cutoff)
        discard;

    return float4(albedo.rgb * lighting, albedo.a);
}
