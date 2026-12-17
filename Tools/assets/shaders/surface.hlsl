
struct VoxelBlend
{
    float Hash(float2 p)
    {
        p = frac(p * float2(0.1031, 0.1030));
        p += dot(p, p.yx + 33.33);
        return frac((p.x + p.y) * p.x);
    }
    float Noise(float2 p)
    {
        float2 i = floor(p);
        float2 f = p - i;
        float2 s = f * f * (3.0 - 2.0 * f);
        float a = Hash(i), b = Hash(i + float2(1, 0)), c = Hash(i + float2(0, 1)), d = Hash(i + float2(1, 1));
        return lerp(lerp(a, b, s.x), lerp(c, d, s.x), s.y);
    }
    // The tile at uv (0 to 1 on this face): its own, or near an edge a blending neighbor's.
    float Choose(float2 uv, float own, float4 beside, int blends, float2 plane)
    {
        float clump = Noise(floor((plane + uv) * 31.0) / 4.0);
        float4 toEdge = float4(1.0 - uv.x, uv.x, 1.0 - uv.y, uv.y) * (31.0 / 8.0);
        float tile = own;
        float nearest = 2.0;
        for (int i = 0; i < 4; i++)
        {
            bool blends_here = ((blends >> i) & 1) != 0 && beside[i] >= 0.0;
            if (blends_here && clump < 0.5 * (1.0 - toEdge[i]) && toEdge[i] < nearest)
            {
                tile = beside[i];
                nearest = toEdge[i];
            }
        }
        return tile;
    }
    // On one axis, the flush neighbor's tile past this face's high or low edge,
    // `away` faces over (0 when the point is past neither edge).
    float PastEdge(float away, float high, float low)
    {
        if (away == 0.0) { return 0.0; }
        return away > 0.0 ? high : low;
    }
    // The tile of a point of the face's plane (uv 0 to 1 on this face): past
    // an edge a flush neighbor's (-1 where no face continues the surface).
    // Farther (diagonally, or past a neighbor) nothing is known: the ground is
    // taken to go on like `last`, the tile the caller saw before, only where a
    // face continues past each edge crossed; elsewhere it ends (-1).
    float Owner(float2 uv, float own, float4 beside, int blends, float2 plane, float last)
    {
        float2 away = floor(uv);
        if (all(away == 0.0)) { return Choose(uv, own, beside, blends, plane); }
        float pastU = PastEdge(away.x, beside.x, beside.y);
        float pastV = PastEdge(away.y, beside.z, beside.w);
        if (abs(away.x) + abs(away.y) > 1.0) { return min(pastU, pastV) >= 0.0 ? last : -1.0; }
        return away.x != 0.0 ? pastU : pastV;
    }

/* VOXEL_TILE_ATLAS */

    // A faint large-scale tint, so tiled blocks do not repeat every meter.
    float Tint(float2 plane)
    {
        return 0.93 + 0.14 * Noise(plane / 7.0);
    }
    // Connected hot seams between broad drifting crust islands, shared across block and LOD edges.
    float MoltenChannels(float2 p, float2 scroll, float time)
    {
        p = floor(p * 31.0) / 31.0;
        float2 flow = scroll * time;
        float2 warp = float2(Noise(p * 0.11 + flow * 0.12), Noise(p * 0.11 - flow * 0.09 + 19.0));
        float n = Noise(p * 0.29 + warp * 0.75 - flow * 0.35);
        return 1.0 - smoothstep(0.025, 0.085, abs(n - 0.5));
    }
    // d turned `turns` quarter turns.
    float2 Turn(float2 d, int turns)
    {
        if (turns == 1) { return float2(-d.y, d.x); }
        if (turns == 2) { return -d; }
        if (turns == 3) { return float2(d.y, -d.x); }
        return d;
    }
    // A voxel's face tilted at random by up to `facets` (1 is about 30 degrees), as a tangent-space normal, so
    // voxels catch the light one by one: `cell` is the voxel's place across the face in voxels, `layer` the
    // face's place along its normal in blocks (wrapped, so far from the origin the hash keeps its precision).
    float3 Facet(float2 cell, float layer, float facets)
    {
        cell -= 4096.0 * floor(cell / 4096.0);
        layer -= 256.0 * floor(layer / 256.0);
        float2 tilt = float2(Hash(cell + layer * 17.13), Hash(cell.yx + layer * 5.71 + 41.7)) * 2.0 - 1.0;
        return normalize(float3(tilt * facets * 0.6, 1.0));
    }
    // How much of the facets still shows: all while a voxel covers two pixels or more, none once it is smaller
    // than one, where its tilt would only flicker (callers turn the rest into roughness).
    float FacetSharpnessGrad(float2 dx, float2 dy)
    {
        return saturate(2.0 - 62.0 * max(length(dx), length(dy)));
    }
    float FacetSharpness(float2 uv)
    {
        return FacetSharpnessGrad(ddx(uv), ddy(uv));
    }
    float3 SampleBase(Texture2D Tiles, SamplerState TilesSampler, Texture2D Surfaces, SamplerState SurfacesSampler,
                      Texture2D FluidAppearance, SamplerState FluidAppearanceSampler,
                      float2 LocalUV, float2 GradX, float2 GradY, float OwnTile, float4 beside, int blends,
                      float Turns, float2 plane, float layer, float TilesPerRow, float TileRows, float TileFill,
                      float GlowStrength, float Time, out float3 Glow, out float3 Surface, out float3 NormalTS)
    {
        float2 dx = GradX;
        float2 dy = GradY;
        float2 uv = LocalUV;
        float tile = Choose(saturate(LocalUV), OwnTile, beside, blends, plane);
        if (Turns > 0.5 && tile == OwnTile)
        {
            int turns = (int)(Hash(round(plane) + 0.5) * 4.0);
            uv = Turn(uv - 0.5, turns) + 0.5;
            dx = Turn(dx, turns);
            dy = Turn(dy, turns);
        }
        float2 settingsUV = (float2(fmod(tile, TilesPerRow), floor(tile / TilesPerRow)) + 0.5) / float2(TilesPerRow, TileRows);
        float4 motion = FluidAppearance.SampleLevel(FluidAppearanceSampler, settingsUV, 0);
        float2 scroll = (motion.rg * 255.0 - 128.0) / 127.0;
        if (dot(abs(scroll), float2(1, 1)) > 0.001)
        {
            uv = frac(uv + scroll * Time);
        }
        float packedLook = floor(motion.a * 255.0 + 0.5);
        float molten = step(128.0, packedLook);
        float pulseAmount = fmod(packedLook, 128.0) / 127.0;
        float2 world = plane + LocalUV;
        float pulse = 1.0 - pulseAmount * (0.5 + 0.5 * sin(Time * lerp(1.7, 0.35, molten) + dot(world, float2(0.6, 0.8))));
        GlowStrength *= motion.b * 255.0 / 127.0 * pulse;
        // Gradients turn with the uv, then scale to the atlas (whose tiles are not square in it).
        float4 texel = SampleTile(Tiles, TilesSampler, tile, uv, dx, dy, TilesPerRow, TileRows, TileFill);
        float4 surface = SampleTile(Surfaces, SurfacesSampler, tile, uv, dx, dy, TilesPerRow, TileRows, TileFill);
        float sharp = FacetSharpnessGrad(GradX, GradY);
        NormalTS = Facet(round(plane) * 31.0 + floor(saturate(LocalUV) * 30.999), layer, surface.a * sharp);
        Surface = float3(saturate(surface.r + surface.a * (1.0 - sharp) * 0.2), surface.g, surface.b);
        Glow = texel.rgb * (1.0 - texel.a) * GlowStrength;
        float3 color = texel.rgb;
        if (molten > 0.5)
        {
            float hot = MoltenChannels(world, scroll, Time);
            float grey = dot(texel.rgb, float3(0.22, 0.70, 0.08));
            float3 crust = lerp(texel.rgb, float3(grey, grey, grey), 0.8) * 0.055;
            color = lerp(crust, texel.rgb * 1.12, hot);
            Glow *= hot;
            Surface.x = lerp(0.94, Surface.x, hot);
            NormalTS = normalize(NormalTS + float3(sin(world.y * 0.8 + Time * 0.23), cos(world.x * 0.7 - Time * 0.19), 0.0) * (hot * 0.12));
        }
        return color * Tint(lerp(plane, world, molten));
    }
};

