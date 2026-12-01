// Copyright Nexora project.
#include "Tracking/TrackingReceiver.h"

#include "Tracking/TrackingProtocol.h"

void FTrackingReceiver::Reset()
{
	State = FTrackingReceiverState();
	Stats = FTrackingReceiverStats();
	Retired.Reset();
	ActionTimes.Reset();
	AllTimes.Reset();
	bHasValidMessage = false;
	LastValidSeconds = 0.0;
}

void FTrackingReceiver::Prune(TArray<double>& Times, double Now)
{
	// Rolling one-second window: keep times in (Now - 1 s, Now].
	int32 Expired = 0;
	while (Expired < Times.Num() && Now - Times[Expired] >= 1.0)
	{
		++Expired;
	}
	if (Expired > 0)
	{
		Times.RemoveAt(0, Expired, EAllowShrinking::No);
	}
}

FTrackingReceiveOutcome FTrackingReceiver::Receive(TConstArrayView<uint8> Payload, double Now)
{
	FTrackingReceiveOutcome Out;
	++Stats.Received;

	// Rules 1-2.
	if (!NexoraTracking::ParseDatagram(Payload, Out.Message, Out.Error))
	{
		++Stats.Rejected;
		Out.Verdict = ETrackingVerdict::Rejected;
		return Out;
	}
	Out.bParsed = true;
	Out.Message.ReceivedAtSeconds = Now;
	const FTrackingMessage& M = Out.Message;

	// Rule 3: late packets from a replaced tracker process.
	if (Retired.Contains(M.SessionId))
	{
		++Stats.RetiredSession;
		Out.Verdict = ETrackingVerdict::RetiredSession;
		Out.Error = FString::Printf(TEXT("session %s was retired"), *M.SessionId);
		return Out;
	}
	bHasValidMessage = true;
	LastValidSeconds = Now;

	// Rule 5: flood guard over all datagrams, then the action limit.
	Prune(AllTimes, Now);
	if (AllTimes.Num() >= Limits.DatagramsPerSecond)
	{
		++Stats.Flooded;
		Out.Verdict = ETrackingVerdict::Flooded;
		Out.Error = FString::Printf(TEXT("flood guard: more than %d datagrams/s"), Limits.DatagramsPerSecond);
		return Out;
	}
	AllTimes.Add(Now);

	const bool bAction = NexoraTracking::IsActionEvent(M.Event);
	if (bAction)
	{
		Prune(ActionTimes, Now);
		if (ActionTimes.Num() >= Limits.ActionEventsPerSecond)
		{
			++Stats.RateLimited;
			Out.Verdict = ETrackingVerdict::RateLimited;
			Out.Error = FString::Printf(TEXT("action rate limit: more than %d actions/s"), Limits.ActionEventsPerSecond);
			return Out;
		}
	}

	// Rules 3-4: session change or stale sequence number.
	Out.bNewSession = M.SessionId != State.SessionId;
	if (Out.bNewSession)
	{
		if (!State.SessionId.IsEmpty())
		{
			Retired.Add(State.SessionId);
			while (Retired.Num() > Limits.RetiredSessionsKept)
			{
				Retired.RemoveAt(0);
			}
		}
		State = FTrackingReceiverState();
		State.SessionId = M.SessionId;
		++Stats.Sessions;
	}
	else if (State.bHasLastSeq && M.Seq <= State.LastSeq)
	{
		++Stats.StaleSeq;
		Out.Verdict = ETrackingVerdict::StaleSeq;
		Out.Error = FString::Printf(TEXT("seq %lld <= last accepted %lld"), M.Seq, State.LastSeq);
		return Out;
	}

	State.bHasLastSeq = true;
	State.LastSeq = M.Seq;
	State.Source = M.Source;
	if (bAction)
	{
		ActionTimes.Add(Now);
	}
	Out.CorrectedMask = ApplyState(M);
	++Stats.Accepted;
	++Stats.ByEvent.FindOrAdd(M.Event);
	Out.Verdict = ETrackingVerdict::Accepted;
	return Out;
}

uint8 FTrackingReceiver::ApplyState(const FTrackingMessage& M)
{
	auto Set = [](ETrackingTriState& Field, bool bValue) { Field = bValue ? ETrackingTriState::Yes : ETrackingTriState::No; };
	switch (M.Event)
	{
	case ETrackingEventType::GuardOn: Set(State.Guard, true); break;
	case ETrackingEventType::GuardOff: Set(State.Guard, false); break;
	case ETrackingEventType::TrackingLost:
		Set(State.TrackingOk, false);
		Set(State.Guard, false); // rule 6
		break;
	case ETrackingEventType::TrackingRestored: Set(State.TrackingOk, true); break;
	case ETrackingEventType::Calibrated: Set(State.Calibrated, true); break;
	case ETrackingEventType::Heartbeat:
	{
		// Rule 6: every heartbeat carries the full state, so a lost event heals here.
		uint8 Mask = 0;
		ETrackingTriState* Fields[] = { &State.Guard, &State.TrackingOk, &State.Calibrated };
		const bool Values[] = { M.bGuardActive, M.bTrackingOk, M.bCalibrated };
		for (int32 I = 0; I < 3; ++I)
		{
			const ETrackingTriState New = Values[I] ? ETrackingTriState::Yes : ETrackingTriState::No;
			if (*Fields[I] != ETrackingTriState::Unknown && *Fields[I] != New)
			{
				Mask |= static_cast<uint8>(1u << I);
				++Stats.StateCorrections;
			}
			*Fields[I] = New;
		}
		return Mask;
	}
	default:
		break;
	}
	return 0;
}

bool FTrackingReceiver::UpdateConnection(double Now)
{
	const bool bConnected = bHasValidMessage && Now - LastValidSeconds <= Limits.ConnectionTimeoutSeconds;
	if (!bConnected && State.Guard != ETrackingTriState::Unknown)
	{
		State.Guard = ETrackingTriState::No; // rule 7
	}
	return bConnected;
}
