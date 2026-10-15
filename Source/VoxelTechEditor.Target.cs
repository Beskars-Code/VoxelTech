using UnrealBuildTool;

public class VoxelTechEditorTarget : TargetRules
{
	public VoxelTechEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("VoxelTech");
	}
}
