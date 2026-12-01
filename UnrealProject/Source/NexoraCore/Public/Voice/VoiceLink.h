// Copyright Nexora project. Voice Link Protocol v1 (Documentation/Technical/Voice_Link_Protocol.md):
// message parsing/validation and a non-blocking TCP client, pumped on the game thread.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class FSocket;

enum class EVoiceMessageType : uint8
{
	Unknown,
	Hello,
	Status,
	Utterance,
	Speech,
	SpeechError,
	Reply,
	ReplyError,
	Ping,
	Error
};

struct NEXORACORE_API FVoiceProviderInfo
{
	FString Provider;
	bool bReady = false;
	FString Detail;
};

/** One validated message from the voice service. Only the fields of its type are set. */
struct NEXORACORE_API FVoiceLinkMessage
{
	EVoiceMessageType Type = EVoiceMessageType::Unknown;
	int32 Id = 0;
	/** utterance/reply text; error reason; status detail; hello service name. */
	FString Text;
	float Confidence = 0.f;
	int32 DurationMs = 0;
	/** stt_ms / tts_ms / llm_ms. */
	int32 ProcessingMs = 0;
	FString Mic;
	float Level = 0.f;
	int32 SampleRate = 0;
	/** Decoded 16-bit little-endian mono PCM (speech). */
	TArray<uint8> Pcm;
	/** Speech arrives sentence by sentence: part index, and whether this part ends the line. */
	int32 Part = 0;
	bool bFinal = true;
	FString Action;
	FString Provider;
	FVoiceProviderInfo Stt, Tts, Llm;
	TArray<FString> Devices;
};

namespace NexoraVoiceLink
{
	constexpr int32 DefaultPort = 47781;
	constexpr int32 MaxLineBytes = 4 * 1024 * 1024;
	constexpr float MaxSpeechSeconds = 15.f;
	constexpr double PingIntervalSeconds = 2.0;
	constexpr double PeerTimeoutSeconds = 6.0;

	/** Parses and validates one line (without the newline). Unknown types parse as Unknown. */
	NEXORACORE_API bool ParseLine(const char* Utf8, int32 Length, FVoiceLinkMessage& Out, FString& Error);
	NEXORACORE_API bool ParseLine(const FString& Line, FVoiceLinkMessage& Out, FString& Error);

	/** Serialises a message (adds "v":1) as one line including the trailing newline, UTF-8. */
	NEXORACORE_API TArray<uint8> Encode(const TSharedRef<FJsonObject>& Message);

	NEXORACORE_API const TCHAR* TypeName(EVoiceMessageType Type);
}

/**
 * NDJSON over TCP, client side. Non-blocking: Tick() connects (and reconnects every
 * RetrySeconds), sends queued lines, reads complete lines and keeps the link alive.
 * All on the calling thread; nothing here blocks.
 */
class NEXORACORE_API FVoiceLinkClient
{
public:
	~FVoiceLinkClient();

	void Configure(const FString& InHost, int32 InPort);
	void SetEnabled(bool bInEnabled);

	/** Returns the messages received during this tick (validated). */
	void Tick(double Now, TArray<FVoiceLinkMessage>& OutMessages);

	bool IsConnected() const { return State == EState::Connected; }
	/** Queues a message. Returns false (and drops it) when not connected. */
	bool Send(const TSharedRef<FJsonObject>& Message);
	void Disconnect(const FString& Why);

	FString GetEndpoint() const { return FString::Printf(TEXT("%s:%d"), *Host, Port); }
	FString GetLastError() const { return LastError; }
	int32 GetConnections() const { return Connections; }
	int32 GetInvalidMessages() const { return Invalid; }
	int32 GetReceivedMessages() const { return Received; }

	double RetrySeconds = 2.0;

private:
	enum class EState : uint8 { Idle, Connecting, Connected };

	void StartConnect(double Now);
	void PumpConnecting(double Now);
	void PumpConnected(double Now, TArray<FVoiceLinkMessage>& OutMessages);
	void CloseSocket();

	FString Host = TEXT("127.0.0.1");
	int32 Port = NexoraVoiceLink::DefaultPort;
	bool bEnabled = true;
	EState State = EState::Idle;
	FSocket* Socket = nullptr;
	double NextAttempt = 0.0;
	double ConnectStarted = 0.0;
	double LastReceive = 0.0;
	double LastSend = 0.0;
	TArray<uint8> ReceiveBuffer;
	TArray<uint8> SendBuffer;
	FString LastError;
	int32 Connections = 0;
	int32 Invalid = 0;
	int32 Received = 0;
};
