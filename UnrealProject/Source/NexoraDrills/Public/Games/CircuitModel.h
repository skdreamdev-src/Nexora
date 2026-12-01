// Copyright Nexora project. "Training Circuit" (timed fitness challenge): four stations of
// work with short rests between them. Speed punches (alternate hands), slip rhythm (alternate
// sides), guard and counter (hold the guard; when the light comes on, punch left then right),
// combo finisher (copy the shown four-move combos). Each station earns reps and a medal.
// Engine-independent and deterministic per seed (Nexora.Games.Circuit.*).
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillTypes.h"
#include "Math/RandomStream.h"

enum class ECircuitStation : uint8 { SpeedPunches, SlipRhythm, GuardCounter, ComboFinisher, Count };
enum class ECircuitStep : uint8 { Ready, Countdown, Station, Rest, Finished };
enum class ECircuitEventType : uint8 { Go, StationStart, Rep, Wrong, CueShown, CueMissed, StationEnd, Finished };

struct NEXORADRILLS_API FCircuitEvent
{
	ECircuitEventType Type = ECircuitEventType::Rep;
	ECircuitStation Station = ECircuitStation::SpeedPunches;
	int32 Reps = 0;
	/** 0 none, 1 bronze, 2 silver, 3 gold. */
	int32 Medal = 0;
	/** Why a move did not count. */
	FString Note;
};

struct NEXORADRILLS_API FCircuitConfig
{
	float CountdownSeconds = 3.f;
	float StationSeconds = 20.f;
	float RestSeconds = 5.f;
	/** Medal thresholds for a 20 s station (scaled to the station length). */
	int32 Bronze[4] = { 14, 8, 3, 2 };
	int32 Silver[4] = { 20, 12, 5, 4 };
	int32 Gold[4] = { 28, 16, 7, 6 };
	int32 RepPoints[4] = { 10, 15, 60, 80 };
	int32 MedalPoints[4] = { 0, 50, 100, 200 };
	float CueGapMin = 1.2f;
	float CueGapMax = 2.4f;
	float CueWindow = 1.3f;
};

struct NEXORADRILLS_API FCircuitSnapshot
{
	ECircuitStep Step = ECircuitStep::Ready;
	bool bPaused = false;
	ECircuitStation Station = ECircuitStation::SpeedPunches;
	/** Countdown, station or rest time left. */
	float StepRemaining = 0.f;
	int32 Reps[4] = {};
	int32 Medals[4] = {};
	int32 Wrong = 0;
	int32 CuesMissed = 0;
	int32 Score = 0;
	bool bGuard = false;
	bool bCue = false;
	float CueAge = 0.f;
	/** 0 waiting for the left, 1 waiting for the right. */
	int32 CueProgress = 0;
	TArray<ENexoraMove> Combo;
	int32 ComboProgress = 0;
};

class NEXORADRILLS_API FCircuitModel
{
public:
	explicit FCircuitModel(const FCircuitConfig& InConfig = FCircuitConfig(), int32 Seed = 1) { Reset(InConfig, Seed); }

	void Reset(const FCircuitConfig& InConfig, int32 Seed);
	void Start();
	void Tick(float DeltaSeconds);
	void Move(ENexoraMove Move);
	void SetGuard(bool bUp) { bGuard = bUp; }
	void SetPaused(bool bPaused) { bPausedFlag = bPaused && Step != ECircuitStep::Finished; }
	void Finish();

	FCircuitSnapshot MakeSnapshot() const;
	void ConsumeEvents(TArray<FCircuitEvent>& Out) { Out.Append(Events); Events.Reset(); }
	const FCircuitConfig& GetConfig() const { return Config; }

	/** The medal for these reps at this station (thresholds scaled to the station length). */
	int32 MedalFor(ECircuitStation Station, int32 Reps) const;
	static const TCHAR* StationName(ECircuitStation Station);
	static const TCHAR* MedalName(int32 Medal);

private:
	void BeginStation(ECircuitStation Station);
	void EndStation();
	void NewCombo();
	void Wrong(const TCHAR* Note);
	void Rep();
	FCircuitEvent& Emit(ECircuitEventType Type);

	FCircuitConfig Config;
	FRandomStream Random;
	TArray<FCircuitEvent> Events;
	ECircuitStep Step = ECircuitStep::Ready;
	bool bPausedFlag = false;
	ECircuitStation Station = ECircuitStation::SpeedPunches;
	float StepRemaining = 0.f;
	int32 Reps[4] = {};
	int32 Medals[4] = {};
	int32 WrongCount = 0;
	int32 CuesMissed = 0;
	int32 Score = 0;
	bool bGuard = false;
	int32 LastHand = -1;
	int32 LastSlip = 0;
	bool bCue = false;
	float CueAge = 0.f;
	int32 CueProgress = 0;
	float NextCueIn = 1.5f;
	TArray<ENexoraMove> Combo;
	int32 ComboProgress = 0;
	int32 LastComboIndex = -1;
};
