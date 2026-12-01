// Nexora - Boxing game module. Game-specific rules live here; shared services come from NexoraCore.

using UnrealBuildTool;

public class NexoraBoxing : ModuleRules
{
	public NexoraBoxing(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Json", "NexoraCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "AIModule", "UMG", "Slate", "SlateCore", "AudioMixer" });

		// Persona files (identity, line library, recorded-take envelopes) are read at runtime
		// from <Project>/Data/Personas; stage them as loose files in packaged builds.
		RuntimeDependencies.Add("$(ProjectDir)/Data/Personas/...", StagedFileType.NonUFS);
	}
}
