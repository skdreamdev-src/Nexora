// Nexora - AI Interactive Boxing Simulator.

using UnrealBuildTool;
using System.Collections.Generic;

public class NexoraTarget : TargetRules
{
	public NexoraTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.AddRange(new string[] { "NexoraCore", "NexoraBoxing", "NexoraDrills" });
	}
}
