// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Tracking/TrackingTypes.h"

/**
 * Tracking Event Protocol v1, receiver rules 1-2: datagram and field validation.
 *
 * The parser is a small strict RFC 8259 JSON reader written for this protocol
 * instead of UE's FJsonSerializer, so that its verdicts match the Python
 * reference (MotionTracking/src/nexora_tracking/protocol.py) on every edge case:
 * trailing data, raw control characters, number spelling, NaN/Infinity, invalid
 * UTF-8, BOM, duplicate keys (last wins). Both implementations are checked
 * against Documentation/Technical/Tracking_Protocol_v1_Vectors.json.
 */
namespace NexoraTracking
{
	constexpr int32 SchemaVersion = 1;
	constexpr int32 MaxDatagramBytes = 1024;
	constexpr int32 MaxCaptureLatencyMs = 5000;
	constexpr int32 DefaultPort = 47777;
	inline const TCHAR* DefaultHost = TEXT("127.0.0.1");

	/**
	 * Validates one datagram and fills OutMessage (ReceivedAtSeconds is left to the caller).
	 * @return false with a human-readable reason in OutError when the datagram must be rejected.
	 */
	NEXORACORE_API bool ParseDatagram(TConstArrayView<uint8> Payload, FTrackingMessage& OutMessage, FString& OutError);

	/** Action events are confidence-filtered by the sender and rate limited by the receiver. */
	NEXORACORE_API bool IsActionEvent(ETrackingEventType Event);

	/** Wire name, e.g. "LEFT_PUNCH". */
	NEXORACORE_API const TCHAR* EventName(ETrackingEventType Event);

	/** Wire name, e.g. "webcam". */
	NEXORACORE_API const TCHAR* SourceName(ETrackingSource Source);
}
