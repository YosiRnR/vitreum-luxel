// Pixel shader del material "Unlit" de Renderer3D (R5f-3): el color del
// material y su textura, SIN luz (no mira la normal ni la luz del FrameData;
// sí su niebla, desde G3b). Para lo que "brilla solo": un cielo, un marcador,
// un objeto de depuración, o un sprite que ya trae su luz pintada.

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

// FrameData (renderer3d.cpp), G3b: la niebla.
static const uint k_frame_camera_pos  = 112;  // float3: la cámara en el mundo
static const uint k_frame_fog_color   = 128;  // float3: lineal
static const uint k_frame_fog_params  = 144;  // float2: x = start, y = 1 / (end - start) (0 = sin niebla)

// ObjectRecord (renderer3d.cpp).
static const uint k_object_material_index = 128;

// MaterialRecord (renderer3d.cpp): 48 bytes desde G2.
static const uint k_material_size          = 48;
static const uint k_material_base_color    = 0;    // float4: YA en lineal
static const uint k_material_texture_index = 24;
static const uint k_material_sampler_index = 28;
static const uint k_material_alpha_cutoff  = 32;   // float: 0 = sin recorte (G2)

// Recorte por alfa con mipmaps (M5d): lo mismo que en lit_ps.hlsl (allí está
// explicado). Copiado y no compartido con un #include porque
// luxel_embed_shaders no sigue los #include de los .hlsl (no recompilaría al
// cambiar el incluido).
static const float k_mip_alpha_scale = 0.25;

float alpha_for_cutoff(Texture2D<float4> tex, SamplerState smp, float2 uv, float alpha)
{
    const float lod = tex.CalculateLevelOfDetail(smp, uv);
    return alpha * (1.0 + max(lod, 0.0) * k_mip_alpha_scale);
}

// La misma salida que mesh_vs.hlsl (aquí la normal no se usa).
struct PSInput
{
    float4 position  : SV_Position;
    float3 normal    : NORMAL;
    float2 uv        : TEXCOORD0;
    float3 world_pos : TEXCOORD1; // posición en el mundo
};

float4 ps_main(PSInput input) : SV_Target
{
    // El material de este objeto, como en lit_ps.hlsl, y textura * color, sin
    // luz (no mira la normal): el sol de test_1 se ve como un disco plano. Del
    // FrameData solo usa la niebla.
    ByteAddressBuffer frame     = bindless_buffers[push_constants.frame_slot];
    ByteAddressBuffer objects   = bindless_buffers[push_constants.objects_slot];
    ByteAddressBuffer materials = bindless_buffers[push_constants.materials_slot];
    
    const uint material_index   = objects.Load(push_constants.object_offset + k_object_material_index);
    const uint material_offset  = push_constants.materials_offset + material_index * k_material_size;
    const float4 base_color     = asfloat(materials.Load4(material_offset + k_material_base_color));
    const uint texture_index    = materials.Load(material_offset + k_material_texture_index);
    const uint sampler_index    = materials.Load(material_offset + k_material_sampler_index);
    const float material_cutoff = asfloat(materials.Load(material_offset + k_material_alpha_cutoff));
    
    const float3 cam_pos    = asfloat(frame.Load3(push_constants.frame_offset + k_frame_camera_pos));
    const float3 fog_color  = asfloat(frame.Load3(push_constants.frame_offset + k_frame_fog_color));
    const float2 fog_params = asfloat(frame.Load2(push_constants.frame_offset + k_frame_fog_params));
    
    Texture2D<float4> tex = bindless_textures[texture_index];
    SamplerState smp      = bindless_samplers[sampler_index];
    const float4 albedo   = tex.Sample(smp, input.uv) * base_color;

    // El mismo recorte por alfa que en lit_ps.hlsl (G2; el sprite de Iria es
    // Unlit: el dibujo ya trae su luz y su sombra).
    if (alpha_for_cutoff(tex, smp, input.uv, albedo.a) < material_cutoff)
        discard;
    
    // La misma niebla que en lit_ps.hlsl (G3b): el sprite de Iria también se
    // envuelve en niebla si se aleja.
    float d = length(input.world_pos - cam_pos);
    float f = saturate((d - fog_params.x) * fog_params.y);
    
    float3 final_color = lerp(float3(albedo.xyz), fog_color, f);

    return float4(final_color, albedo.a);
}
