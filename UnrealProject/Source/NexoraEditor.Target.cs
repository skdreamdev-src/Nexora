// Nexora - AI Interactive Boxing Simulator.

using UnrealBuildTool;
using System.Collections.Generic;

public class NexoraEditorTarget : TargetRules
{
	public NexoraEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.AddRange(new string[] { "NexoraCore", "NexoraBoxing", "NexoraDrills" });
	}
}
