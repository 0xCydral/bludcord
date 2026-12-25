// Scales a captured picture once and turns it into NV12 (BT.709, limited range), as encoders take it.
// shrink.py compiles this into shrink_shaders.inc, which is checked in; nothing is compiled while Krew runs.
Texture2D<float4> from : register(t0);

cbuffer Sizes : register(b0) {
    float2 size;   // of what is read, in pixels
    float2 step_;  // pixels read for one written, both ways
};

float4 whole_vs(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}

float3 to_light(float3 c) { return c <= 0.04045 ? c / 12.92 : pow(abs(c + 0.055) / 1.055, 2.4); }
float3 from_light(float3 c)
{
    c = saturate(c);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(abs(c), 1 / 2.4) - 0.055;
}

// Lanczos over three lobes, as wide as the step is.
float weight(float x)
{
    x = abs(x);
    if (x < 1e-4) return 1;
    if (x >= 3) return 0;
    x *= 3.14159265;
    return 3 * sin(x) * sin(x / 3) / (x * x);
}

float3 along(float2 at, float2 way, bool light)
{
    float s = dot(step_, way), wide = max(s, 1), n = dot(size, way);
    float center = dot(at, way) * s;
    float2 other = floor(at) * (1 - way);
    float3 sum = 0;
    float all = 0;
    int first = int(ceil(center - 3 * wide - 0.5)), last = int(floor(center + 3 * wide - 0.5));
    for (int i = first; i <= last; ++i) {
        float w = weight((i + 0.5 - center) / wide);
        float3 c = from.Load(int3(other + way * clamp(float(i), 0, n - 1), 0)).rgb;
        sum += (light ? to_light(c) : c) * w;
        all += w;
    }
    return sum / all;
}

float4 across_ps(float4 at : SV_Position) : SV_Target { return float4(along(at.xy, float2(1, 0), true), 1); }
float4 down_ps(float4 at : SV_Position) : SV_Target { return float4(from_light(along(at.xy, float2(0, 1), false)), 1); }

float y_ps(float4 at : SV_Position) : SV_Target
{
    return (16 + 219 * dot(from.Load(int3(at.xy, 0)).rgb, float3(0.2126, 0.7152, 0.0722))) / 255;
}

// A colour stands between two rows and on the left one of two columns.
float2 uv_ps(float4 at : SV_Position) : SV_Target
{
    int2 p = int2(at.xy) * 2, most = int2(size) - 1;
    float3 c = 0;
    [unroll] for (int y = 0; y < 2; ++y)
        c += from.Load(int3(clamp(p + int2(-1, y), 0, most), 0)).rgb + 2 * from.Load(int3(min(p + int2(0, y), most), 0)).rgb
            + from.Load(int3(min(p + int2(1, y), most), 0)).rgb;
    c /= 8;
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    return (128 + 224 * float2((c.b - l) / 1.8556, (c.r - l) / 1.5748)) / 255;
}
