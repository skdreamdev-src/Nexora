// Copyright Nexora project.
#include "Tracking/TrackingProtocol.h"

#include <clocale>
#include <cmath>
#include <cstdlib>

namespace NexoraTracking
{
namespace
{
	constexpr double MaxIntegerExclusive = 9007199254740992.0; // 2^53
	constexpr int32 MaxNesting = 512;                         // > anything that fits in 1024 bytes

	/** Strings are only compared with ASCII names, so every non-ASCII code point (and NUL)
	    becomes U+FFFD: it can never equal a valid key or value, and lengths stay per code point. */
	constexpr TCHAR Replacement = TCHAR(0xFFFD);

	enum class EKind : uint8 { Null, Bool, Number, String, Composite };

	struct FValue
	{
		EKind Kind = EKind::Null;
		bool Bool = false;
		double Number = 0.0;
		FString String;
	};

	/** Strict UTF-8 (rejects overlong forms, surrogates, code points above U+10FFFF, truncation). */
	bool IsValidUtf8(const uint8* Data, int32 Size)
	{
		int32 I = 0;
		while (I < Size)
		{
			const uint8 C = Data[I];
			if (C < 0x80) { ++I; continue; }
			int32 Len = 0;
			uint32 Min = 0, Cp = 0;
			if (C >= 0xC2 && C <= 0xDF) { Len = 2; Min = 0x80; Cp = C & 0x1F; }
			else if (C >= 0xE0 && C <= 0xEF) { Len = 3; Min = 0x800; Cp = C & 0x0F; }
			else if (C >= 0xF0 && C <= 0xF4) { Len = 4; Min = 0x10000; Cp = C & 0x07; }
			else { return false; }
			if (I + Len > Size) { return false; }
			for (int32 K = 1; K < Len; ++K)
			{
				const uint8 Cont = Data[I + K];
				if ((Cont & 0xC0) != 0x80) { return false; }
				Cp = (Cp << 6) | (Cont & 0x3F);
			}
			if (Cp < Min || Cp > 0x10FFFF || (Cp >= 0xD800 && Cp <= 0xDFFF)) { return false; }
			I += Len;
		}
		return true;
	}

	class FStrictJsonReader
	{
	public:
		FStrictJsonReader(const uint8* InData, int32 InSize) : Data(InData), Size(InSize) {}

		/** Parses the whole payload as one JSON object; top-level members go to Out. */
		bool ReadTopLevelObject(TMap<FString, FValue>& Out, FString& OutError)
		{
			SkipWhitespace();
			if (Pos >= Size) { OutError = TEXT("invalid JSON: empty datagram"); return false; }
			if (Data[Pos] != '{')
			{
				// Report invalid JSON as such; valid JSON that is not an object as "not an object".
				FValue Ignored;
				if (!ReadValue(&Ignored))
				{
					OutError = Error;
				}
				else
				{
					OutError = AtEnd() ? TEXT("datagram is not a JSON object") : TEXT("invalid JSON: extra data after the value");
				}
				return false;
			}
			if (!ReadObject(&Out)) { OutError = Error; return false; }
			if (!AtEnd()) { OutError = TEXT("invalid JSON: extra data after the object"); return false; }
			return true;
		}

	private:
		const uint8* Data;
		int32 Size;
		int32 Pos = 0;
		int32 Depth = 0;
		FString Error;

		bool Fail(const TCHAR* Why)
		{
			if (Error.IsEmpty())
			{
				Error = FString::Printf(TEXT("invalid JSON: %s at byte %d"), Why, Pos);
			}
			return false;
		}

		void SkipWhitespace()
		{
			while (Pos < Size && (Data[Pos] == ' ' || Data[Pos] == '\t' || Data[Pos] == '\n' || Data[Pos] == '\r'))
			{
				++Pos;
			}
		}

		bool AtEnd()
		{
			SkipWhitespace();
			return Pos == Size;
		}

		bool ReadValue(FValue* Out)
		{
			SkipWhitespace();
			if (Pos >= Size) { return Fail(TEXT("unexpected end")); }
			const uint8 C = Data[Pos];
			switch (C)
			{
			case '{':
				if (Out) { Out->Kind = EKind::Composite; }
				return ReadObject(nullptr);
			case '[':
				if (Out) { Out->Kind = EKind::Composite; }
				return ReadArray();
			case '"':
				if (Out) { Out->Kind = EKind::String; }
				return ReadString(Out ? &Out->String : nullptr);
			case 't':
				if (Out) { Out->Kind = EKind::Bool; Out->Bool = true; }
				return ReadLiteral("true");
			case 'f':
				if (Out) { Out->Kind = EKind::Bool; Out->Bool = false; }
				return ReadLiteral("false");
			case 'n':
				if (Out) { Out->Kind = EKind::Null; }
				return ReadLiteral("null");
			default:
				if (C == '-' || (C >= '0' && C <= '9'))
				{
					double Number = 0.0;
					if (!ReadNumber(Number)) { return false; }
					if (Out) { Out->Kind = EKind::Number; Out->Number = Number; }
					return true;
				}
				return Fail(TEXT("unexpected character"));
			}
		}

		bool Enter()
		{
			return ++Depth <= MaxNesting || Fail(TEXT("nesting too deep"));
		}

		bool ReadObject(TMap<FString, FValue>* Out)
		{
			if (!Enter()) { return false; }
			++Pos; // '{'
			SkipWhitespace();
			if (Pos < Size && Data[Pos] == '}') { ++Pos; --Depth; return true; }
			for (;;)
			{
				SkipWhitespace();
				if (Pos >= Size || Data[Pos] != '"') { return Fail(TEXT("expected a string key")); }
				FString Key;
				if (!ReadString(Out ? &Key : nullptr)) { return false; }
				SkipWhitespace();
				if (Pos >= Size || Data[Pos] != ':') { return Fail(TEXT("expected ':'")); }
				++Pos;
				if (Out)
				{
					FValue Value;
					if (!ReadValue(&Value)) { return false; }
					Out->Add(MoveTemp(Key), MoveTemp(Value)); // duplicate keys: last one wins
				}
				else if (!ReadValue(nullptr))
				{
					return false;
				}
				SkipWhitespace();
				if (Pos < Size && Data[Pos] == ',') { ++Pos; continue; }
				if (Pos < Size && Data[Pos] == '}') { ++Pos; --Depth; return true; }
				return Fail(TEXT("expected ',' or '}'"));
			}
		}

		bool ReadArray()
		{
			if (!Enter()) { return false; }
			++Pos; // '['
			SkipWhitespace();
			if (Pos < Size && Data[Pos] == ']') { ++Pos; --Depth; return true; }
			for (;;)
			{
				if (!ReadValue(nullptr)) { return false; }
				SkipWhitespace();
				if (Pos < Size && Data[Pos] == ',') { ++Pos; continue; }
				if (Pos < Size && Data[Pos] == ']') { ++Pos; --Depth; return true; }
				return Fail(TEXT("expected ',' or ']'"));
			}
		}

		static int32 HexDigit(uint8 C)
		{
			if (C >= '0' && C <= '9') { return C - '0'; }
			if (C >= 'a' && C <= 'f') { return C - 'a' + 10; }
			if (C >= 'A' && C <= 'F') { return C - 'A' + 10; }
			return -1;
		}

		bool ReadString(FString* Out)
		{
			++Pos; // opening quote
			while (Pos < Size)
			{
				const uint8 C = Data[Pos];
				if (C == '"') { ++Pos; return true; }
				if (C < 0x20) { return Fail(TEXT("control character in string")); }
				if (C == '\\')
				{
					if (Pos + 1 >= Size) { return Fail(TEXT("unterminated escape")); }
					const uint8 E = Data[Pos + 1];
					TCHAR Ch = 0;
					switch (E)
					{
					case '"': Ch = '"'; break;
					case '\\': Ch = '\\'; break;
					case '/': Ch = '/'; break;
					case 'b': Ch = '\b'; break;
					case 'f': Ch = '\f'; break;
					case 'n': Ch = '\n'; break;
					case 'r': Ch = '\r'; break;
					case 't': Ch = '\t'; break;
					case 'u':
					{
						if (Pos + 6 > Size) { return Fail(TEXT("short \\u escape")); }
						uint32 Code = 0;
						for (int32 K = 2; K < 6; ++K)
						{
							const int32 D = HexDigit(Data[Pos + K]);
							if (D < 0) { return Fail(TEXT("bad \\u escape")); }
							Code = (Code << 4) | static_cast<uint32>(D);
						}
						Ch = (Code == 0 || Code >= 0x80) ? Replacement : static_cast<TCHAR>(Code);
						Pos += 4;
						break;
					}
					default:
						return Fail(TEXT("invalid escape"));
					}
					if (Out) { Out->AppendChar(Ch); }
					Pos += 2;
					continue;
				}
				if (C >= 0x80)
				{
					// Already validated as UTF-8: skip the whole sequence.
					const int32 Len = C >= 0xF0 ? 4 : C >= 0xE0 ? 3 : 2;
					if (Out) { Out->AppendChar(Replacement); }
					Pos += Len;
					continue;
				}
				if (Out) { Out->AppendChar(static_cast<TCHAR>(C)); }
				++Pos;
			}
			return Fail(TEXT("unterminated string"));
		}

		bool ReadDigits()
		{
			const int32 Start = Pos;
			while (Pos < Size && Data[Pos] >= '0' && Data[Pos] <= '9') { ++Pos; }
			return Pos > Start;
		}

		/** Grammar: -?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)? */
		bool ReadNumber(double& Out)
		{
			const int32 Start = Pos;
			if (Data[Pos] == '-') { ++Pos; }
			if (Pos >= Size) { return Fail(TEXT("bad number")); }
			if (Data[Pos] == '0') { ++Pos; }
			else if (!ReadDigits()) { return Fail(TEXT("bad number")); }
			if (Pos < Size && Data[Pos] == '.')
			{
				++Pos;
				if (!ReadDigits()) { return Fail(TEXT("bad number fraction")); }
			}
			if (Pos < Size && (Data[Pos] == 'e' || Data[Pos] == 'E'))
			{
				++Pos;
				if (Pos < Size && (Data[Pos] == '+' || Data[Pos] == '-')) { ++Pos; }
				if (!ReadDigits()) { return Fail(TEXT("bad number exponent")); }
			}
			char Buffer[MaxDatagramBytes + 1];
			const int32 Len = Pos - Start; // <= payload size <= 1024 after the size check
			FMemory::Memcpy(Buffer, Data + Start, Len);
			Buffer[Len] = '\0';
			// strtod reads the C locale's decimal point. The token was validated above, so
			// mapping '.' to the current one makes the result locale independent.
			const char Point = std::localeconv()->decimal_point[0];
			if (Point != '.' && Point != '\0')
			{
				for (int32 I = 0; I < Len; ++I)
				{
					if (Buffer[I] == '.') { Buffer[I] = Point; }
				}
			}
			Out = std::strtod(Buffer, nullptr); // correctly rounded; overflow gives +-inf
			return true;
		}

		bool ReadLiteral(const char* Word)
		{
			const int32 Len = static_cast<int32>(FCStringAnsi::Strlen(Word));
			if (Pos + Len > Size || FMemory::Memcmp(Data + Pos, Word, Len) != 0)
			{
				return Fail(TEXT("invalid literal"));
			}
			Pos += Len;
			return true;
		}
	};

	bool IsIntegral(double V)
	{
		return std::isfinite(V) && std::floor(V) == V;
	}

	bool IsValidSessionId(const FString& S)
	{
		if (S.Len() < 8 || S.Len() > 32)
		{
			return false;
		}
		for (const TCHAR C : S)
		{
			const bool bOk = (C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_' || C == '-';
			if (!bOk)
			{
				return false;
			}
		}
		return true;
	}

	struct FEventName { const TCHAR* Name; ETrackingEventType Type; };
	const FEventName EventNames[] = {
		{ TEXT("LEFT_PUNCH"), ETrackingEventType::LeftPunch },
		{ TEXT("RIGHT_PUNCH"), ETrackingEventType::RightPunch },
		{ TEXT("GUARD_ON"), ETrackingEventType::GuardOn },
		{ TEXT("GUARD_OFF"), ETrackingEventType::GuardOff },
		{ TEXT("DODGE_LEFT"), ETrackingEventType::DodgeLeft },
		{ TEXT("DODGE_RIGHT"), ETrackingEventType::DodgeRight },
		{ TEXT("CALIBRATED"), ETrackingEventType::Calibrated },
		{ TEXT("TRACKING_LOST"), ETrackingEventType::TrackingLost },
		{ TEXT("TRACKING_RESTORED"), ETrackingEventType::TrackingRestored },
		{ TEXT("HEARTBEAT"), ETrackingEventType::Heartbeat },
	};

	const TCHAR* const RequiredFields[] = {
		TEXT("schema_version"), TEXT("event"), TEXT("confidence"), TEXT("timestamp_ms"),
		TEXT("seq"), TEXT("session_id"), TEXT("source"),
	};
	const TCHAR* const StateFields[] = { TEXT("guard_active"), TEXT("tracking_ok"), TEXT("calibrated") };

	bool ValidateFields(const TMap<FString, FValue>& F, FTrackingMessage& Out, FString& OutError)
	{
		// Presence first (as the reference does): required fields, plus state fields on HEARTBEAT.
		TArray<FString> Missing;
		for (const TCHAR* Name : RequiredFields)
		{
			if (!F.Contains(Name)) { Missing.Add(Name); }
		}
		const FValue* EventValue = F.Find(TEXT("event"));
		const bool bHeartbeat = EventValue && EventValue->Kind == EKind::String && EventValue->String == TEXT("HEARTBEAT");
		if (bHeartbeat)
		{
			for (const TCHAR* Name : StateFields)
			{
				if (!F.Contains(Name)) { Missing.Add(Name); }
			}
		}
		if (Missing.Num() > 0)
		{
			OutError = FString::Printf(TEXT("missing required field(s): %s"), *FString::Join(Missing, TEXT(", ")));
			return false;
		}

		auto Integer = [&F](const TCHAR* Name, double Min, double MaxExclusive, double& V)
		{
			const FValue& Value = F[Name];
			V = Value.Number;
			return Value.Kind == EKind::Number && IsIntegral(V) && V >= Min && V < MaxExclusive;
		};
		double V = 0.0;

		if (!Integer(TEXT("schema_version"), SchemaVersion, SchemaVersion + 1, V))
		{
			OutError = TEXT("schema_version must be the integer 1");
			return false;
		}

		bool bKnownEvent = false;
		if (EventValue->Kind == EKind::String)
		{
			for (const FEventName& E : EventNames)
			{
				if (EventValue->String.Equals(E.Name, ESearchCase::CaseSensitive))
				{
					Out.Event = E.Type;
					bKnownEvent = true;
					break;
				}
			}
		}
		if (!bKnownEvent)
		{
			OutError = FString::Printf(TEXT("unknown event '%s'"), EventValue->Kind == EKind::String ? *EventValue->String.Left(40) : TEXT("<not a string>"));
			return false;
		}

		const FValue& Confidence = F[TEXT("confidence")];
		if (Confidence.Kind != EKind::Number || !std::isfinite(Confidence.Number) || Confidence.Number < 0.0 || Confidence.Number > 1.0)
		{
			OutError = TEXT("confidence must be a number in [0, 1]");
			return false;
		}
		Out.Confidence = static_cast<float>(Confidence.Number);

		if (!Integer(TEXT("timestamp_ms"), 0.0, MaxIntegerExclusive, V))
		{
			OutError = TEXT("timestamp_ms must be an integer in [0, 2^53)");
			return false;
		}
		Out.TimestampMs = static_cast<int64>(V);

		if (!Integer(TEXT("seq"), 0.0, MaxIntegerExclusive, V))
		{
			OutError = TEXT("seq must be an integer in [0, 2^53)");
			return false;
		}
		Out.Seq = static_cast<int64>(V);

		const FValue& Session = F[TEXT("session_id")];
		if (Session.Kind != EKind::String || !IsValidSessionId(Session.String))
		{
			OutError = TEXT("session_id must be 8-32 characters of [A-Za-z0-9_-]");
			return false;
		}
		Out.SessionId = Session.String;

		const FValue& Source = F[TEXT("source")];
		if (Source.Kind == EKind::String && Source.String.Equals(TEXT("webcam"), ESearchCase::CaseSensitive)) { Out.Source = ETrackingSource::Webcam; }
		else if (Source.Kind == EKind::String && Source.String.Equals(TEXT("keyboard"), ESearchCase::CaseSensitive)) { Out.Source = ETrackingSource::Keyboard; }
		else if (Source.Kind == EKind::String && Source.String.Equals(TEXT("synthetic"), ESearchCase::CaseSensitive)) { Out.Source = ETrackingSource::Synthetic; }
		else
		{
			OutError = TEXT("source must be webcam, keyboard or synthetic");
			return false;
		}

		Out.CaptureLatencyMs = -1;
		if (F.Contains(TEXT("capture_latency_ms")))
		{
			if (!Integer(TEXT("capture_latency_ms"), 0.0, MaxCaptureLatencyMs + 1.0, V))
			{
				OutError = TEXT("capture_latency_ms must be an integer in [0, 5000]");
				return false;
			}
			Out.CaptureLatencyMs = static_cast<int32>(V);
		}

		Out.bGuardActive = Out.bTrackingOk = Out.bCalibrated = false;
		if (bHeartbeat)
		{
			bool* Targets[] = { &Out.bGuardActive, &Out.bTrackingOk, &Out.bCalibrated };
			for (int32 I = 0; I < UE_ARRAY_COUNT(StateFields); ++I)
			{
				const FValue& State = F[StateFields[I]];
				if (State.Kind != EKind::Bool)
				{
					OutError = FString::Printf(TEXT("%s must be true or false"), StateFields[I]);
					return false;
				}
				*Targets[I] = State.Bool;
			}
		}
		return true;
	}
}

bool ParseDatagram(TConstArrayView<uint8> Payload, FTrackingMessage& OutMessage, FString& OutError)
{
	const int32 Size = Payload.Num();
	if (Size > MaxDatagramBytes)
	{
		OutError = FString::Printf(TEXT("datagram is %d bytes (> %d)"), Size, MaxDatagramBytes);
		return false;
	}
	const uint8* Data = Payload.GetData();
	if (!IsValidUtf8(Data, Size))
	{
		OutError = TEXT("not valid UTF-8");
		return false;
	}
	if (Size >= 3 && Data[0] == 0xEF && Data[1] == 0xBB && Data[2] == 0xBF)
	{
		OutError = TEXT("UTF-8 BOM is not allowed");
		return false;
	}
	TMap<FString, FValue> Fields;
	FStrictJsonReader Reader(Data, Size);
	if (!Reader.ReadTopLevelObject(Fields, OutError))
	{
		return false;
	}
	return ValidateFields(Fields, OutMessage, OutError);
}

bool IsActionEvent(ETrackingEventType Event)
{
	switch (Event)
	{
	case ETrackingEventType::LeftPunch:
	case ETrackingEventType::RightPunch:
	case ETrackingEventType::GuardOn:
	case ETrackingEventType::DodgeLeft:
	case ETrackingEventType::DodgeRight:
		return true;
	default:
		return false;
	}
}

const TCHAR* EventName(ETrackingEventType Event)
{
	for (const FEventName& E : EventNames)
	{
		if (E.Type == Event)
		{
			return E.Name;
		}
	}
	return TEXT("?");
}

const TCHAR* SourceName(ETrackingSource Source)
{
	switch (Source)
	{
	case ETrackingSource::Webcam: return TEXT("webcam");
	case ETrackingSource::Keyboard: return TEXT("keyboard");
	case ETrackingSource::Synthetic: return TEXT("synthetic");
	}
	return TEXT("?");
}

} // namespace NexoraTracking
