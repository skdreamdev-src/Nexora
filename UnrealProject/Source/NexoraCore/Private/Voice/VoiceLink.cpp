// Copyright Nexora project.
#include "Voice/VoiceLink.h"

#include "Common/TcpSocketBuilder.h"
#include "IPAddress.h"
#include "Misc/Base64.h"
#include "NexoraLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

namespace
{
	struct FFieldError
	{
		FString Message;
	};

	bool GetString(const FJsonObject& O, const TCHAR* Key, int32 MinLen, int32 MaxLen, FString& Out, FString& Error)
	{
		const TSharedPtr<FJsonValue> V = O.TryGetField(Key);
		if (!V.IsValid() || V->Type != EJson::String)
		{
			Error = FString::Printf(TEXT("'%s' must be a string"), Key);
			return false;
		}
		Out = V->AsString();
		if (Out.Len() < MinLen || Out.Len() > MaxLen)
		{
			Error = FString::Printf(TEXT("'%s' length %d outside %d..%d"), Key, Out.Len(), MinLen, MaxLen);
			return false;
		}
		return true;
	}

	bool GetNumber(const FJsonObject& O, const TCHAR* Key, double Lo, double Hi, double& Out, FString& Error)
	{
		const TSharedPtr<FJsonValue> V = O.TryGetField(Key);
		if (!V.IsValid() || V->Type != EJson::Number)
		{
			Error = FString::Printf(TEXT("'%s' must be a number"), Key);
			return false;
		}
		Out = V->AsNumber();
		if (!FMath::IsFinite(Out) || Out < Lo || Out > Hi)
		{
			Error = FString::Printf(TEXT("'%s' out of range"), Key);
			return false;
		}
		return true;
	}

	bool GetInt(const FJsonObject& O, const TCHAR* Key, int64 Lo, int64 Hi, int32& Out, FString& Error)
	{
		double D = 0.0;
		if (!GetNumber(O, Key, static_cast<double>(Lo), static_cast<double>(Hi), D, Error))
		{
			return false;
		}
		if (FMath::Floor(D) != D)
		{
			Error = FString::Printf(TEXT("'%s' must be an integer"), Key);
			return false;
		}
		Out = static_cast<int32>(D);
		return true;
	}

	bool GetBool(const FJsonObject& O, const TCHAR* Key, bool& Out, FString& Error)
	{
		const TSharedPtr<FJsonValue> V = O.TryGetField(Key);
		if (!V.IsValid() || V->Type != EJson::Boolean)
		{
			Error = FString::Printf(TEXT("'%s' must be a boolean"), Key);
			return false;
		}
		Out = V->AsBool();
		return true;
	}

	bool GetProvider(const FJsonObject& O, const TCHAR* Key, FVoiceProviderInfo& Out, FString& Error)
	{
		const TSharedPtr<FJsonObject>* P = nullptr;
		if (!O.TryGetObjectField(Key, P) || !P || !P->IsValid())
		{
			Error = FString::Printf(TEXT("'%s' must be an object"), Key);
			return false;
		}
		return GetString(**P, TEXT("provider"), 0, 32, Out.Provider, Error) && GetBool(**P, TEXT("ready"), Out.bReady, Error)
			&& GetString(**P, TEXT("detail"), 0, 200, Out.Detail, Error);
	}

	EVoiceMessageType TypeOf(const FString& T)
	{
		if (T == TEXT("hello")) return EVoiceMessageType::Hello;
		if (T == TEXT("status")) return EVoiceMessageType::Status;
		if (T == TEXT("utterance")) return EVoiceMessageType::Utterance;
		if (T == TEXT("speech")) return EVoiceMessageType::Speech;
		if (T == TEXT("speech_error")) return EVoiceMessageType::SpeechError;
		if (T == TEXT("reply")) return EVoiceMessageType::Reply;
		if (T == TEXT("reply_error")) return EVoiceMessageType::ReplyError;
		if (T == TEXT("ping")) return EVoiceMessageType::Ping;
		if (T == TEXT("error")) return EVoiceMessageType::Error;
		return EVoiceMessageType::Unknown;
	}

	const int32 SampleRates[] = { 16000, 22050, 24000, 44100, 48000 };
	const TCHAR* MicStates[] = { TEXT("off"), TEXT("listening"), TEXT("hearing"), TEXT("processing"), TEXT("muted"), TEXT("unavailable") };
}

namespace NexoraVoiceLink
{
	const TCHAR* TypeName(EVoiceMessageType Type)
	{
		switch (Type)
		{
		case EVoiceMessageType::Hello: return TEXT("hello");
		case EVoiceMessageType::Status: return TEXT("status");
		case EVoiceMessageType::Utterance: return TEXT("utterance");
		case EVoiceMessageType::Speech: return TEXT("speech");
		case EVoiceMessageType::SpeechError: return TEXT("speech_error");
		case EVoiceMessageType::Reply: return TEXT("reply");
		case EVoiceMessageType::ReplyError: return TEXT("reply_error");
		case EVoiceMessageType::Ping: return TEXT("ping");
		case EVoiceMessageType::Error: return TEXT("error");
		default: return TEXT("unknown");
		}
	}

	bool ParseLine(const FString& Line, FVoiceLinkMessage& Out, FString& Error)
	{
		Out = FVoiceLinkMessage();
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Line);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Error = TEXT("invalid JSON");
			return false;
		}
		const FJsonObject& O = *Root;
		const TSharedPtr<FJsonValue> V = O.TryGetField(TEXT("v"));
		if (!V.IsValid() || V->Type != EJson::Number || V->AsNumber() != 1.0)
		{
			Error = TEXT("unsupported protocol version");
			return false;
		}
		FString TypeString;
		if (!GetString(O, TEXT("type"), 1, 32, TypeString, Error))
		{
			return false;
		}
		Out.Type = TypeOf(TypeString);
		double D = 0.0;
		switch (Out.Type)
		{
		case EVoiceMessageType::Hello:
		{
			if (!GetString(O, TEXT("service"), 0, 64, Out.Text, Error) || !GetProvider(O, TEXT("stt"), Out.Stt, Error)
				|| !GetProvider(O, TEXT("tts"), Out.Tts, Error) || !GetProvider(O, TEXT("llm"), Out.Llm, Error))
			{
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* Devices = nullptr;
			if (!O.TryGetArrayField(TEXT("devices"), Devices) || Devices->Num() > 32)
			{
				Error = TEXT("'devices' must be a list of at most 32 names");
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Dev : *Devices)
			{
				if (Dev->Type != EJson::String || Dev->AsString().Len() > 128)
				{
					Error = TEXT("bad device name");
					return false;
				}
				Out.Devices.Add(Dev->AsString());
			}
			return true;
		}
		case EVoiceMessageType::Status:
		{
			if (!GetString(O, TEXT("mic"), 1, 16, Out.Mic, Error) || !GetNumber(O, TEXT("level"), 0.0, 1.0, D, Error)
				|| !GetString(O, TEXT("detail"), 0, 200, Out.Text, Error))
			{
				return false;
			}
			bool bKnown = false;
			for (const TCHAR* S : MicStates) bKnown |= Out.Mic == S;
			if (!bKnown)
			{
				Error = TEXT("unknown mic state");
				return false;
			}
			Out.Level = static_cast<float>(D);
			return true;
		}
		case EVoiceMessageType::Utterance:
			if (!GetInt(O, TEXT("id"), 1, MAX_int32, Out.Id, Error) || !GetString(O, TEXT("text"), 1, 300, Out.Text, Error)
				|| !GetNumber(O, TEXT("confidence"), 0.0, 1.0, D, Error))
			{
				return false;
			}
			Out.Confidence = static_cast<float>(D);
			return GetInt(O, TEXT("duration_ms"), 0, MAX_int32, Out.DurationMs, Error) && GetInt(O, TEXT("stt_ms"), 0, MAX_int32, Out.ProcessingMs, Error);
		case EVoiceMessageType::Speech:
		{
			FString Format, Audio;
			if (!GetInt(O, TEXT("id"), 1, MAX_int32, Out.Id, Error) || !GetInt(O, TEXT("sample_rate"), 1, 192000, Out.SampleRate, Error)
				|| !GetString(O, TEXT("format"), 1, 16, Format, Error) || !GetString(O, TEXT("audio"), 0, MaxLineBytes, Audio, Error)
				|| !GetInt(O, TEXT("tts_ms"), 0, MAX_int32, Out.ProcessingMs, Error))
			{
				return false;
			}
			bool bRate = false;
			for (int32 R : SampleRates) bRate |= Out.SampleRate == R;
			if (!bRate || Format != TEXT("pcm_s16le"))
			{
				Error = TEXT("unsupported audio format");
				return false;
			}
			const int64 MaxBytes = static_cast<int64>(MaxSpeechSeconds * Out.SampleRate) * 2;
			if (static_cast<int64>(Audio.Len()) * 3 / 4 > MaxBytes + 4 || !FBase64::Decode(Audio, Out.Pcm) || Out.Pcm.Num() % 2 != 0)
			{
				Error = TEXT("speech audio too long or not valid base64 PCM");
				Out.Pcm.Reset();
				return false;
			}
			Out.DurationMs = static_cast<int32>(static_cast<int64>(Out.Pcm.Num() / 2) * 1000 / Out.SampleRate);
			if (O.HasField(TEXT("part")) && !GetInt(O, TEXT("part"), 0, 32, Out.Part, Error))
			{
				return false;
			}
			if (O.HasField(TEXT("final")) && !GetBool(O, TEXT("final"), Out.bFinal, Error))
			{
				return false;
			}
			return true;
		}
		case EVoiceMessageType::SpeechError:
		case EVoiceMessageType::ReplyError:
			return GetInt(O, TEXT("id"), 1, MAX_int32, Out.Id, Error) && GetString(O, TEXT("reason"), 0, 200, Out.Text, Error);
		case EVoiceMessageType::Reply:
			return GetInt(O, TEXT("id"), 1, MAX_int32, Out.Id, Error) && GetString(O, TEXT("text"), 1, 300, Out.Text, Error)
				&& GetString(O, TEXT("action"), 0, 24, Out.Action, Error) && GetString(O, TEXT("provider"), 0, 32, Out.Provider, Error)
				&& GetInt(O, TEXT("llm_ms"), 0, MAX_int32, Out.ProcessingMs, Error);
		case EVoiceMessageType::Error:
			return GetString(O, TEXT("reason"), 0, 200, Out.Text, Error);
		case EVoiceMessageType::Ping:
		case EVoiceMessageType::Unknown:
			return true; // unknown types are ignored by the caller (forward compatibility)
		}
		return true;
	}

	bool ParseLine(const char* Utf8, int32 Length, FVoiceLinkMessage& Out, FString& Error)
	{
		const FUTF8ToTCHAR Converted(Utf8, Length);
		return ParseLine(FString::ConstructFromPtrSize(Converted.Get(), Converted.Length()), Out, Error);
	}

	TArray<uint8> Encode(const TSharedRef<FJsonObject>& Message)
	{
		Message->SetNumberField(TEXT("v"), 1);
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Message, Writer);
		const FTCHARToUTF8 Utf8(*Text);
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		Bytes.Add('\n');
		return Bytes;
	}
}

// ---------------------------------------------------------------- client

FVoiceLinkClient::~FVoiceLinkClient()
{
	CloseSocket();
}

void FVoiceLinkClient::Configure(const FString& InHost, int32 InPort)
{
	if (InHost != Host || InPort != Port)
	{
		Host = InHost;
		Port = InPort;
		Disconnect(TEXT("endpoint changed"));
	}
}

void FVoiceLinkClient::SetEnabled(bool bInEnabled)
{
	bEnabled = bInEnabled;
	if (!bEnabled)
	{
		Disconnect(TEXT("disabled"));
	}
}

void FVoiceLinkClient::CloseSocket()
{
	if (Socket)
	{
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
		Socket = nullptr;
	}
	ReceiveBuffer.Reset();
	SendBuffer.Reset();
}

void FVoiceLinkClient::Disconnect(const FString& Why)
{
	if (State == EState::Connected)
	{
		UE_LOG(LogNexora, Log, TEXT("Voice link: disconnected (%s)"), *Why);
	}
	if (State != EState::Idle)
	{
		LastError = Why;
	}
	CloseSocket();
	State = EState::Idle;
}

void FVoiceLinkClient::Tick(double Now, TArray<FVoiceLinkMessage>& OutMessages)
{
	if (!bEnabled)
	{
		return;
	}
	switch (State)
	{
	case EState::Idle:
		if (Now >= NextAttempt)
		{
			StartConnect(Now);
		}
		break;
	case EState::Connecting:
		PumpConnecting(Now);
		break;
	case EState::Connected:
		PumpConnected(Now, OutMessages);
		break;
	}
}

void FVoiceLinkClient::StartConnect(double Now)
{
	NextAttempt = Now + RetrySeconds;
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FIPv4Address Ip;
	if (!Sockets || !FIPv4Address::Parse(Host, Ip) || !(Ip == FIPv4Address(127, 0, 0, 1)))
	{
		LastError = TEXT("voice link host must be 127.0.0.1");
		return;
	}
	Socket = Sockets->CreateSocket(NAME_Stream, TEXT("NexoraVoiceLink"), false);
	if (!Socket)
	{
		LastError = TEXT("cannot create socket");
		return;
	}
	Socket->SetNonBlocking(true);
	Socket->SetNoDelay(true);
	int32 Size = 0;
	Socket->SetReceiveBufferSize(1 << 20, Size);
	const TSharedRef<FInternetAddr> Addr = Sockets->CreateInternetAddr();
	Addr->SetIp(Ip.Value);
	Addr->SetPort(Port);
	if (!Socket->Connect(*Addr))
	{
		const ESocketErrors Err = Sockets->GetLastErrorCode();
		if (Err != SE_EWOULDBLOCK && Err != SE_EINPROGRESS)
		{
			LastError = FString::Printf(TEXT("connect failed (%s)"), Sockets->GetSocketError(Err));
			CloseSocket();
			return;
		}
	}
	State = EState::Connecting;
	ConnectStarted = Now;
}

void FVoiceLinkClient::PumpConnecting(double Now)
{
	const ESocketConnectionState S = Socket ? Socket->GetConnectionState() : SCS_ConnectionError;
	if (S == SCS_Connected)
	{
		State = EState::Connected;
		LastReceive = LastSend = Now;
		++Connections;
		LastError.Reset();
		UE_LOG(LogNexora, Log, TEXT("Voice link: connected to %s"), *GetEndpoint());
	}
	else if (S == SCS_ConnectionError || Now - ConnectStarted > 1.5)
	{
		LastError = TEXT("voice service not running");
		CloseSocket();
		State = EState::Idle;
	}
}

bool FVoiceLinkClient::Send(const TSharedRef<FJsonObject>& Message)
{
	if (State != EState::Connected)
	{
		return false;
	}
	SendBuffer.Append(NexoraVoiceLink::Encode(Message));
	return true;
}

void FVoiceLinkClient::PumpConnected(double Now, TArray<FVoiceLinkMessage>& OutMessages)
{
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	// Keep-alive: ping when nothing was sent for a while.
	if (Now - LastSend >= NexoraVoiceLink::PingIntervalSeconds && SendBuffer.Num() == 0)
	{
		TSharedRef<FJsonObject> Ping = MakeShared<FJsonObject>();
		Ping->SetStringField(TEXT("type"), TEXT("ping"));
		SendBuffer.Append(NexoraVoiceLink::Encode(Ping));
	}
	// Write as much as the socket takes.
	while (SendBuffer.Num() > 0)
	{
		int32 Sent = 0;
		if (!Socket->Send(SendBuffer.GetData(), SendBuffer.Num(), Sent))
		{
			if (Sockets->GetLastErrorCode() == SE_EWOULDBLOCK)
			{
				break;
			}
			Disconnect(TEXT("send failed"));
			NextAttempt = Now + RetrySeconds;
			return;
		}
		if (Sent <= 0)
		{
			break;
		}
		SendBuffer.RemoveAt(0, Sent, EAllowShrinking::No);
		LastSend = Now;
	}
	// Read everything available (bounded per frame).
	uint8 Chunk[65536];
	int32 TotalRead = 0;
	while (TotalRead < 8 * 1024 * 1024)
	{
		int32 Read = 0;
		if (!Socket->Recv(Chunk, sizeof(Chunk), Read))
		{
			Disconnect(TEXT("service closed the connection"));
			NextAttempt = Now + RetrySeconds;
			return;
		}
		if (Read <= 0)
		{
			break;
		}
		TotalRead += Read;
		LastReceive = Now;
		ReceiveBuffer.Append(Chunk, Read);
	}
	// Split complete lines.
	int32 Start = 0;
	for (int32 i = 0; i < ReceiveBuffer.Num(); ++i)
	{
		if (ReceiveBuffer[i] != '\n')
		{
			continue;
		}
		const int32 Len = i - Start;
		if (Len > 0)
		{
			FVoiceLinkMessage Msg;
			FString Error;
			if (NexoraVoiceLink::ParseLine(reinterpret_cast<const char*>(ReceiveBuffer.GetData() + Start), Len, Msg, Error))
			{
				++Received;
				if (Msg.Type != EVoiceMessageType::Unknown && Msg.Type != EVoiceMessageType::Ping)
				{
					OutMessages.Add(MoveTemp(Msg));
				}
			}
			else
			{
				++Invalid;
				UE_LOG(LogNexora, Warning, TEXT("Voice link: dropped an invalid message (%s)"), *Error);
			}
		}
		Start = i + 1;
	}
	if (Start > 0)
	{
		ReceiveBuffer.RemoveAt(0, Start, EAllowShrinking::No);
	}
	if (ReceiveBuffer.Num() > NexoraVoiceLink::MaxLineBytes)
	{
		Disconnect(TEXT("message larger than the protocol limit"));
		NextAttempt = Now + RetrySeconds;
		return;
	}
	if (Now - LastReceive > NexoraVoiceLink::PeerTimeoutSeconds)
	{
		Disconnect(TEXT("service stopped answering"));
		NextAttempt = Now + RetrySeconds;
	}
}
