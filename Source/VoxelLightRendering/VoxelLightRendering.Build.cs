using UnrealBuildTool;

public class VoxelLightRendering : ModuleRules
{
	public VoxelLightRendering(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		// VoxelSkyRendering: the cloud layer whose clouds shade the ground (FVoxelLightParams::Clouds, VoxelSkyCloudField.ush).
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "VoxelSkyRendering" });
		// Renderer: the scene textures (the surface buffers the lighting pass reads) and the view extension hooks.
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine", "RenderCore", "RHI", "Renderer" });
	}
}
