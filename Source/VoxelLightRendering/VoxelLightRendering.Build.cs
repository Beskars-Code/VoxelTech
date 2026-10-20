using UnrealBuildTool;

public class VoxelLightRendering : ModuleRules
{
	public VoxelLightRendering(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new string[] { "Core" });
		// Renderer: the scene textures (the surface buffers the lighting pass reads) and the view extension hooks.
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine", "RenderCore", "RHI", "Renderer" });
	}
}
