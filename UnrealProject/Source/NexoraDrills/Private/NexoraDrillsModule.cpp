// Nexora - drills module: registers "Reflex Lights" with the games hub.

#include "Activities/NexoraActivity.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

class FNexoraDrillsModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FNexoraActivity A;
		A.Id = TEXT("ReflexLights");
		A.Title = LOCTEXT("Title", "Reflex Lights");
		A.Tagline = LOCTEXT("Tagline", "A reaction drill: answer each lamp with the right move before it fades.");
		A.Description = LOCTEXT("Desc", "Lamps on a board call left or right punches, slips and guard. The window shrinks as your streak grows and eases after a miss. Measures reaction time from the lamp to your move.");
		A.Inputs = LOCTEXT("Inputs", "Webcam or keyboard / gamepad");
		A.Duration = LOCTEXT("Duration", "1 min");
		A.Difficulty = LOCTEXT("Difficulty", "Adapts to you");
		A.MapPath = TEXT("/Game/Nexora/Maps/L_BoxingGym");
		A.GameModePath = TEXT("/Script/NexoraDrills.NexoraReflexGameMode");
		A.Accent = FLinearColor(1.f, 0.6f, 0.1f);
		A.SortOrder = 10;
		FNexoraActivityRegistry::Register(A);
	}

	virtual void ShutdownModule() override
	{
		FNexoraActivityRegistry::Unregister(TEXT("ReflexLights"));
	}
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_GAME_MODULE(FNexoraDrillsModule, NexoraDrills);
