// Nexora - Boxing game module. Game-specific rules live here; shared services come from NexoraCore.

using UnrealBuildTool;

public class NexoraBoxing : ModuleRules
{
	public NexoraBoxing(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "NexoraCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "AIModule", "UMG", "Slate", "SlateCore" });
	}
}
