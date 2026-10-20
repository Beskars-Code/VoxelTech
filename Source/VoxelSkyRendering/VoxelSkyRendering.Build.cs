using UnrealBuildTool;

public class VoxelSkyRendering : ModuleRules
{
	public VoxelSkyRendering(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new string[] { "Core" });
		// Renderer: the post-opaque hook, the scene textures and the view extension that tells this world's views apart.
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine", "RenderCore", "RHI", "Renderer" });
	}
}
