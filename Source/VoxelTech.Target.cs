using UnrealBuildTool;

public class VoxelTechTarget : TargetRules
{
	public VoxelTechTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("VoxelTech");
		// Build the Rust terrain library the game links (crates/bridge) before compiling C++.
		PreBuildSteps.Add("cargo build --release --manifest-path \"$(ProjectDir)/crates/Cargo.toml\" -p voxeltech-bridge");
	}
}
