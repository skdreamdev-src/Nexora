// Copyright Nexora project.
#include "Voice/NexoraVoiceSubsystem.h"

#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NexoraLog.h"
#include "Settings/NexoraUserSettings.h"
#include "Sound/SoundWaveProcedural.h"

void UNexoraVoiceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const TCHAR* Cmd = FCommandLine::Get();
	if (FParse::Param(Cmd, TEXT("NoNexoraVoice")))
	{
		bEnabled = false;
	}
	int32 CmdPort = 0;
	if (FParse::Value(Cmd, TEXT("NexoraVoicePort="), CmdPort) && CmdPort > 0 && CmdPort < 65536)
	{
		Port = CmdPort;
	}
	ApplyUserSettings();
	int32 Flag = 0;
	if (FParse::Value(Cmd, TEXT("NexoraMic="), Flag)) { bMicEnabled = Flag != 0; bMicFromCommandLine = true; }
	if (FParse::Value(Cmd, TEXT("NexoraVoiceAI="), Flag)) { bAiDialogueEnabled = Flag != 0; bAiFromCommandLine = true; }
	SettingsHandle = UNexoraUserSettings::OnChanged().AddUObject(this, &UNexoraVoiceSubsystem::ApplyUserSettings);
	Link.Configure(Host, Port);
	Link.SetEnabled(bEnabled);
	Status.bEnabled = bEnabled;
	Status.Endpoint = Link.GetEndpoint();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UNexoraVoiceSubsystem::TickVoice));
	UE_LOG(LogNexora, Log, TEXT("Voice link: %s (%s)"), bEnabled ? TEXT("enabled") : TEXT("disabled"), *Link.GetEndpoint());
}

void UNexoraVoiceSubsystem::ApplyUserSettings()
{
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	if (!S)
	{
		return;
	}
	if (!bMicFromCommandLine) SetMicrophoneEnabled(S->bMicrophoneEnabled);
	if (!bAiFromCommandLine) SetAiDialogueEnabled(S->bAiDialogue);
	SetPushToTalk(S->bPushToTalk);
	SetInputDevice(S->InputDevice);
	SetVoiceEnabled(S->bOpponentVoice);
}

void UNexoraVoiceSubsystem::Deinitialize()
{
	UNexoraUserSettings::OnChanged().Remove(SettingsHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Link.Disconnect(TEXT("shutting down"));
	Super::Deinitialize();
}

bool UNexoraVoiceSubsystem::TickVoice(float DeltaSeconds)
{
	Pump(FPlatformTime::Seconds());
	return true;
}

void UNexoraVoiceSubsystem::Pump(double Now)
{
	TArray<FVoiceLinkMessage> Messages;
	Link.Tick(Now, Messages);
	const bool bConnected = Link.IsConnected();
	if (bConnected != bWasConnected)
	{
		bWasConnected = bConnected;
		Status.bConnected = bConnected;
		if (bConnected)
		{
			SendHelloAndConfig();
		}
		else
		{
			Status.MicState.Reset();
			Status.Service.Reset();
			Status.Stt = Status.Tts = Status.Llm = FVoiceProviderInfo();
			// Everything in flight is lost: fail it now so callers fall back immediately.
			TArray<TPair<int32, FPending>> Lost = Pending.Array();
			Pending.Reset();
			for (const TPair<int32, FPending>& P : Lost)
			{
				if (P.Value.bReply) OnReply.Broadcast(P.Key, false, TEXT("voice service disconnected"), FString());
				else { FNexoraSpeechChunk C; C.Id = P.Key; C.Reason = TEXT("voice service disconnected"); OnSpeech.Broadcast(C); }
			}
		}
		OnStatusChanged.Broadcast();
	}
	for (FVoiceLinkMessage& Msg : Messages)
	{
		Handle(Msg, Now);
	}
	// Requests that took too long: the caller has already moved on (it falls back).
	TArray<int32> Expired;
	for (const TPair<int32, FPending>& P : Pending)
	{
		if (Now > P.Value.Deadline) Expired.Add(P.Key);
	}
	for (int32 Id : Expired)
	{
		const bool bReply = Pending.FindChecked(Id).bReply;
		Pending.Remove(Id);
		++Status.RequestsTimedOut;
		Cancel(Id);
		if (bReply) OnReply.Broadcast(Id, false, TEXT("timed out"), FString());
		else { FNexoraSpeechChunk C; C.Id = Id; C.Reason = TEXT("timed out"); OnSpeech.Broadcast(C); }
	}
	Status.LastError = Link.GetLastError();
	Status.Connections = Link.GetConnections();
	Status.Invalid = Link.GetInvalidMessages();
}

void UNexoraVoiceSubsystem::Handle(FVoiceLinkMessage& Msg, double Now)
{
	switch (Msg.Type)
	{
	case EVoiceMessageType::Hello:
		Status.Service = Msg.Text;
		Status.Stt = Msg.Stt;
		Status.Tts = Msg.Tts;
		Status.Llm = Msg.Llm;
		Status.Devices = Msg.Devices;
		UE_LOG(LogNexora, Log, TEXT("Voice service: %s; stt %s (%s), tts %s (%s), dialogue model %s (%s)"), *Msg.Text,
			*Msg.Stt.Provider, Msg.Stt.bReady ? TEXT("ready") : *Msg.Stt.Detail, *Msg.Tts.Provider, Msg.Tts.bReady ? TEXT("ready") : *Msg.Tts.Detail,
			*Msg.Llm.Provider, Msg.Llm.bReady ? TEXT("ready") : *Msg.Llm.Detail);
		OnStatusChanged.Broadcast();
		break;
	case EVoiceMessageType::Status:
		if (Msg.Mic != Status.MicState)
		{
			UE_LOG(LogNexora, Log, TEXT("Voice service: microphone %s%s%s"), *Msg.Mic, Msg.Text.IsEmpty() ? TEXT("") : TEXT(" - "), *Msg.Text);
		}
		Status.MicState = Msg.Mic;
		Status.MicDetail = Msg.Text;
		Status.MicLevel = Msg.Level;
		break;
	case EVoiceMessageType::Utterance:
	{
		if (!bMicEnabled)
		{
			break; // the microphone was switched off meanwhile: never act on it
		}
		++Status.Utterances;
		Status.LastHeard = Msg.Text;
		Status.LastHeardConfidence = Msg.Confidence;
		Status.LastHeardTime = Now;
		Status.LastSttMs = Msg.ProcessingMs;
		FNexoraUtterance U;
		U.Text = Msg.Text;
		U.Confidence = Msg.Confidence;
		U.RecognitionMs = Msg.ProcessingMs;
		UE_LOG(LogNexora, Log, TEXT("Voice: heard \"%s\" (confidence %.2f, recognised in %d ms)"), *Msg.Text, Msg.Confidence, Msg.ProcessingMs);
		OnUtterance.Broadcast(U);
		break;
	}
	case EVoiceMessageType::Speech:
	case EVoiceMessageType::SpeechError:
		if (FPending* P = Pending.Find(Msg.Id); P && !P->bReply)
		{
			FNexoraSpeechChunk C;
			C.Id = Msg.Id;
			if (Msg.Type == EVoiceMessageType::Speech)
			{
				C.Pcm = MoveTemp(Msg.Pcm);
				C.SampleRate = Msg.SampleRate;
				C.Part = Msg.Part;
				C.bFinal = Msg.bFinal;
				if (Msg.Part == 0)
				{
					Status.LastTtsMs = Msg.ProcessingMs; // time to the first audible sentence
				}
				if (Msg.bFinal)
				{
					++Status.SpeechReceived;
					Pending.Remove(Msg.Id);
				}
				else
				{
					P->Deadline = Now + SpeechTimeoutSeconds; // more sentences follow
				}
			}
			else
			{
				C.Reason = Msg.Text;
				Pending.Remove(Msg.Id);
			}
			OnSpeech.Broadcast(C);
		}
		break;
	case EVoiceMessageType::Reply:
	case EVoiceMessageType::ReplyError:
		if (const FPending* P = Pending.Find(Msg.Id); P && P->bReply)
		{
			Pending.Remove(Msg.Id);
			if (Msg.Type == EVoiceMessageType::Reply)
			{
				++Status.RepliesReceived;
				Status.LastLlmMs = Msg.ProcessingMs;
				OnReply.Broadcast(Msg.Id, true, Msg.Text, Msg.Action);
			}
			else
			{
				UE_LOG(LogNexora, Log, TEXT("Voice service: no model reply (%s)"), *Msg.Text);
				OnReply.Broadcast(Msg.Id, false, Msg.Text, FString());
			}
		}
		break;
	case EVoiceMessageType::Error:
		UE_LOG(LogNexora, Warning, TEXT("Voice service error: %s"), *Msg.Text);
		Status.LastError = Msg.Text;
		break;
	default:
		break;
	}
}

void UNexoraVoiceSubsystem::SendHelloAndConfig()
{
	TSharedRef<FJsonObject> Hello = MakeShared<FJsonObject>();
	Hello->SetStringField(TEXT("type"), TEXT("hello"));
	Hello->SetStringField(TEXT("client"), TEXT("Nexora"));
	Hello->SetStringField(TEXT("persona"), PersonaId);
	Link.Send(Hello);
	SendConfig();
}

void UNexoraVoiceSubsystem::SendConfig()
{
	TSharedRef<FJsonObject> Config = MakeShared<FJsonObject>();
	Config->SetStringField(TEXT("type"), TEXT("config"));
	Config->SetBoolField(TEXT("mic_enabled"), bMicEnabled);
	Config->SetBoolField(TEXT("push_to_talk"), bPushToTalk);
	Config->SetStringField(TEXT("input_device"), InputDevice.Left(128));
	Config->SetBoolField(TEXT("tts_enabled"), bVoiceEnabled);
	Config->SetBoolField(TEXT("llm_enabled"), bAiDialogueEnabled);
	Link.Send(Config);
}

void UNexoraVoiceSubsystem::SetMicrophoneEnabled(bool bOn) { if (bMicEnabled != bOn) { bMicEnabled = bOn; SendConfig(); OnStatusChanged.Broadcast(); } }
void UNexoraVoiceSubsystem::SetPushToTalk(bool bOn) { if (bPushToTalk != bOn) { bPushToTalk = bOn; SendConfig(); } }
void UNexoraVoiceSubsystem::SetInputDevice(const FString& Device) { if (InputDevice != Device) { InputDevice = Device; SendConfig(); } }
void UNexoraVoiceSubsystem::SetVoiceEnabled(bool bOn) { if (bVoiceEnabled != bOn) { bVoiceEnabled = bOn; SendConfig(); } }
void UNexoraVoiceSubsystem::SetAiDialogueEnabled(bool bOn) { if (bAiDialogueEnabled != bOn) { bAiDialogueEnabled = bOn; SendConfig(); } }

void UNexoraVoiceSubsystem::SetTalkKeyDown(bool bDown)
{
	TSharedRef<FJsonObject> Ptt = MakeShared<FJsonObject>();
	Ptt->SetStringField(TEXT("type"), TEXT("ptt"));
	Ptt->SetBoolField(TEXT("down"), bDown);
	Link.Send(Ptt);
}

void UNexoraVoiceSubsystem::SetPersona(const FString& InPersonaId)
{
	if (PersonaId != InPersonaId)
	{
		PersonaId = InPersonaId;
		if (Link.IsConnected())
		{
			SendHelloAndConfig();
		}
	}
}

void UNexoraVoiceSubsystem::SubmitTypedLine(const FString& Text)
{
	const FString Clean = Text.TrimStartAndEnd().Left(300);
	if (Clean.IsEmpty())
	{
		return;
	}
	FNexoraUtterance U;
	U.Text = Clean;
	U.Confidence = 1.f;
	U.bTyped = true;
	Status.LastHeard = Clean;
	Status.LastHeardConfidence = 1.f;
	Status.LastHeardTime = FPlatformTime::Seconds();
	UE_LOG(LogNexora, Log, TEXT("Voice: typed \"%s\""), *Clean);
	OnUtterance.Broadcast(U);
}

bool UNexoraVoiceSubsystem::CanSynthesize() const
{
	return Link.IsConnected() && bVoiceEnabled && Status.Tts.bReady;
}

bool UNexoraVoiceSubsystem::CanGenerateReplies() const
{
	return Link.IsConnected() && bAiDialogueEnabled && Status.Llm.bReady;
}

int32 UNexoraVoiceSubsystem::RequestSpeech(const FString& Text, const FString& Style)
{
	if (!CanSynthesize() || Text.IsEmpty())
	{
		return 0;
	}
	const int32 Id = NextId();
	TSharedRef<FJsonObject> Say = MakeShared<FJsonObject>();
	Say->SetStringField(TEXT("type"), TEXT("say"));
	Say->SetNumberField(TEXT("id"), Id);
	Say->SetStringField(TEXT("text"), Text.Left(300));
	Say->SetStringField(TEXT("style"), Style.Left(16));
	if (!Link.Send(Say))
	{
		return 0;
	}
	Pending.Add(Id, { FPlatformTime::Seconds() + SpeechTimeoutSeconds, false });
	return Id;
}

int32 UNexoraVoiceSubsystem::RequestReply(const FNexoraReplyRequest& R)
{
	if (!CanGenerateReplies() || R.Utterance.IsEmpty())
	{
		return 0;
	}
	const int32 Id = NextId();
	TSharedRef<FJsonObject> Gen = MakeShared<FJsonObject>();
	Gen->SetStringField(TEXT("type"), TEXT("generate"));
	Gen->SetNumberField(TEXT("id"), Id);
	Gen->SetStringField(TEXT("utterance"), R.Utterance.Left(300));
	Gen->SetStringField(TEXT("intent"), R.Intent.Left(24));
	Gen->SetObjectField(TEXT("context"), R.Context.IsValid() ? R.Context : MakeShared<FJsonObject>());
	TArray<TSharedPtr<FJsonValue>> Recent, Actions;
	for (int32 i = FMath::Max(0, R.RecentLines.Num() - 8); i < R.RecentLines.Num(); ++i)
	{
		Recent.Add(MakeShared<FJsonValueString>(R.RecentLines[i].Left(300)));
	}
	for (int32 i = 0; i < FMath::Min(8, R.Actions.Num()); ++i)
	{
		Actions.Add(MakeShared<FJsonValueString>(R.Actions[i].Left(24)));
	}
	Gen->SetArrayField(TEXT("recent_lines"), Recent);
	Gen->SetNumberField(TEXT("max_words"), FMath::Clamp(R.MaxWords, 3, 40));
	Gen->SetArrayField(TEXT("actions"), Actions);
	if (!Link.Send(Gen))
	{
		return 0;
	}
	Pending.Add(Id, { FPlatformTime::Seconds() + ReplyTimeoutSeconds, true });
	return Id;
}

void UNexoraVoiceSubsystem::Cancel(int32 RequestId)
{
	Pending.Remove(RequestId);
	TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
	C->SetStringField(TEXT("type"), TEXT("cancel"));
	C->SetNumberField(TEXT("id"), RequestId);
	Link.Send(C);
}

FNexoraVoiceStatus UNexoraVoiceSubsystem::GetStatus() const
{
	FNexoraVoiceStatus S = Status;
	S.bEnabled = bEnabled;
	S.bConnected = Link.IsConnected();
	S.Endpoint = Link.GetEndpoint();
	return S;
}

// ---------------------------------------------------------------- speech audio

namespace NexoraSpeechAudio
{
	USoundWave* MakeSpeechWave(UObject* Outer, const TArray<uint8>& Pcm16, int32 SampleRate)
	{
		if (Pcm16.Num() < 2 || SampleRate <= 0)
		{
			return nullptr;
		}
		USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(Outer);
		Wave->SetSampleRate(SampleRate);
		Wave->NumChannels = 1;
		// Indefinite: more sentences may be queued while it plays; the speaker stops it at the end.
		Wave->Duration = INDEFINITELY_LOOPING_DURATION;
		Wave->SoundGroup = SOUNDGROUP_Voice;
		Wave->bLooping = false;
		Wave->QueueAudio(Pcm16.GetData(), Pcm16.Num());
		return Wave;
	}

	TArray<uint8> ComputeEnvelope(const TArray<uint8>& Pcm16, int32 SampleRate, int32 Fps)
	{
		TArray<uint8> Out;
		const int32 Samples = Pcm16.Num() / 2;
		const int32 Block = FMath::Max(1, SampleRate / FMath::Max(1, Fps));
		if (Samples == 0)
		{
			return Out;
		}
		const int16* S = reinterpret_cast<const int16*>(Pcm16.GetData());
		TArray<float> Rms;
		for (int32 Start = 0; Start < Samples; Start += Block)
		{
			const int32 End = FMath::Min(Samples, Start + Block);
			double Sum = 0.0;
			for (int32 i = Start; i < End; ++i)
			{
				const double X = S[i] / 32768.0;
				Sum += X * X;
			}
			Rms.Add(static_cast<float>(FMath::Sqrt(Sum / Block)));
		}
		TArray<float> Sorted = Rms;
		Sorted.Sort();
		const float Ref = FMath::Max(1e-6f, Sorted[FMath::Clamp(FMath::FloorToInt(Sorted.Num() * 0.9f), 0, Sorted.Num() - 1)]);
		TArray<float> V;
		for (float R : Rms) V.Add(FMath::Pow(FMath::Clamp(R / Ref, 0.f, 1.f), 0.7f));
		for (int32 i = 0; i < V.Num(); ++i)
		{
			const float Prev = V[FMath::Max(0, i - 1)], Next = V[FMath::Min(V.Num() - 1, i + 1)];
			Out.Add(static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(0.25f * Prev + 0.5f * V[i] + 0.25f * Next, 0.f, 1.f) * 255.f)));
		}
		return Out;
	}
}
