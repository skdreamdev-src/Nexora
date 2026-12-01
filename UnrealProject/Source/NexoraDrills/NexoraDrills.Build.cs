// Nexora - drills module (Phase L): "Reflex Lights", a reaction drill. Depends only on the shared
// services in NexoraCore (input from webcam tracking, menus, settings, the hub), not on boxing.

using UnrealBuildTool;

public class NexoraDrills : ModuleRules
{
	public NexoraDrills(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "NexoraCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
	}
}
