// Nexora - games module: registers the hub's games besides boxing. Each one is a game mode built
// on the shared drill framework (Drills/NexoraDrillFramework.h) with its own rules model.

#include "Activities/NexoraActivity.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

namespace
{
	struct FGameEntry
	{
		const TCHAR* Id;
		const TCHAR* GameMode;
		FText Title, Tagline, Description, Inputs, Duration, Difficulty;
		FLinearColor Accent;
		int32 Order;
	};

	TArray<FGameEntry> Games()
	{
		const FText Moves = LOCTEXT("InMoves", "Webcam or keyboard / gamepad");
		const FText Settings = LOCTEXT("DiffSettings", "Easy - Hard (Settings)");
		return {
			{ TEXT("ReflexLights"), TEXT("NexoraReflexGameMode"), LOCTEXT("ReflexT", "Reflex Lights"),
				LOCTEXT("ReflexTag", "Reaction: answer each lamp with the right move before it fades."),
				LOCTEXT("ReflexDesc", "Lamps on a board call left or right punches, slips and guard. The window shrinks as your streak grows and eases after a miss. Measures reaction time from the lamp to your move."),
				Moves, LOCTEXT("ReflexDur", "1 min"), LOCTEXT("ReflexDiff", "Adapts to you"), FLinearColor(1.f, 0.6f, 0.1f), 10 },
			{ TEXT("TargetRange"), TEXT("NexoraTargetRangeGameMode"), LOCTEXT("RangeT", "Target Range"),
				LOCTEXT("RangeTag", "Accuracy: punch each disc while it is inside the frame in front of your fist."),
				LOCTEXT("RangeDesc", "Discs slide along a rail through a frame in front of each fist. Punch when a disc is inside its frame: the nearer the centre, the more points. Gold discs score double; let the red ones pass."),
				Moves, LOCTEXT("RangeDur", "45 s"), Settings, FLinearColor(0.3f, 0.95f, 0.5f), 20 },
			{ TEXT("SlipLine"), TEXT("NexoraSlipLineGameMode"), LOCTEXT("SlipT", "Slip Line"),
				LOCTEXT("SlipTag", "Footwork: slip the swinging bags, guard the heavy red ones. Three lives."),
				LOCTEXT("SlipDesc", "Padded bags swing at you along three lanes. Slip away from the side a bag comes at (the sign under the bags shows the way), either way for one at your head, and guard against heavy red bags. It gets faster."),
				Moves, LOCTEXT("SlipDur", "up to 75 s"), Settings, FLinearColor(1.f, 0.35f, 0.3f), 30 },
			{ TEXT("TrainingCircuit"), TEXT("NexoraCircuitGameMode"), LOCTEXT("CircuitT", "Training Circuit"),
				LOCTEXT("CircuitTag", "Timed workout: four stations with short rests, a medal at each."),
				LOCTEXT("CircuitDesc", "Speed punches, slip rhythm, guard and counter, and combo copying on a heavy bag: 20 seconds each with 5 seconds rest. Bronze, silver or gold at every station."),
				Moves, LOCTEXT("CircuitDur", "2 min"), Settings, FLinearColor(0.85f, 0.55f, 1.f), 40 },
			{ TEXT("Goalkeeper"), TEXT("NexoraGoalkeeperGameMode"), LOCTEXT("KeeperT", "Goalkeeper"),
				LOCTEXT("KeeperTag", "Sports skill: save ten penalties from a ball machine."),
				LOCTEXT("KeeperDesc", "Read the machine's aim lamp; once it kicks, dive left or right (punch or slip) or catch a high ball in the middle (guard). Faster saves score more."),
				Moves, LOCTEXT("KeeperDur", "1 min"), Settings, FLinearColor(0.35f, 0.85f, 0.35f), 50 },
			{ TEXT("CornerQuiz"), TEXT("NexoraCornerQuizGameMode"), LOCTEXT("QuizT", "Corner Quiz"),
				LOCTEXT("QuizTag", "Talk: Tobi asks eight questions on boxing and training; answer A, B or C."),
				LOCTEXT("QuizDesc", "Tobi reads each question aloud. Answer by voice (microphone), by typing (T), with 1 2 3, or by moving: left punch A, guard B, right punch C."),
				LOCTEXT("QuizIn", "Microphone, keyboard, gamepad or webcam"), LOCTEXT("QuizDur", "4 min"), Settings, FLinearColor(1.f, 0.85f, 0.3f), 60 },
			{ TEXT("BeatPads"), TEXT("NexoraBeatPadsGameMode"), LOCTEXT("BeatT", "Beat Pads"),
				LOCTEXT("BeatTag", "Rhythm: hit the pads on the beat of an original training track."),
				LOCTEXT("BeatDesc", "Glowing notes fly into five pads in time with a 112 BPM track: punch, guard and slip as they land. Perfect within 70 ms; combos multiply the score."),
				Moves, LOCTEXT("BeatDur", "70 s"), Settings, FLinearColor(1.f, 0.4f, 0.8f), 70 },
		};
	}
}

class FNexoraDrillsModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		for (const FGameEntry& G : Games())
		{
			FNexoraActivity A;
			A.Id = G.Id;
			A.Title = G.Title;
			A.Tagline = G.Tagline;
			A.Description = G.Description;
			A.Inputs = G.Inputs;
			A.Duration = G.Duration;
			A.Difficulty = G.Difficulty;
			A.MapPath = TEXT("/Game/Nexora/Maps/L_BoxingGym");
			A.GameModePath = FString::Printf(TEXT("/Script/NexoraDrills.%s"), G.GameMode);
			A.Accent = G.Accent;
			A.SortOrder = G.Order;
			FNexoraActivityRegistry::Register(A);
			Registered.Add(A.Id);
		}
	}

	virtual void ShutdownModule() override
	{
		for (const FName& Id : Registered)
		{
			FNexoraActivityRegistry::Unregister(Id);
		}
		Registered.Reset();
	}

private:
	TArray<FName> Registered;
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_GAME_MODULE(FNexoraDrillsModule, NexoraDrills);
