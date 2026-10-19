using UnrealBuildTool;

// The creature vertex factory: a creature's parts in one mesh, each vertex moved by its part's placement on the
// graphics card. Its own module because shader types must register before the engine compiles shaders
// (LoadingPhase PostConfigInit in VoxelTech.uproject).
public class VoxelCreatureRendering : ModuleRules
{
	public VoxelCreatureRendering(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "RenderCore", "RHI" });
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine" });
	}
}
