// Nexora - games module: the hub's seven games besides boxing (Reflex Lights, Target Range, Slip
// Line, Training Circuit, Goalkeeper, Corner Quiz, Beat Pads) on a shared drill framework. Depends
// only on the shared services in NexoraCore (input, tracking, voice, menus, settings, the hub,
// the persona file), not on boxing.

using UnrealBuildTool;

public class NexoraDrills : ModuleRules
{
	public NexoraDrills(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "NexoraCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "Json" });
	}
}
