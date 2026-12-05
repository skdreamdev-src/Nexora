// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tracking/PlayerPose.h"
#include "Tracking/TrackingReceiver.h"
#include "Tracking/TrackingTypes.h"
#include "Tracking/TrackingUdpListener.h" // complete type: the generated code destroys the TUniquePtr
#include "PlayerTrackingSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnTrackingMessage, const FTrackingMessage& /*Message*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnTrackingFlagChanged, bool /*bValue*/);

/**
 * Receives webcam tracking events from the Python tracker (MotionTracking/) over
 * UDP, per Tracking Event Protocol v1, and hands them to the game.
 *
 * - Listens on 127.0.0.1:47777 by default. Settings: [/Script/NexoraCore.PlayerTrackingSubsystem]
 *   in DefaultGame.ini, or the command line: -NexoraTrackingPort=N, -NexoraTrackingHost=H,
 *   -NoNexoraTracking. Loopback only.
 * - Applies receiver rules 1-7 (FTrackingReceiver) on the game thread, once per frame,
 *   also while the game is paused. If the port is busy it retries every few seconds.
 * - Never blocks or freezes gameplay: keyboard/gamepad input stays active throughout.
 *   Gameplay rules and cooldowns are applied by the game (rule 8), not here.
 * - An action event that waited longer than MaxActionDelaySeconds between arrival and
 *   dispatch (a frame hitch) is counted as expired and not dispatched: a late punch is
 *   worse than a lost one.
 */
UCLASS(Config = Game)
class NEXORACORE_API UPlayerTrackingSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Listen for the tracker at all. */
	UPROPERTY(Config, EditAnywhere, Category = "Tracking")
	bool bEnabled = true;

	/** Loopback address to listen on. */
	UPROPERTY(Config, EditAnywhere, Category = "Tracking")
	FString Host = TEXT("127.0.0.1");

	UPROPERTY(Config, EditAnywhere, Category = "Tracking", meta = (ClampMin = "0", ClampMax = "65535"))
	int32 Port = 47777;

	/** Action events older than this when the game thread reaches them are dropped. */
	UPROPERTY(Config, EditAnywhere, Category = "Tracking", meta = (ClampMin = "0.05"))
	float MaxActionDelaySeconds = 0.5f;

	UFUNCTION(BlueprintPure, Category = "Nexora|Tracking")
	FTrackingStatus GetStatus() const;

	/** Rule 7: a valid message arrived within the last 2 s. */
	UFUNCTION(BlueprintPure, Category = "Nexora|Tracking")
	bool IsConnected() const { return bConnected; }

	/** Guard the game should apply from tracking (tracker reports guard and the link is up). */
	UFUNCTION(BlueprintPure, Category = "Nexora|Tracking")
	bool IsGuardActive() const { return bEffectiveGuard; }

	/** The latest pose (Pose Stream, event port + 1) if it arrived within MaxAgeSeconds, else null.
	 *  The default (what the arms use) still accepts a slow camera program (2 pictures a second). */
	const FNexoraPlayerPose* GetFreshPose(double MaxAgeSeconds = 1.0) const;
	/** The camera sees at least one arm right now. */
	bool AreArmsLive() const;
	int32 GetPosesReceived() const { return PosesReceived; }
	int32 GetPosesRejected() const { return PosesRejected; }

	/** Every accepted event except HEARTBEAT, in arrival order (expired actions excluded). */
	FOnTrackingMessage OnTrackingEvent;
	/** IsGuardActive() changed (GUARD_ON/OFF, heartbeat correction, tracking lost, disconnect). */
	FOnTrackingFlagChanged OnGuardChanged;
	/** IsConnected() changed. */
	FOnTrackingFlagChanged OnConnectionChanged;

	/** Processes queued datagrams now (normally once per frame). Exposed for tests. */
	void Pump();

	/** Turns the receiver on or off at runtime (Settings > Webcam tracking). -NoNexoraTracking wins. */
	void SetEnabled(bool bOn);

	static FString DescribeTriState(ETrackingTriState Value, const TCHAR* Yes, const TCHAR* No);

private:
	bool TickTracking(float DeltaSeconds);
	void ApplyUserSettings();
	FDelegateHandle SettingsHandle;
	bool bDisabledByCommandLine = false;
	void TryListen(double Now);
	void ProcessOutcome(const struct FTrackingReceiveOutcome& Outcome, double Now);
	void UpdateDerivedState(double Now);
	void NoteProblem(const FString& Problem, double Now, bool bLog);
	FString EndpointString() const;

	void PumpPoses();
	/** Saved/Logs/ArmsReport.txt, a line every 10 s (also in Shipping, which has no log). */
	void UpdateArmsReport(double Now);

	double ReportFrom = -1.0;
	int32 ReportTicks = 0;
	int32 ReportFresh = 0;
	int32 ReportArm[2] = { 0, 0 };
	int32 ReportPosesAt = 0;
	int32 ReportRejectedAt = 0;
	int32 ReportLines = 0;

	TUniquePtr<FTrackingUdpListener> Listener;
	TUniquePtr<FTrackingUdpListener> PoseListener;
	FNexoraPlayerPose Pose;
	bool bHavePose = false;
	int32 PosesReceived = 0;
	int32 PosesRejected = 0;
	ENexoraPoseState LoggedPoseState = ENexoraPoseState::Starting;
	FTrackingReceiver Receiver;
	FTSTicker::FDelegateHandle TickHandle;

	FString ListenError;
	double NextListenAttempt = 0.0;
	bool bConnected = false;
	bool bEffectiveGuard = false;
	int32 Disconnects = 0;
	int32 Expired = 0;

	bool bHasLastEvent = false;
	FTrackingMessage LastEvent;
	float LastDispatchLatencyMs = 0.f;
	FString LastProblem;
	double LastProblemTime = -1.0;
	int32 ProblemsLogged = 0;

	/** Arrival times of accepted events / all datagrams in the last second (rates). */
	TArray<double> RecentEventTimes;
	TArray<double> RecentDatagramTimes;
};
