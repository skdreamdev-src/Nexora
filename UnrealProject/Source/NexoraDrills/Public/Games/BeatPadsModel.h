// Copyright Nexora project. "Beat Pads" (rhythm): an original 112 BPM training track; notes for
// the left and right punch, the guard and both slips arrive on the beat, shown as glowing notes
// flying into five pads. Hit on time: within 70 ms is perfect, within 140 ms good; a note left alone is a
// miss. The combo multiplies the score. The chart is generated from the track's tempo and a
// seed (sections from simple to busy). Engine-independent (Nexora.Games.BeatPads.*).
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillTypes.h"
#include "Math/RandomStream.h"

enum class EBeatLane : uint8 { Left, Right, Guard, SlipLeft, SlipRight, Count };
enum class EBeatJudge : uint8 { Perfect, Good, Miss };
enum class EBeatEventType : uint8 { Go, Judged, Stray, Finished };

struct NEXORADRILLS_API FBeatNote
{
	int32 Id = 0;
	/** Seconds from the start of the track. */
	float Time = 0.f;
	EBeatLane Lane = EBeatLane::Left;
	bool bJudged = false;
};

struct NEXORADRILLS_API FBeatEvent
{
	EBeatEventType Type = EBeatEventType::Judged;
	int32 NoteId = -1;
	EBeatLane Lane = EBeatLane::Left;
	EBeatJudge Judge = EBeatJudge::Miss;
	/** Hit time minus note time (negative: early). */
	float OffsetMs = 0.f;
	int32 Points = 0;
	int32 Combo = 0;
};

struct NEXORADRILLS_API FBeatConfig
{
	float CountdownSeconds = 2.f;
	/** The track (AudioAssets/build_audio.py writes MUS_BeatPads to match these). */
	float Bpm = 112.f;
	int32 CountInBeats = 4;
	int32 Bars = 32;
	float PerfectWindow = 0.07f;
	float GoodWindow = 0.14f;
	/** Moves may be reported this late (webcam): a note is only missed after that. */
	float InputDelay = 0.f;
	int32 PerfectPoints = 300;
	int32 GoodPoints = 150;
	/** Notes appear this long before they are due. */
	float LookAhead = 1.2f;
};

struct NEXORADRILLS_API FBeatSnapshot
{
	EDrillPhase Phase = EDrillPhase::Ready;
	bool bPaused = false;
	float PhaseRemaining = 0.f;
	float SongTime = 0.f;
	float SongLength = 0.f;
	int32 Score = 0;
	int32 Combo = 0;
	int32 MaxCombo = 0;
	int32 Perfect = 0;
	int32 Good = 0;
	int32 Miss = 0;
	int32 Strays = 0;
	int32 Notes = 0;
	/** 0..1: (perfect + good / 2) / notes judged. */
	float Accuracy = 0.f;
	/** Beat number (from the first count-in click) and how far into it (0..1). */
	int32 Beat = 0;
	float BeatPhase = 0.f;
	/** Notes due within the look-ahead, not yet judged. */
	TArray<FBeatNote> Upcoming;
};

class NEXORADRILLS_API FBeatPadsModel
{
public:
	explicit FBeatPadsModel(const FBeatConfig& InConfig = FBeatConfig(), int32 Seed = 1) { Reset(InConfig, Seed); }

	void Reset(const FBeatConfig& InConfig, int32 Seed);
	void Start();
	void Tick(float DeltaSeconds);
	/** Delay: how long ago the player really moved. */
	void Hit(EBeatLane Lane, float Delay = 0.f);
	/** Re-aligns the song clock with the audio actually playing (only while running). */
	void SyncSongTime(float AudioSeconds);
	void SetPaused(bool bPaused) { Session.bPaused = bPaused && Session.Phase != EDrillPhase::Finished; }
	void Finish();

	FBeatSnapshot MakeSnapshot() const;
	void ConsumeEvents(TArray<FBeatEvent>& Out) { Out.Append(Events); Events.Reset(); }
	const FBeatConfig& GetConfig() const { return Config; }
	const TArray<FBeatNote>& GetChart() const { return Chart; }
	float BeatSeconds() const { return 60.f / Config.Bpm; }

	static void BuildChart(const FBeatConfig& Config, int32 Seed, TArray<FBeatNote>& Out);
	static const TCHAR* Grade(float Accuracy);
	static bool LaneFor(ENexoraMove Move, EBeatLane& OutLane);
	static ENexoraMove MoveFor(EBeatLane Lane);

private:
	void Judge(FBeatNote& Note, EBeatJudge J, float OffsetSeconds);
	FBeatEvent& Emit(EBeatEventType Type);

	FBeatConfig Config;
	FDrillSession Session;
	TArray<FBeatNote> Chart;
	TArray<FBeatEvent> Events;
	float SongTime = 0.f;
	float SongLength = 0.f;
	int32 Score = 0, Combo = 0, MaxCombo = 0, Perfect = 0, Good = 0, Miss = 0, Strays = 0;
};
