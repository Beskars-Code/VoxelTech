struct VoxelCoverage
{
    // Half-open intervals have exact complements, including at 0 and 1.
    float Hash(uint3 cell, uint seed)
    {
        uint value = cell.x * 0x8da6b343u ^ cell.y * 0xd8163841u ^ cell.z * 0xcb1ab31fu ^ seed;
        value ^= value >> 16u;
        value *= 0x7feb352du;
        value ^= value >> 15u;
        value *= 0x846ca68bu;
        value ^= value >> 16u;
        return (float(value & 0x007fffffu) + 0.5) / 8388608.0;
    }
    float Threshold(float3 worldCm, uint seed)
    {
        return Hash(asuint(int3(floor(worldCm * 0.31 + 0.0001))), seed);
    }
    float NearContribution(Texture2D mask, SamplerState maskSampler, float3 worldCm, float4 bounds)
    {
        float2 uv = (worldCm.xy - bounds.xy) / max(bounds.z, 1.0);
        if (any(uv < 0.0) || any(uv >= 1.0)) { return 0.0; }
        return saturate(mask.SampleLevel(maskSampler, uv, 0).r);
    }
    float Near(Texture2D mask, SamplerState maskSampler, float3 worldCm, float4 bounds, float enabled)
    {
        if (enabled < 0.5) { return 1.0; }
        return Threshold(worldCm, 0u) < NearContribution(mask, maskSampler, worldCm, bounds) ? 1.0 : 0.0;
    }
    float Far(Texture2D mask, SamplerState maskSampler, float3 worldCm, float4 bounds, float enabled, float2 interval, float2 pixel)
    {
        if (enabled < 0.5) { return 0.0; }
        float nearOwner = Near(mask, maskSampler, worldCm, bounds, enabled);
        // Different LOD surfaces may stand at different heights; ownership must agree along the view's pixel ray.
        float lod = Hash(uint3(uint2(floor(pixel)), 0u), 0x68bc21ebu);
        float lodOwner = lod >= interval.x && lod < interval.y ? 1.0 : 0.0;
        return (1.0 - nearOwner) * lodOwner;
    }
};
