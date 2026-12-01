// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Tracking/TrackingTypes.h"

/** Result of feeding one datagram to FTrackingReceiver. */
struct NEXORACORE_API FTrackingReceiveOutcome
{
	ETrackingVerdict Verdict = ETrackingVerdict::Rejected;
	/** Filled whenever the datagram passed validation (also for later drops). */
	FTrackingMessage Message;
	bool bParsed = false;
	/** Reason for any verdict other than Accepted. */
	FString Error;
	/** The datagram started a new tracker session (rule 3). */
	bool bNewSession = false;
	/** HEARTBEAT state fields that disagreed with the receiver's view (bit 0 guard, 1 tracking, 2 calibrated). */
	uint8 CorrectedMask = 0;

	bool IsAccepted() const { return Verdict == ETrackingVerdict::Accepted; }
};

/** Receiver's view of the tracker, reset when a new session starts. */
struct NEXORACORE_API FTrackingReceiverState
{
	FString SessionId;
	ETrackingSource Source = ETrackingSource::Webcam;
	bool bHasLastSeq = false;
	int64 LastSeq = 0;
	ETrackingTriState Guard = ETrackingTriState::Unknown;
	ETrackingTriState TrackingOk = ETrackingTriState::Unknown;
	ETrackingTriState Calibrated = ETrackingTriState::Unknown;
};

/**
 * Tracking Event Protocol v1 receiver rules 1-7, without any I/O, so it can be
 * tested deterministically. A C++ port of the Python reference receiver
 * (MotionTracking/src/nexora_tracking/listener.py, ReceiverModel); keep both in step.
 *
 *  1-2  validation (NexoraTracking::ParseDatagram)
 *  3    a new session_id resets sequence tracking and retires the old id (last 4 kept)
 *  4    within a session, seq <= last accepted seq is dropped
 *  5    at most 60 action events and 200 datagrams of any kind per rolling second
 *  6    guard / tracking / calibration reconciled from every HEARTBEAT; TRACKING_LOST clears guard
 *  7    connected while a valid message arrived within 2 s; guard cleared on disconnect
 *
 * Times are receiver clock seconds and must not decrease between calls.
 */
class NEXORACORE_API FTrackingReceiver
{
public:
	struct FLimits
	{
		int32 ActionEventsPerSecond = 60;
		int32 DatagramsPerSecond = 200;
		double ConnectionTimeoutSeconds = 2.0;
		int32 RetiredSessionsKept = 4;
	};

	FTrackingReceiver() = default;
	explicit FTrackingReceiver(const FLimits& InLimits) : Limits(InLimits) {}

	FTrackingReceiveOutcome Receive(TConstArrayView<uint8> Payload, double NowSeconds);

	/** Rule 7. Returns whether the link counts as connected; clears guard when it does not. */
	bool UpdateConnection(double NowSeconds);

	const FTrackingReceiverState& GetState() const { return State; }
	const FTrackingReceiverStats& GetStats() const { return Stats; }
	const TArray<FString>& GetRetiredSessions() const { return Retired; }

	void Reset();

private:
	static void Prune(TArray<double>& Times, double Now);
	uint8 ApplyState(const FTrackingMessage& Message);

	FLimits Limits;
	FTrackingReceiverState State;
	FTrackingReceiverStats Stats;
	TArray<FString> Retired;
	TArray<double> ActionTimes;
	TArray<double> AllTimes;
	bool bHasValidMessage = false;
	double LastValidSeconds = 0.0;
};
