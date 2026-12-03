// Copyright Nexora project. The framework every game in the drills module is built on: a base
// game mode (session flow, pause and results menus, sounds, the smoke test), the player's
// first-person pawn, input (keys, gamepad, webcam, typed and spoken words) and the HUD.
#pragma once

#include "CoreMinimal.h"
#include "Characters/NexoraPlayerArms.h"
#include "Drills/NexoraDrillTypes.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Tracking/TrackingTypes.h"
#include "NexoraDrillFramework.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UStaticMeshComponent;
class UPlayerTrackingSubsystem;
class UNexoraVoiceSubsystem;
class USoundBase;
struct FNexoraUtterance;

/**
 * Base for the hub's games (everything except boxing). A game supplies its rules (a model),
 * its props and these hooks; the base runs the rest the same way for every game:
 *  - the stage: props are placed in "player space" (X ahead, Y to the player's right, Z up,
 *    from the floor under the player), and the opponent character steps aside;
 *  - input from every source arrives as Move / GuardReleased / Option / text;
 *  - pause menu, results menu, "Again" and "Back to the hub" (shared front end);
 *  - the smoke test: -NexoraDrillSmoke plays a short session with the game's scripted player,
 *    saves Saved/Smoke/Nexora<Id>_Play.png and _Results.png, checks the game's verdict and logs
 *    NEXORA_GAME_SMOKE activity=<Id> result=PASS|FAIL, then exits 0 / 1.
 */
UCLASS(Abstract)
class NEXORADRILLS_API ANexoraDrillGameModeBase : public AGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraDrillGameModeBase();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// Input (the player controller, and each game's scripted smoke-test player).
	/** Delay: how long ago the player really made the move (webcam: camera and detection time). */
	void Move(ENexoraMove Move, float Delay = 0.f);
	void GuardReleased();
	/** Number keys 1-3. */
	void Option(int32 Index);
	/** A typed (T) or spoken line. */
	void Text(const FString& Line, bool bTyped);
	void ShowPauseMenu();
	/** A new session (pause menu "Restart", results "Again", the hub when already here). */
	void Restart();

	bool WantsChat() const { return bChat; }
	FName GetActivityId() const { return ActivityId; }

	/** The HUD: each game fills the shared layout. */
	virtual void FillHud(FNexoraDrillHud& Out) const {}
	/** The latest feedback popup ("PERFECT", "+120", "MISSED"). */
	void Feedback(const FString& Message, const FLinearColor& Color);
	bool GetFeedback(FString& OutText, FLinearColor& OutColor, float& OutAge) const;
	/** Countdown number to show (0: none). */
	int32 GetCountdownNumber() const;

protected:
	// --- What each game implements -------------------------------------------------------
	/** Spawns the game's props (called once, after the stage is known). */
	virtual void SetupScene() {}
	/** Resets the model (short settings when bSmoke) and starts its countdown. */
	virtual void BeginSession() {}
	virtual void OnMove(ENexoraMove Move) {}
	virtual void OnGuard(bool bUp) {}
	virtual void OnOption(int32 Index) {}
	virtual void OnText(const FString& Line, bool bTyped) {}
	virtual void TickSession(float DeltaSeconds) {}
	virtual EDrillPhase GetPhase() const { return EDrillPhase::Ready; }
	virtual float GetPhaseRemaining() const { return 0.f; }
	virtual void SetSessionPaused(bool bPaused) {}
	virtual void GetResults(TArray<FText>& OutLines) const {}
	/** Where the opponent character stands during this game (default: his corner, watching). */
	virtual void PlaceCharacter(AActor* Character);
	// Smoke test: the scripted player, when to take the in-play screenshot, the verdict
	// (empty = pass) and a summary for the log line.
	virtual void SmokeStep(float DeltaSeconds) {}
	virtual bool SmokeWantsShot() const { return false; }
	virtual FString SmokeVerdict() const { return FString(); }
	virtual FString SmokeSummary() const { return FString(); }

	// --- Helpers ---------------------------------------------------------------------------
	/** /Game/Nexora/Audio/<Relative> ("Sfx/SFX_Whoosh_01"). */
	static USoundBase* LoadGameSound(const TCHAR* Relative);
	/** Plays a 2D sound (and logs it for the guide video's soundtrack with -NexoraCueLog). */
	void PlayCue(USoundBase* Sound, float Volume = 1.f, float Pitch = 1.f);
	class ANexoraDrillPawn* GetDrillPawn() const;
	AActor* FindCharacter() const;
	/** Moves the character to a point in player space, facing the player. */
	void PlaceCharacterAt(AActor* Character, float X, float Y) const;
	/** World transform of a point in player space. */
	FTransform StageTransform() const;
	/** Settings > Difficulty as a speed factor: Easy 0.8, Normal 1, Hard 1.2. Whole-body moves take
	    longer than a key press and the camera adds its delay, so with a webcam it is slower. */
	float DifficultyFactor() const;
	/** The player is in front of a working webcam. */
	bool IsPlayedWithCamera() const;
	template <class T>
	T* SpawnProp()
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return GetWorld()->SpawnActor<T>(T::StaticClass(), StageTransform(), P);
	}

	/** Delay of the move being handled (OnMove). */
	float MoveDelay = 0.f;

	FName ActivityId;
	FText Title;
	bool bSmoke = false;
	/** T opens a typed line to the game (quiz). */
	bool bChat = false;
	/** Spoken lines (voice service) reach OnText (quiz). */
	bool bVoiceInput = false;

	FVector Floor = FVector::ZeroVector;
	FVector Fwd = FVector::ForwardVector;
	FVector Right = FVector::RightVector;

	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundBellStart;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundBellEnd;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundTick;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundBack;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundSelect;

private:
	void ShowResults();
	void SmokeDriver(float DeltaSeconds);
	void FinishSmoke(const FString& Failure);
	void HandleUtterance(const FNexoraUtterance& U);
	void TakeSmokeShot(const TCHAR* Suffix);

	FTimerHandle ResultsTimer;
	EDrillPhase LastPhase = EDrillPhase::Ready;
	FString FeedbackText;
	FLinearColor FeedbackColor = FLinearColor::White;
	double FeedbackTime = -100.0;
	TWeakObjectPtr<UNexoraVoiceSubsystem> Voice;
	FDelegateHandle VoiceHandle;

	bool bSmokeDone = false;
	bool bSmokePlayShot = false;
	int32 SmokeStage = 0;
	double SmokeStart = -1.0;
	double SmokeStageTime = 0.0;
};

/** The player in every drill: first-person camera and gloves (the same look as in boxing). */
UCLASS()
class NEXORADRILLS_API ANexoraDrillPawn : public APawn
{
	GENERATED_BODY()

public:
	ANexoraDrillPawn();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void Punch(int32 Hand);
	void Slip(float Direction);
	void SetGuard(bool bUp) { bGuard = bUp; }
	bool IsGuardUp() const { return bGuard; }
	/** A knock to the camera (0..1), e.g. hit by a bag. */
	void Shake(float Strength);

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> CameraRig;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() FNexoraPlayerArms Arms;

	float RigBaseZ = 75.f;
	float Clock = 0.f;
	FVector HeadOffset = FVector::ZeroVector;
	float HeadLive = 0.f;
	float SlipAge = 10.f;
	float SlipDir = 1.f;
	bool bGuard = false;
	float ShakeLeft = 0.f;
	float ShakeStrength = 0.f;
};

/** Keyboard, gamepad, webcam tracking and typed chat into the drill game mode. */
UCLASS()
class NEXORADRILLS_API ANexoraDrillPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void SetupInputComponent() override;

private:
	ANexoraDrillGameModeBase* Game() const;
	void SendMove(ENexoraMove Move);
	void OnLeft() { SendMove(ENexoraMove::PunchLeft); }
	void OnRight() { SendMove(ENexoraMove::PunchRight); }
	void OnSlipLeft() { SendMove(ENexoraMove::SlipLeft); }
	void OnSlipRight() { SendMove(ENexoraMove::SlipRight); }
	void OnGuard();
	void OnGuardReleased();
	void OnPause();
	void OnChat();
	void OnOption1() { SendOption(0); }
	void OnOption2() { SendOption(1); }
	void OnOption3() { SendOption(2); }
	void SendOption(int32 Index);
	void HandleTracking(const FTrackingMessage& Message);
	void HandleTrackingGuard(bool bUp);
	void HandleTypedLine(const FString& Line);

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> Actions;
	TWeakObjectPtr<UPlayerTrackingSubsystem> Tracking;
	FDelegateHandle TrackingHandle, GuardHandle, TypedHandle;
};

/** The shared drill HUD: top panel, centre call, countdown, centre panel, subtitle, footer. */
UCLASS()
class NEXORADRILLS_API ANexoraDrillHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void Text(const FString& S, float X, float Y, float Scale, const FLinearColor& C, float AlignX = 0.f, bool bLarge = false);
	float UIScale = 1.f;
};
