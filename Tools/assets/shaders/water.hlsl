// Water the way Minecraft shader packs draw it, shared by the near water (M_VoxelWater) and the far water
// (M_VoxelHorizonWater): wave normals, Schlick's Fresnel, the sun's glint and the light the water's own color takes. The
// light comes from MPC_Light (AVoxelSkyActor), in the lit scene's units, so everything here lands in the same scale as the
// emissive color. The materials scale the sun's and the sky's light by MPC_Light's SkyShare before they call these, so
// water under rock takes none. The sky the materials reflect where nothing on screen does is the sky atmosphere's own:
// they call MaterialExpressionSkyAtmosphereViewLuminance, which needs a SkyAtmosphereViewLuminance node in the graph.
struct VoxelWater
{
    // Broken white strands travel down steep faces instead of leaving a motionless blue curtain.
    float Aeration(float3 worldCm, float3 normal, float time)
    {
        float side = 1.0 - smoothstep(0.15, 0.65, abs(normal.z));
        float across = dot(worldCm.xy / 100.0, float2(0.71, 0.97));
        float down = worldCm.z / 100.0 + time * 3.5;
        float strand = sin(across * 13.0 + sin(down * 0.7 + across * 2.3) * 1.7);
        float broken = sin(down * 4.1 + sin(across * 7.3));
        return side * smoothstep(0.35, 0.95, strand) * (0.25 + 0.75 * smoothstep(-0.6, 0.8, broken));
    }

    // Wave normals from a few sines moving across the water, in meters, calmed with distance where they would only flicker.
    float3 Waves(float3 worldCm, float time, float3 cameraCm)
    {
        float2 p = worldCm.xy / 100.0;
        float2 slope = 0.10 * float2(cos(p.x * 1.1 + time * 0.9), cos(p.y * 0.9 + time * 0.7));
        slope += 0.05 * float2(cos(p.x * 2.7 - p.y * 1.9 + time * 1.6), cos(p.y * 2.3 + p.x * 1.4 - time * 1.3));
        slope += 0.025 * float2(cos(p.x * 6.1 + p.y * 4.7 + time * 2.4), cos(p.y * 5.3 - p.x * 3.9 + time * 2.1));
        slope *= saturate((200000.0 - length(worldCm.xy - cameraCm.xy)) / 160000.0);
        return normalize(float3(-slope.x, -slope.y, 1.0));
    }
    // Looking across a lake is a mirror, looking down shows the bottom.
    float Fresnel(float NoV)
    {
        return 0.02 + 0.98 * pow(1.0 - saturate(NoV), 5.0);
    }
    // What a surface lying flat on the water takes from the sky and the light: the water's body is lit like land.
    float3 Body(float3 ambient, float3 lightColor, float3 toward)
    {
        return (ambient + lightColor * saturate(toward.z)) / PI;
    }
    // The color deep water takes from that light: dark teal.
    float3 Deep(float3 body)
    {
        return body * float3(0.015, 0.08, 0.13);
    }
    // The light's sharp glint on the waves: GGX with Smith visibility and Fresnel, none while the light is under the horizon.
    float3 Glint(float3 N, float3 V, float3 L, float3 lightColor, float roughness)
    {
        float3 H = normalize(V + L);
        float NoH = saturate(dot(N, H));
        float NoV = saturate(dot(N, V)) + 1e-4;
        float NoL = saturate(dot(N, L));
        float VoH = saturate(dot(V, H));
        float a = roughness * roughness;
        float a2 = a * a;
        float d = NoH * NoH * (a2 - 1.0) + 1.0;
        float D = a2 / (PI * d * d);
        float vis = 0.5 / (NoL * (NoV * (1.0 - a) + a) + NoV * (NoL * (1.0 - a) + a) + 1e-4);
        float F = 0.02 + 0.98 * pow(1.0 - VoH, 5.0);
        return lightColor * (D * vis * F * NoL * smoothstep(-0.02, 0.05, L.z));
    }
};
