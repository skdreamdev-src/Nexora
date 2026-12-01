// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Voice/VoiceLink.h"
#include "NexoraVoiceSubsystem.generated.h"

class USoundWave;

/** Something the player said (from the microphone via the voice service, or typed). */
struct NEXORACORE_API FNexoraUtterance
{
	FString Text;
	float Confidence = 0.f;
	bool bTyped = false;
	int32 RecognitionMs = 0;
};

/** A request for a model-generated reply (see Voice_Link_Protocol.md, "generate"). */
struct NEXORACORE_API FNexoraReplyRequest
{
	FString Utterance;
	FString Intent;
	TSharedPtr<FJsonObject> Context;
	TArray<FString> RecentLines;
	int32 MaxWords = 16;
	TArray<FString> Actions;
};

struct NEXORACORE_API FNexoraVoiceStatus
{
	bool bEnabled = false;
	bool bConnected = false;
	FString Endpoint;
	FString Service;
	FVoiceProviderInfo Stt, Tts, Llm;
	/** off | listening | hearing | processing | muted | unavailable | "" (no service). */
	FString MicState;
	FString MicDetail;
	float MicLevel = 0.f;
	TArray<FString> Devices;
	FString LastError;
	int32 Connections = 0;
	int32 Invalid = 0;
	int32 Utterances = 0;
	int32 SpeechReceived = 0;
	int32 RepliesReceived = 0;
	int32 RequestsTimedOut = 0;
	FString LastHeard;
	float LastHeardConfidence = 0.f;
	double LastHeardTime = -1.0;
	int32 LastSttMs = 0, LastTtsMs = 0, LastLlmMs = 0;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnNexoraUtterance, const FNexoraUtterance&);
/** Id, success, text (reply) or reason, action (reply only). */
DECLARE_MULTICAST_DELEGATE_FourParams(FOnNexoraReply, int32 /*Id*/, bool /*bOk*/, const FString& /*TextOrReason*/, const FString& /*Action*/);
/** Synthesized audio for a "say" request; a line can come in several parts (one per sentence). */
struct NEXORACORE_API FNexoraSpeechChunk
{
	int32 Id = 0;
	/** 16-bit mono PCM; empty on failure. */
	TArray<uint8> Pcm;
	int32 SampleRate = 0;
	int32 Part = 0;
	bool bFinal = true;
	/** Why there is no audio (failure only). */
	FString Reason;
};
DECLARE_MULTICAST_DELEGATE_OneParam(FOnNexoraSpeech, const FNexoraSpeechChunk&);

/**
 * The game's side of the voice service link (Voice_Link_Protocol.md). Connects to
 * VoiceService on 127.0.0.1:47781 and keeps reconnecting; nothing in the game waits for it.
 *
 * Privacy: the microphone is off until the player enables it (settings), and the service
 * closes the device when it is disabled. Speech recognition runs locally in the service.
 *
 * Settings: [/Script/NexoraCore.NexoraVoiceSubsystem] in DefaultGame.ini; command line
 * -NoNexoraVoice, -NexoraVoicePort=N, -NexoraMic=0|1, -NexoraVoiceAI=0|1.
 */
UCLASS(Config = Game)
class NEXORACORE_API UNexoraVoiceSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UPROPERTY(Config) bool bEnabled = true;
	UPROPERTY(Config) FString Host = TEXT("127.0.0.1");
	UPROPERTY(Config) int32 Port = 47781;
	/** Seconds a speech or reply request may take before the game gives up on it. */
	UPROPERTY(Config) float SpeechTimeoutSeconds = 4.f;
	UPROPERTY(Config) float ReplyTimeoutSeconds = 2.8f;

	// ----- Player settings (UNexoraUserSettings applies them; defaults are privacy-first)
	void SetMicrophoneEnabled(bool bOn);
	void SetPushToTalk(bool bOn);
	void SetInputDevice(const FString& Device);
	void SetVoiceEnabled(bool bOn);
	void SetAiDialogueEnabled(bool bOn);
	bool IsMicrophoneEnabled() const { return bMicEnabled; }
	bool IsPushToTalk() const { return bPushToTalk; }
	bool IsVoiceEnabled() const { return bVoiceEnabled; }
	bool IsAiDialogueEnabled() const { return bAiDialogueEnabled; }
	const FString& GetInputDevice() const { return InputDevice; }

	/** Push-to-talk key state. */
	void SetTalkKeyDown(bool bDown);
	void SetPersona(const FString& PersonaId);

	/** Typed input goes through the same pipeline as speech. */
	void SubmitTypedLine(const FString& Text);

	/** 0 when the request cannot be sent (no service, voice disabled). */
	int32 RequestSpeech(const FString& Text, const FString& Style);
	/** 0 when the request cannot be sent (no service, AI dialogue disabled or not ready). */
	int32 RequestReply(const FNexoraReplyRequest& Request);
	void Cancel(int32 RequestId);

	bool IsConnected() const { return Link.IsConnected(); }
	/** Model replies can be requested right now. */
	bool CanGenerateReplies() const;
	/** Speech synthesis can be requested right now. */
	bool CanSynthesize() const;
	FNexoraVoiceStatus GetStatus() const;

	FOnNexoraUtterance OnUtterance;
	FOnNexoraReply OnReply;
	FOnNexoraSpeech OnSpeech;
	/** Connection or capability change. */
	FSimpleMulticastDelegate OnStatusChanged;

	/** Processes the link now (normally every frame, also while paused). Exposed for tests. */
	void Pump(double Now);

private:
	bool TickVoice(float DeltaSeconds);
	void ApplyUserSettings();
	FDelegateHandle SettingsHandle;
	bool bMicFromCommandLine = false;
	bool bAiFromCommandLine = false;
	void SendHelloAndConfig();
	void SendConfig();
	void Handle(FVoiceLinkMessage& Msg, double Now);
	int32 NextId() { return ++LastRequestId; }

	FVoiceLinkClient Link;
	FTSTicker::FDelegateHandle TickHandle;
	bool bWasConnected = false;

	bool bMicEnabled = false;
	bool bPushToTalk = false;
	bool bVoiceEnabled = true;
	bool bAiDialogueEnabled = true;
	FString InputDevice;
	FString PersonaId = TEXT("Opponent01");

	int32 LastRequestId = 0;
	/** Pending request id -> deadline (FPlatformTime seconds) and kind. */
	struct FPending { double Deadline; bool bReply; };
	TMap<int32, FPending> Pending;

	FNexoraVoiceStatus Status;
};

namespace NexoraSpeechAudio
{
	/** A playable sound from 16-bit mono PCM (procedural wave, not saved). */
	NEXORACORE_API USoundWave* MakeSpeechWave(UObject* Outer, const TArray<uint8>& Pcm16, int32 SampleRate);
	/** Mouth-movement envelope 0..255 at Fps from 16-bit PCM (same method as the voice service). */
	NEXORACORE_API TArray<uint8> ComputeEnvelope(const TArray<uint8>& Pcm16, int32 SampleRate, int32 Fps = 30);
}
