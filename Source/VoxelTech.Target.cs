using UnrealBuildTool;

public class VoxelTechTarget : TargetRules
{
	public VoxelTechTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("VoxelTech");
	}
}
