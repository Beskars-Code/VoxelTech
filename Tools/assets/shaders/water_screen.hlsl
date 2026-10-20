// What the near water reads from the scene behind it, for refraction and screen-space reflections: the scene color the
// translucent pass copies before it draws (the material needs a SceneColor node in its graph, or no copy is made) and the
// scene depth, at any screen position. Colors come back in the units the emissive color is in: the copy is stored
// pre-exposed and encoded, and DecodeSceneColorForMaterialNode undoes both.
struct VoxelWaterScreen
{
    // The scene's depth at a buffer UV along the view axis, in centimeters; where only sky stands, 10 million.
    float Depth(float2 bufferUV)
    {
        uint2 pixel = (uint2)(ClampSceneTextureUV(bufferUV, 0) * View.BufferSizeAndInvSize.xy);
        float deviceZ = LookupDeviceZ(pixel);
        return deviceZ > 0.0 ? ConvertFromDeviceZ(deviceZ) : 1.0e7;
    }
    float3 Color(float2 bufferUV)
    {
        return DecodeSceneColorForMaterialNode(ClampSceneTextureUV(bufferUV, 0));
    }
    // Fades a view position out toward the edges of the view, where what a ray meets cannot be trusted.
    float EdgeFade(float2 viewportUV)
    {
        float2 edge = min(viewportUV, 1.0 - viewportUV);
        return saturate(min(edge.x, edge.y) / 0.08);
    }
    // Marches the ray from P (translated world, centimeters) along R across the view against the scene depth: in rgb the
    // color it meets, in alpha how sure the hit is (0 when it finds nothing). Steps are even on the screen, with the
    // depth interpolated the way a camera sees it; the first crossing behind the scene within a thickness is refined by
    // halving. A ray that crosses nothing ends where its direction vanishes, and takes the color there: the sky's,
    // clouds and sun included, or what stands there (the far shore's haze) if the ray runs behind it.
    float4 March(float3 P, float3 R, float jitter)
    {
        float4 clip0 = mul(float4(P, 1.0), View.TranslatedWorldToClip);
        float4 clip1 = mul(float4(P + R * 1.0e6, 1.0), View.TranslatedWorldToClip);
        const float nearW = 10.0;
        if (clip1.w < nearW)
        {
            clip1 = lerp(clip0, clip1, (clip0.w - nearW) / max(clip0.w - clip1.w, 1e-3));
        }
        float2 uv0 = clip0.xy / clip0.w * float2(0.5, -0.5) + 0.5;
        float2 uv1 = clip1.xy / clip1.w * float2(0.5, -0.5) + 0.5;
        float k0 = 1.0 / clip0.w;
        float k1 = 1.0 / clip1.w;
        float2 delta = uv1 - uv0;
        // How far along the line (0 to 1) it stays in the view.
        float2 toEdge = float2(delta.x > 0.0 ? (1.0 - uv0.x) / delta.x : (delta.x < 0.0 ? -uv0.x / delta.x : 1.0e9),
                               delta.y > 0.0 ? (1.0 - uv0.y) / delta.y : (delta.y < 0.0 ? -uv0.y / delta.y : 1.0e9));
        float last = min(1.0, min(toEdge.x, toEdge.y));
        if (last < 1e-4)
        {
            return float4(0.0, 0.0, 0.0, 0.0);
        }
        const int steps = 32;
        float previous = 0.0;
        float previousW = clip0.w;
        float hit = -1.0;
        [loop]
        for (int i = 0; i < steps; i++)
        {
            float f = last * (i + 0.25 + 0.75 * jitter) / steps;
            float rayW = 1.0 / lerp(k0, k1, f);
            float gap = rayW - Depth(ViewportUVToBufferUV(lerp(uv0, uv1, f)));
            if (gap > 0.0 && gap < max(0.05 * rayW, 1.25 * (rayW - previousW)))
            {
                float low = previous;
                float high = f;
                [unroll]
                for (int j = 0; j < 6; j++)
                {
                    float mid = 0.5 * (low + high);
                    float midGap = 1.0 / lerp(k0, k1, mid) - Depth(ViewportUVToBufferUV(lerp(uv0, uv1, mid)));
                    if (midGap > 0.0) { high = mid; } else { low = mid; }
                }
                hit = high;
                break;
            }
            previous = f;
            previousW = rayW;
        }
        if (hit >= 0.0)
        {
            float2 uv = lerp(uv0, uv1, hit);
            return float4(Color(ViewportUVToBufferUV(uv)), EdgeFade(uv));
        }
        float2 end = lerp(uv0, uv1, last);
        float2 endBuffer = ViewportUVToBufferUV(end);
        float endDepth = Depth(endBuffer);
        if (endDepth >= 1.0e6 || 1.0 / lerp(k0, k1, last) > endDepth)
        {
            return float4(Color(endBuffer), EdgeFade(end));
        }
        return float4(0.0, 0.0, 0.0, 0.0);
    }
};
