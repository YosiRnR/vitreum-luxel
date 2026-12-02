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
static const uint k_frame_camera_pos  = 112;  // float3: la cámara en el mundo (G3b)
static const uint k_frame_fog_color   = 128;  // float3: lineal
static const uint k_frame_fog_params  = 144;  // float2: x = start, y = 1 / (end - start) (0 = sin niebla)

// ObjectRecord (renderer3d.cpp).
static const uint k_object_material_index = 128;

// MaterialRecord (renderer3d.cpp): 48 bytes desde G2.
static const uint k_material_size          = 48;
static const uint k_material_base_color    = 0;    // float4: YA en lineal
static const uint k_material_texture_index = 24;   // uint: hueco bindless
static const uint k_material_sampler_index = 28;   // uint: hueco bindless
static const uint k_material_alpha_cutoff  = 32;   // float: 0 = sin recorte (G2)

// Recorte por alfa con mipmaps (M5d). Cada nivel de mip promedia 2x2 píxeles
// del anterior, ALFA INCLUIDO: una hoja de 1 píxel opaco (1) rodeada de
// transparente (0) se queda en 0,25 en el nivel 1, en 0,06 en el 2... Con el
// umbral en 0,5 la hoja desaparece, y una copa vista de lejos (niveles altos)
// pierde casi todas: el árbol "se queda calvo" con la distancia.
// El arreglo: subir el alfa según el nivel que se lee, alfa *= 1 + nivel * k.
// En el nivel 0 no cambia nada (se ve igual de cerca); cuanto más lejos, más
// se compensa lo que el promedio ha "aguado". k = 0,25 es el valor del
// artículo de Ben Golus ("Anti-aliased Alpha Test: The Esoteric Alpha To
// Coverage"): elegido a ojo, compensa bien la pérdida en las texturas típicas
// de follaje sin engordar demasiado las hojas.
static const float k_mip_alpha_scale = 0.25;

// El alfa para comparar con el umbral, ya compensado por el nivel de mip.
// CalculateLevelOfDetail da el nivel que usaría Sample con esa UV (con sus
// derivadas en el grupo de 2x2 píxeles), recortado a los niveles que existen:
// en una textura sin mipmaps (el sprite de Iria) es 0 y no cambia nada.
float alpha_for_cutoff(Texture2D<float4> tex, SamplerState smp, float2 uv, float alpha)
{
    const float lod = tex.CalculateLevelOfDetail(smp, uv);
    return alpha * (1.0 + max(lod, 0.0) * k_mip_alpha_scale);
}

struct PSInput
{
    float4 position  : SV_Position;
    float3 normal    : NORMAL;
    float2 uv        : TEXCOORD0; // ya escalada por el uv_scale del material
    float3 world_pos : TEXCOORD1; // posición en el mundo
};

// is_front: true si el píxel es de la cara de delante del triángulo (la
// antihoraria vista desde la cámara, el mismo criterio que usa el culling).
// Solo puede ser false en un material two_sided (M5b): con CullMode::Back las
// caras de atrás ni llegan aquí.
float4 ps_main(PSInput input, bool is_front : SV_IsFrontFace) : SV_Target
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
    const float3 cam_pos     = asfloat(frame.Load3(push_constants.frame_offset + k_frame_camera_pos));
    const float3 fog_color   = asfloat(frame.Load3(push_constants.frame_offset + k_frame_fog_color));
    const float2 fog_params  = asfloat(frame.Load2(push_constants.frame_offset + k_frame_fog_params));

    // Hay que normalizar: la interpolación acorta la normal y la escala la
    // estira o la encoge (el suelo, aplastado a 0,2 en Y, la recibe de largo 5
    // y sin esto salía blanco puro).
    //
    // Por detrás (M5b), la normal de la malla apunta HACIA EL OTRO LADO, lejos
    // de la cámara. Sin darle la vuelta, una hoja iluminada por delante se
    // vería igual de iluminada por detrás, aunque el sol esté justo al otro
    // lado (y una hoja a contraluz saldría oscura por los dos). Dándole la
    // vuelta, cada lado se ilumina como si fuera una cara propia.
    float3 normal = normalize(input.normal);
    if (!is_front)
        normal = -normal;
    const float ndotl     = max(dot(normal, light_dir), 0.0);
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
    //
    // El alfa que se compara está compensado por el nivel de mip (M5d, ver
    // alpha_for_cutoff); el que se devuelve no hace falta (opaco, sin blending).
    if (alpha_for_cutoff(tex, smp, input.uv, albedo.a) < material_cutoff)
        discard;

    // Niebla (G3b): d = distancia REAL del píxel a la cámara (calculada aquí
    // con la posición interpolada: interpolar la distancia de los vértices
    // estaría mal en triángulos grandes como el suelo), f = saturate((d -
    // start) * inv_range) (0 sin niebla, 1 toda; inv_range = 0 = apagada) y
    // se mezcla el color YA iluminado: la niebla tapa también su luz.
    float3 lighted_color = albedo.rgb * lighting;
    
    float d = length(input.world_pos - cam_pos);
    float f = saturate((d - fog_params.x) * fog_params.y);
    
    float3 final_color = lerp(lighted_color, fog_color, f);

    return float4(final_color, albedo.a);
}
