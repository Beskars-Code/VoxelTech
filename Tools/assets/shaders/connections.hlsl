// A cutout block extends its carved edge band into touching blocks of its family.
// Contacts use world block axes: +x, -x, +y, -y, +z, -z. Unconnected edges keep their original samples.
struct VoxelConnections
{
    float Depth;
    float3 LowSides;
    float3 HighSides;

    void Init(float depth, float contacts)
    {
        Depth = round(depth * 255.0);
        int sides = (int)round(contacts * 255.0);
        LowSides = float3((sides >> 1) & 1, (sides >> 3) & 1, (sides >> 5) & 1);
        HighSides = float3(sides & 1, (sides >> 2) & 1, (sides >> 4) & 1);
    }

    int3 Voxel(int3 voxel)
    {
        return clamp(voxel, int3(LowSides * Depth), int3(30.0 - HighSides * Depth));
    }

    float2 UV(float2 uv, float3 normal)
    {
        // Direction::across uses the next two world axes, in cyclic order.
        float3 u = abs(normal).zxy;
        float3 v = abs(normal).yzx;
        // Stop at an interior texel's center so filtering cannot bring the carved border back in.
        float band = (Depth + 0.5) / 31.0;
        float3 low = LowSides * band;
        float3 high = 1.0 - HighSides * band;
        return clamp(uv, float2(dot(low, u), dot(low, v)), float2(dot(high, u), dot(high, v)));
    }
};
