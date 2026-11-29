// Pixel shader del cubo (R5d): un color liso por cara, para distinguirlas
// antes de que haya luz (R5e).

struct PSInput
{
    float4 position : SV_Position;
    nointerpolation uint face : FACE_INDEX;
};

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
    const uint idx = min(input.face, 5u);
    return float4(k_face_colors[idx], 1.0);
}
