// Nexora - boxing game module: registers the boxing activity with the games hub.

#include "Activities/NexoraActivity.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "NexoraBoxing"

class FNexoraBoxingModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FNexoraActivity A;
		A.Id = TEXT("Boxing");
		A.Title = LOCTEXT("Title", "Sparring: Tobi \"The Metronome\" Adeyemi");
		A.Tagline = LOCTEXT("Tagline", "Rounds against a boxer who reads your rhythm, talks back and remembers how you fight.");
		A.Description = LOCTEXT("Desc", "Punch, guard and slip with the webcam, keyboard or gamepad. Talk to him: he answers, reacts to taunts and respect, and his mood changes how he fights.");
		A.Inputs = LOCTEXT("Inputs", "Webcam or keyboard / gamepad; microphone optional");
		A.Duration = LOCTEXT("Duration", "5-15 min");
		A.Difficulty = LOCTEXT("Difficulty", "Easy - Hard (Settings)");
		A.MapPath = TEXT("/Game/Nexora/Maps/L_BoxingGym");
		A.GameModePath = TEXT("/Script/NexoraBoxing.NexoraBoxingGameMode");
		A.Accent = FLinearColor(0.f, 0.75f, 1.f);
		A.SortOrder = 0;
		FNexoraActivityRegistry::Register(A);
	}

	virtual void ShutdownModule() override
	{
		FNexoraActivityRegistry::Unregister(TEXT("Boxing"));
	}
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_GAME_MODULE(FNexoraBoxingModule, NexoraBoxing);
