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

		// Dev control: the web server agents send actions to (Dev/Control/, off unless -VoxelDevControl).
		PrivateDependencyModuleNames.Add("HTTPServer");

		// Sky: the star catalog's rows and sky maths of Unreal's CelestialVault plugin (its moon, stars and Milky Way are drawn with its content).
		PrivateDependencyModuleNames.Add("CelestialVault");

		// The Rust terrain library (crates/bridge). The targets' pre-build step runs cargo before this module compiles.
		string Crates = Path.Combine(ModuleDirectory, "..", "..", "crates");
		PrivateIncludePaths.Add(Path.Combine(Crates, "bridge", "include"));
		PublicAdditionalLibraries.Add(Path.Combine(Crates, "target", "release", "voxeltech_bridge.lib"));
		// Windows libraries the Rust standard library needs (from `cargo rustc -- --print native-static-libs`).
		PublicSystemLibraries.AddRange(new string[] { "ntdll.lib", "userenv.lib", "ws2_32.lib", "dbghelp.lib" });
	}
}
