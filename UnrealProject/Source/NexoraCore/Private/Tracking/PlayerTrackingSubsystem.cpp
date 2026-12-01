// Copyright Nexora project.
#include "Tracking/PlayerTrackingSubsystem.h"
#include "Settings/NexoraUserSettings.h"

#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NexoraLog.h"
#include "Stats/Stats.h"
#include "Tracking/TrackingProtocol.h"
#include "Tracking/TrackingUdpListener.h"

namespace
{
	constexpr double ListenRetrySeconds = 3.0;
	/** Problems (rejected/dropped datagrams) logged in full before the log is throttled. */
	constexpr int32 ProblemsLoggedInFull = 20;

	void PruneOlderThanOneSecond(TArray<double>& Times, double Now)
	{
		int32 N = 0;
		while (N < Times.Num() && Now - Times[N] > 1.0)
		{
			++N;
		}
		if (N > 0)
		{
			Times.RemoveAt(0, N, EAllowShrinking::No);
		}
	}

	const TCHAR* VerdictName(ETrackingVerdict Verdict)
	{
		switch (Verdict)
		{
		case ETrackingVerdict::Accepted: return TEXT("accepted");
		case ETrackingVerdict::Rejected: return TEXT("rejected");
		case ETrackingVerdict::RetiredSession: return TEXT("retired session");
		case ETrackingVerdict::StaleSeq: return TEXT("stale seq");
		case ETrackingVerdict::RateLimited: return TEXT("rate limited");
		case ETrackingVerdict::Flooded: return TEXT("flooded");
		}
		return TEXT("?");
	}
}

bool UPlayerTrackingSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Not on dedicated servers: tracking is local player input.
	const UGameInstance* GameInstance = Cast<UGameInstance>(Outer);
	return GameInstance && !GameInstance->IsDedicatedServerInstance();
}

void UPlayerTrackingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const TCHAR* CommandLine = FCommandLine::Get();
	FParse::Value(CommandLine, TEXT("NexoraTrackingPort="), Port);
	FParse::Value(CommandLine, TEXT("NexoraTrackingHost="), Host);
	if (FParse::Param(CommandLine, TEXT("NoNexoraTracking")))
	{
		bEnabled = false;
		bDisabledByCommandLine = true;
	}
	else if (const UNexoraUserSettings* Settings = UNexoraUserSettings::Get(); Settings && !Settings->bWebcamTracking
		&& !FParse::Param(CommandLine, TEXT("NexoraTrackingSmoke")))
	{
		bEnabled = false;
	}
	SettingsHandle = UNexoraUserSettings::OnChanged().AddUObject(this, &UPlayerTrackingSubsystem::ApplyUserSettings);
	if (!bEnabled)
	{
		UE_LOG(LogNexoraTracking, Display, TEXT("Webcam tracking receiver disabled; keyboard/gamepad only."));
	}
	Listener = MakeUnique<FTrackingUdpListener>();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UPlayerTrackingSubsystem::TickTracking), 0.f);
	if (bEnabled)
	{
		TryListen(FPlatformTime::Seconds());
	}
}

void UPlayerTrackingSubsystem::ApplyUserSettings()
{
	if (const UNexoraUserSettings* Settings = UNexoraUserSettings::Get())
	{
		SetEnabled(Settings->bWebcamTracking);
	}
}

void UPlayerTrackingSubsystem::SetEnabled(bool bOn)
{
	if (bOn == bEnabled || (bOn && bDisabledByCommandLine))
	{
		return;
	}
	bEnabled = bOn;
	if (!bOn)
	{
		if (Listener)
		{
			Listener->Shutdown();
		}
		if (bEffectiveGuard)
		{
			bEffectiveGuard = false;
			OnGuardChanged.Broadcast(false);
		}
		if (bConnected)
		{
			bConnected = false;
			OnConnectionChanged.Broadcast(false);
		}
		UE_LOG(LogNexoraTracking, Display, TEXT("Webcam tracking turned off in settings; keyboard/gamepad only."));
	}
	else
	{
		NextListenAttempt = 0.0;
		UE_LOG(LogNexoraTracking, Display, TEXT("Webcam tracking turned on in settings."));
	}
}

void UPlayerTrackingSubsystem::Deinitialize()
{
	UNexoraUserSettings::OnChanged().Remove(SettingsHandle);
	FTSTicker::RemoveTicker(TickHandle);
	TickHandle.Reset();
	if (Listener)
	{
		Listener->Shutdown();
		Listener.Reset();
	}
	OnTrackingEvent.Clear();
	OnGuardChanged.Clear();
	OnConnectionChanged.Clear();
	Super::Deinitialize();
}

FString UPlayerTrackingSubsystem::EndpointString() const
{
	const int32 Shown = Listener && Listener->IsListening() ? Listener->GetBoundPort() : Port;
	return FString::Printf(TEXT("udp://%s:%d"), *Host, Shown);
}

void UPlayerTrackingSubsystem::TryListen(double Now)
{
	NextListenAttempt = Now + ListenRetrySeconds;
	FString Error;
	if (Listener->Start(Host, Port, Error))
	{
		ListenError.Reset();
		UE_LOG(LogNexoraTracking, Display, TEXT("Webcam tracking: listening on %s (start the tracker with: python -m nexora_tracking run)"), *EndpointString());
		return;
	}
	if (Error != ListenError)
	{
		UE_LOG(LogNexoraTracking, Warning, TEXT("Webcam tracking unavailable: %s. Retrying every %.0f s; keyboard/gamepad still work."), *Error, ListenRetrySeconds);
	}
	ListenError = Error;
}

bool UPlayerTrackingSubsystem::TickTracking(float /*DeltaSeconds*/)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_NexoraTrackingTick);
	if (!bEnabled || !Listener)
	{
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (!Listener->IsListening() && Now >= NextListenAttempt)
	{
		TryListen(Now);
	}
	Pump();
	return true;
}

void UPlayerTrackingSubsystem::Pump()
{
	if (!Listener)
	{
		return;
	}
	TArray<FTrackingUdpListener::FDatagram> Datagrams;
	Listener->Drain(Datagrams);
	for (const FTrackingUdpListener::FDatagram& Datagram : Datagrams)
	{
		RecentDatagramTimes.Add(Datagram.ArrivalSeconds);
		const FTrackingReceiveOutcome Outcome = Receiver.Receive(Datagram.Bytes, Datagram.ArrivalSeconds);
		ProcessOutcome(Outcome, FPlatformTime::Seconds());
	}
	// Drain first, then judge the connection: datagrams that arrived during a long frame
	// still count, so a hitch alone never looks like a disconnect.
	const double Now = FPlatformTime::Seconds();
	UpdateDerivedState(Now);
	PruneOlderThanOneSecond(RecentEventTimes, Now);
	PruneOlderThanOneSecond(RecentDatagramTimes, Now);
}

void UPlayerTrackingSubsystem::NoteProblem(const FString& Problem, double Now, bool bLog)
{
	LastProblem = Problem;
	LastProblemTime = Now;
	if (!bLog)
	{
		return;
	}
	++ProblemsLogged;
	if (ProblemsLogged <= ProblemsLoggedInFull || ProblemsLogged % 100 == 0)
	{
		UE_LOG(LogNexoraTracking, Warning, TEXT("%s%s"), *Problem,
			ProblemsLogged == ProblemsLoggedInFull ? TEXT(" (further problems are logged every 100th)") : TEXT(""));
	}
}

void UPlayerTrackingSubsystem::ProcessOutcome(const FTrackingReceiveOutcome& Outcome, double Now)
{
	if (!Outcome.IsAccepted())
	{
		const FString What = Outcome.bParsed
			? FString::Printf(TEXT("Tracking datagram dropped (%s): %s %s seq=%lld"), VerdictName(Outcome.Verdict),
				NexoraTracking::EventName(Outcome.Message.Event), *Outcome.Error, Outcome.Message.Seq)
			: FString::Printf(TEXT("Tracking datagram rejected: %s"), *Outcome.Error);
		NoteProblem(What, Now, true);
		return;
	}

	const FTrackingMessage& M = Outcome.Message;
	if (Outcome.bNewSession)
	{
		UE_LOG(LogNexoraTracking, Display, TEXT("Tracker session %s started (source %s)."), *M.SessionId, NexoraTracking::SourceName(M.Source));
	}
	if (M.Event == ETrackingEventType::Heartbeat)
	{
		UE_LOG(LogNexoraTracking, Verbose, TEXT("HEARTBEAT seq=%lld guard=%d tracking=%d calibrated=%d"), M.Seq, M.bGuardActive, M.bTrackingOk, M.bCalibrated);
		if (Outcome.CorrectedMask != 0)
		{
			UE_LOG(LogNexoraTracking, Log, TEXT("Heartbeat corrected a lost event:%s%s%s"),
				(Outcome.CorrectedMask & 1) ? TEXT(" guard") : TEXT(""), (Outcome.CorrectedMask & 2) ? TEXT(" tracking") : TEXT(""),
				(Outcome.CorrectedMask & 4) ? TEXT(" calibration") : TEXT(""));
		}
		// The state change (if any) is published by UpdateDerivedState.
		UpdateDerivedState(Now);
		return;
	}

	const float DelayMs = static_cast<float>((Now - M.ReceivedAtSeconds) * 1000.0);
	const bool bDiscreteAction = M.Event == ETrackingEventType::LeftPunch || M.Event == ETrackingEventType::RightPunch
		|| M.Event == ETrackingEventType::DodgeLeft || M.Event == ETrackingEventType::DodgeRight;
	if (bDiscreteAction && DelayMs > MaxActionDelaySeconds * 1000.f)
	{
		++Expired;
		NoteProblem(FString::Printf(TEXT("Tracking action %s seq=%lld expired: reached the game %.0f ms after arrival"),
			NexoraTracking::EventName(M.Event), M.Seq, DelayMs), Now, true);
		UpdateDerivedState(Now);
		return;
	}

	bHasLastEvent = true;
	LastEvent = M;
	LastDispatchLatencyMs = DelayMs;
	RecentEventTimes.Add(M.ReceivedAtSeconds);
	if (NexoraTracking::IsActionEvent(M.Event))
	{
		UE_LOG(LogNexoraTracking, Log, TEXT("%s conf=%.2f seq=%lld capture_latency=%d ms dispatch=%.1f ms"),
			NexoraTracking::EventName(M.Event), M.Confidence, M.Seq, M.CaptureLatencyMs, DelayMs);
	}
	else
	{
		UE_LOG(LogNexoraTracking, Display, TEXT("%s seq=%lld"), NexoraTracking::EventName(M.Event), M.Seq);
	}
	// Guard first, so a listener that reacts to the event sees the new guard state.
	UpdateDerivedState(Now);
	OnTrackingEvent.Broadcast(M);
}

void UPlayerTrackingSubsystem::UpdateDerivedState(double Now)
{
	const bool bNowConnected = Receiver.UpdateConnection(Now);
	if (bNowConnected != bConnected)
	{
		bConnected = bNowConnected;
		if (!bConnected)
		{
			++Disconnects;
		}
		UE_LOG(LogNexoraTracking, Display, TEXT("Tracker %s."), bConnected ? TEXT("connected") : TEXT("disconnected (no message for 2 s); keyboard/gamepad still active"));
		OnConnectionChanged.Broadcast(bConnected);
	}
	const bool bGuard = bConnected && Receiver.GetState().Guard == ETrackingTriState::Yes;
	if (bGuard != bEffectiveGuard)
	{
		bEffectiveGuard = bGuard;
		OnGuardChanged.Broadcast(bEffectiveGuard);
	}
}

FTrackingStatus UPlayerTrackingSubsystem::GetStatus() const
{
	const double Now = FPlatformTime::Seconds();
	FTrackingStatus S;
	S.bEnabled = bEnabled;
	S.bListening = Listener && Listener->IsListening();
	S.Endpoint = EndpointString();
	S.ListenError = ListenError;
	S.bConnected = bConnected;
	S.Disconnects = Disconnects;
	const FTrackingReceiverState& R = Receiver.GetState();
	S.SessionId = R.SessionId;
	S.Source = R.Source;
	S.Guard = R.Guard;
	S.TrackingOk = R.TrackingOk;
	S.Calibrated = R.Calibrated;
	S.bEffectiveGuard = bEffectiveGuard;
	S.bHasLastEvent = bHasLastEvent;
	S.LastEvent = LastEvent;
	S.LastEventAgeSeconds = bHasLastEvent ? static_cast<float>(Now - LastEvent.ReceivedAtSeconds) : 0.f;
	S.LastDispatchLatencyMs = LastDispatchLatencyMs;
	int32 Events = 0, Datagrams = 0;
	for (const double T : RecentEventTimes) { Events += Now - T <= 1.0 ? 1 : 0; }
	for (const double T : RecentDatagramTimes) { Datagrams += Now - T <= 1.0 ? 1 : 0; }
	S.EventsPerSecond = static_cast<float>(Events);
	S.DatagramsPerSecond = static_cast<float>(Datagrams);
	S.Stats = Receiver.GetStats();
	S.Expired = Expired;
	S.DroppedNonLoopback = Listener ? Listener->GetDroppedNonLoopback() : 0;
	S.DroppedQueueFull = Listener ? Listener->GetDroppedQueueFull() : 0;
	S.LastProblem = LastProblem;
	S.LastProblemAgeSeconds = LastProblemTime >= 0.0 ? static_cast<float>(Now - LastProblemTime) : -1.f;
	return S;
}

FString UPlayerTrackingSubsystem::DescribeTriState(ETrackingTriState Value, const TCHAR* Yes, const TCHAR* No)
{
	switch (Value)
	{
	case ETrackingTriState::Yes: return Yes;
	case ETrackingTriState::No: return No;
	default: return TEXT("?");
	}
}
