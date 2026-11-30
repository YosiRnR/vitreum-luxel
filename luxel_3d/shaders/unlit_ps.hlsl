// Pixel shader del material "Unlit" de Renderer3D (R5f-3): el color del
// material y su textura, SIN luz (no mira ni la normal ni el FrameData). Para
// lo que "brilla solo": un cielo, un marcador, un objeto de depuración.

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

// ObjectRecord (renderer3d.cpp).
static const uint k_object_material_index = 128;

// MaterialRecord (renderer3d.cpp): 48 bytes desde G2.
static const uint k_material_size          = 48;
static const uint k_material_base_color    = 0;    // float4: YA en lineal
static const uint k_material_texture_index = 24;
static const uint k_material_sampler_index = 28;
static const uint k_material_alpha_cutoff  = 32;   // float: 0 = sin recorte (G2)

// La misma salida que mesh_vs.hlsl (aquí la normal no se usa).
struct PSInput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
};

float4 ps_main(PSInput input) : SV_Target
{
    // El material de este objeto, como en lit_ps.hlsl, y textura * color, sin
    // luz (ni normal ni FrameData): el sol de test_1 se ve como un disco plano.
    ByteAddressBuffer objects   = bindless_buffers[push_constants.objects_slot];
    ByteAddressBuffer materials = bindless_buffers[push_constants.materials_slot];
    
    const uint material_index   = objects.Load(push_constants.object_offset + k_object_material_index);
    const uint material_offset  = push_constants.materials_offset + material_index * k_material_size;
    const float4 base_color     = asfloat(materials.Load4(material_offset + k_material_base_color));
    const uint texture_index    = materials.Load(material_offset + k_material_texture_index);
    const uint sampler_index    = materials.Load(material_offset + k_material_sampler_index);
    const float material_cutoff = asfloat(materials.Load(material_offset + k_material_alpha_cutoff));
    
    Texture2D<float4> tex = bindless_textures[texture_index];
    SamplerState smp      = bindless_samplers[sampler_index];
    const float4 albedo   = tex.Sample(smp, input.uv) * base_color;

    // El mismo recorte por alfa que en lit_ps.hlsl (G2; el sprite de Iria es
    // Unlit: el dibujo ya trae su luz y su sombra).
    if (albedo.a < material_cutoff)
        discard;
    
    return albedo;
}
