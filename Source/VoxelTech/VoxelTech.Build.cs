using System.IO;
using UnrealBuildTool;

public class VoxelTech : ModuleRules
{
	public VoxelTech(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// Each file builds on its own: files keep file-local helpers (ConnectionOf, log categories) under the same
		// names, which clash once unity builds merge committed files together.
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "ProceduralMeshComponent", "MeshDescription", "StaticMeshDescription", "Slate", "SlateCore", "SpacetimeDbSdk", "VoxelHorizonRendering", "VoxelCreatureRendering"
		});

		// Weather: the weather map upload (render commands), the generated weather sound, and effect settings (JSON).
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore", "RHI", "AudioExtensions", "Json" });

		// Lighting: the voxel lighting it feeds the sections, sky tops and the sky's light to (Lighting/).
		PrivateDependencyModuleNames.Add("VoxelLightRendering");
		// Sky drawing: the voxel sun, moons, stars, aurora and clouds the sky actor hands its numbers to (Sky/).
		PrivateDependencyModuleNames.Add("VoxelSkyRendering");

		// Dev control: the web server agents send actions to (Dev/Control/, off unless -VoxelDevControl).
		PrivateDependencyModuleNames.Add("HTTPServer");

		// The Rust terrain library (crates/bridge). The targets' pre-build step runs cargo before this module compiles.
		string Crates = Path.Combine(ModuleDirectory, "..", "..", "crates");
		PrivateIncludePaths.Add(Path.Combine(Crates, "bridge", "include"));
		PublicAdditionalLibraries.Add(Path.Combine(Crates, "target", "release", "voxeltech_bridge.lib"));
		// Windows libraries the Rust standard library needs (from `cargo rustc -- --print native-static-libs`).
		PublicSystemLibraries.AddRange(new string[] { "ntdll.lib", "userenv.lib", "ws2_32.lib", "dbghelp.lib" });

		// The UI's two pixel fonts (Fonts/, SIL Open Font License), which FVoxelTheme loads by file path: not Unreal
		// assets, so they are staged with the game here.
		RuntimeDependencies.Add("$(ProjectDir)/Fonts/Silkscreen-Regular.ttf");
		RuntimeDependencies.Add("$(ProjectDir)/Fonts/DotGothic16-Regular.ttf");
	}
}
