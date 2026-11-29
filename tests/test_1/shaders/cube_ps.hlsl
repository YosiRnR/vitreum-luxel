// Pixel shader del cubo: color por cara (R5d) iluminado por una luz
// direccional con Lambert + ambiente (R5e).

// Igual que en cube_vs.hlsl (CubePushConstants en cube_scene.cpp).
struct PushConstants
{
    uint frame_data_slot;
    uint frame_data_offset;
    uint vertices_slot;
};

[[vk::push_constant]]
PushConstants push_constants;

[[vk::binding(0, 0)]]
ByteAddressBuffer bindless_buffers[];

// Offsets dentro de CubeFrameData (static_assert en cube_scene.cpp).
static const uint k_light_dir_offset   = 128;   // float3: HACIA la luz, normalizada, en el mundo
static const uint k_light_color_offset = 144;   // float3: lineal
static const uint k_ambient_offset     = 160;   // float3: lineal

struct PSInput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    nointerpolation uint face : FACE_INDEX;
};

// Colores elegidos "a ojo", es decir, en sRGB (como los de un selector de
// color o una textura PNG).
static const float3 k_face_colors[6] =
{
    float3(0.90, 0.20, 0.20), // 0 (+Z): rojo
    float3(0.20, 0.75, 0.30), // 1 (-Z): verde
    float3(0.20, 0.45, 0.90), // 2 (+X): azul
    float3(0.95, 0.80, 0.15), // 3 (-X): amarillo
    float3(0.85, 0.30, 0.85), // 4 (+Y): magenta
    float3(0.15, 0.80, 0.85), // 5 (-Y): cian
};

float4 ps_main(PSInput input) : SV_Target
{
    ByteAddressBuffer frame_data = bindless_buffers[push_constants.frame_data_slot];
    const uint base = push_constants.frame_data_offset;
    const float3 light_dir   = asfloat(frame_data.Load3(base + k_light_dir_offset));
    const float3 light_color = asfloat(frame_data.Load3(base + k_light_color_offset));
    const float3 ambient     = asfloat(frame_data.Load3(base + k_ambient_offset));

    const float3 albedo = k_face_colors[min(input.face, 5u)];

    // La luz se suma en espacio LINEAL y k_face_colors está en sRGB: se pasa a
    // lineal (aproximación pow 2.2). La swapchain es sRGB, así que el hardware
    // convierte el resultado de vuelta a sRGB al escribir.
    const float3 albedo_linear = pow(albedo, 2.2);
    // Normalizar SIEMPRE: la interpolación acorta la normal y la matriz de
    // normales con escala no uniforme también cambia su longitud (con N, la
    // cara +X saldría a 0,5 de largo y la mitad de brillante).
    const float3 normal = normalize(input.normal);
    // Lambert: coseno entre la normal y la dirección hacia la luz, sin bajar
    // de 0 (de espaldas a la luz no hay "luz negativa").
    const float ndotl = max(dot(normal, light_dir), 0.0);
    const float3 lighting = ambient + light_color * ndotl;

    return float4(albedo_linear * lighting, 1.0);
}
