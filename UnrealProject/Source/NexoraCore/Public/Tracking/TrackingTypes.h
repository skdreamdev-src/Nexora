// Copyright Nexora project.
// Types of the Tracking Event Protocol v1 (Documentation/Technical/Tracking_Event_Protocol.md).
#pragma once

#include "CoreMinimal.h"
#include "TrackingTypes.generated.h"

/** Wire event names, in the order of the protocol's event table. */
UENUM(BlueprintType)
enum class ETrackingEventType : uint8
{
	LeftPunch,
	RightPunch,
	GuardOn,
	GuardOff,
	DodgeLeft,
	DodgeRight,
	Calibrated,
	TrackingLost,
	TrackingRestored,
	Heartbeat,
};

UENUM(BlueprintType)
enum class ETrackingSource : uint8
{
	Webcam,
	Keyboard,
	Synthetic,
};

/** Receiver's view of a tracker flag; Unknown until the current session reported it. */
UENUM(BlueprintType)
enum class ETrackingTriState : uint8
{
	Unknown,
	No,
	Yes,
};

/** What the receiver did with one datagram (receiver rules 1-5). */
UENUM(BlueprintType)
enum class ETrackingVerdict : uint8
{
	Accepted,
	Rejected,       // rules 1-2: invalid datagram or fields
	RetiredSession, // rule 3: late packet from a replaced tracker process
	StaleSeq,       // rule 4: duplicate or reordered
	RateLimited,    // rule 5: more than 60 action events in a second
	Flooded,        // rule 5: more than 200 datagrams in a second
};

/** One validated protocol message. */
USTRUCT(BlueprintType)
struct NEXORACORE_API FTrackingMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	ETrackingEventType Event = ETrackingEventType::Heartbeat;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	float Confidence = 0.f;

	/** Sender's monotonic clock at send time; only comparable within one session. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	int64 TimestampMs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	int64 Seq = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	FString SessionId;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	ETrackingSource Source = ETrackingSource::Webcam;

	/** Camera frame capture to send, in ms; -1 when the sender did not include it. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	int32 CaptureLatencyMs = -1;

	/** HEARTBEAT only (ignored on other events). */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	bool bGuardActive = false;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	bool bTrackingOk = false;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	bool bCalibrated = false;

	/** Receiver clock (FPlatformTime::Seconds) when the datagram arrived. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking")
	double ReceivedAtSeconds = 0.0;
};

/** Receiver counters, matching the Python reference receiver's statistics. */
USTRUCT(BlueprintType)
struct NEXORACORE_API FTrackingReceiverStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 Received = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 Accepted = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 Rejected = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 RetiredSession = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 StaleSeq = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 RateLimited = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 Flooded = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 Sessions = 0;
	/** State fields a HEARTBEAT had to correct (an event was lost). */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 StateCorrections = 0;
	/** Accepted messages per event type. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") TMap<ETrackingEventType, int32> ByEvent;

	int32 CountOf(ETrackingEventType Event) const
	{
		const int32* Found = ByEvent.Find(Event);
		return Found ? *Found : 0;
	}
};

/** Snapshot of the tracking link for HUDs, debug overlays and tests. */
USTRUCT(BlueprintType)
struct NEXORACORE_API FTrackingStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tracking") bool bEnabled = false;
	/** The UDP socket is bound and the receive thread runs. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") bool bListening = false;
	/** udp://host:port the receiver uses (or tries to use). */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") FString Endpoint;
	/** Why listening failed (empty when listening or disabled). */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") FString ListenError;

	/** Rule 7: a valid message arrived within the last 2 s. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") bool bConnected = false;
	/** Times the link went from connected to disconnected. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 Disconnects = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") FString SessionId;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") ETrackingSource Source = ETrackingSource::Webcam;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking") ETrackingTriState Guard = ETrackingTriState::Unknown;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") ETrackingTriState TrackingOk = ETrackingTriState::Unknown;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") ETrackingTriState Calibrated = ETrackingTriState::Unknown;
	/** Guard the game should apply: tracker reports guard and the link is up. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") bool bEffectiveGuard = false;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking") bool bHasLastEvent = false;
	/** Last accepted event other than HEARTBEAT. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") FTrackingMessage LastEvent;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") float LastEventAgeSeconds = 0.f;
	/** Arrival on the socket to dispatch on the game thread, for the last event, in ms. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") float LastDispatchLatencyMs = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking") float EventsPerSecond = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") float DatagramsPerSecond = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking") FTrackingReceiverStats Stats;
	/** Action events dropped because they waited too long before dispatch (frame hitch). */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 Expired = 0;
	/** Datagrams from a non-loopback address (should be impossible on a loopback bind). */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 DroppedNonLoopback = 0;
	/** Datagrams dropped because the game thread fell behind (queue full). */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") int32 DroppedQueueFull = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Tracking") FString LastProblem;
	/** Seconds since LastProblem; negative when there was none. */
	UPROPERTY(BlueprintReadOnly, Category = "Tracking") float LastProblemAgeSeconds = -1.f;
};
