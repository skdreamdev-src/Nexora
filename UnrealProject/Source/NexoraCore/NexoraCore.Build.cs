// Nexora - shared services used by every game module (tracking input, session, settings, game registry).

using UnrealBuildTool;

public class NexoraCore : ModuleRules
{
	public NexoraCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Json" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Sockets", "Networking", "JsonUtilities", "RHI", "RenderCore", "Slate", "SlateCore" });
	}
}
