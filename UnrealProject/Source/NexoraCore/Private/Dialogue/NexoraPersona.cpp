// Copyright Nexora project.
#include "Dialogue/NexoraPersona.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	bool IsValidId(const FString& S)
	{
		if (S.IsEmpty() || S.Len() > 64)
		{
			return false;
		}
		for (TCHAR C : S)
		{
			if (!FChar::IsAlnum(C) && C != TEXT('_'))
			{
				return false;
			}
		}
		return true;
	}

	TSharedPtr<FJsonObject> ParseObject(const FString& Json, FString& Error)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Error = FString::Printf(TEXT("invalid JSON: %s"), *Reader->GetErrorMessage());
			return nullptr;
		}
		return Root;
	}

	float ClampTrait(double V, float Lo, float Hi) { return FMath::Clamp(static_cast<float>(V), Lo, Hi); }
}

const FNexoraPersonaLine* FNexoraPersona::FindLine(const FString& LineId) const
{
	return Lines.FindByPredicate([&LineId](const FNexoraPersonaLine& L) { return L.Id == LineId; });
}

bool FNexoraPersona::Parse(const FString& Json, FNexoraPersona& Out, FString& Error)
{
	const TSharedPtr<FJsonObject> Root = ParseObject(Json, Error);
	if (!Root)
	{
		return false;
	}
	Out = FNexoraPersona();
	if (!Root->TryGetStringField(TEXT("id"), Out.Id) || !IsValidId(Out.Id) || !Root->TryGetStringField(TEXT("name"), Out.Name))
	{
		Error = TEXT("persona needs a valid 'id' and a 'name'");
		return false;
	}
	Root->TryGetStringField(TEXT("nickname"), Out.Nickname);
	const TArray<TSharedPtr<FJsonValue>>* Taboo = nullptr;
	if (Root->TryGetArrayField(TEXT("taboo"), Taboo))
	{
		for (const TSharedPtr<FJsonValue>& V : *Taboo)
		{
			Out.Taboo.Add(V->AsString().ToLower());
		}
	}
	const TSharedPtr<FJsonObject>* Personality = nullptr;
	if (Root->TryGetObjectField(TEXT("personality"), Personality))
	{
		FNexoraPersonaTemperament& T = Out.Temperament;
		const TSharedPtr<FJsonObject>* Base = nullptr;
		if ((*Personality)->TryGetObjectField(TEXT("baseline"), Base))
		{
			double V = 0.0;
			if ((*Base)->TryGetNumberField(TEXT("anger"), V)) T.Anger = ClampTrait(V, 0.f, 100.f);
			if ((*Base)->TryGetNumberField(TEXT("confidence"), V)) T.Confidence = ClampTrait(V, 0.f, 100.f);
			if ((*Base)->TryGetNumberField(TEXT("focus"), V)) T.Focus = ClampTrait(V, 0.f, 100.f);
			if ((*Base)->TryGetNumberField(TEXT("respect"), V)) T.Respect = ClampTrait(V, 0.f, 100.f);
		}
		double V = 0.0;
		if ((*Personality)->TryGetNumberField(TEXT("decay_per_second"), V)) T.DecayPerSecond = ClampTrait(V, 0.f, 10.f);
		if ((*Personality)->TryGetNumberField(TEXT("temper"), V)) T.Temper = ClampTrait(V, 0.5f, 1.5f);
		if ((*Personality)->TryGetNumberField(TEXT("pride"), V)) T.Pride = ClampTrait(V, 0.5f, 1.5f);
	}
	const TArray<TSharedPtr<FJsonValue>>* Lines = nullptr;
	if (!Root->TryGetArrayField(TEXT("lines"), Lines))
	{
		Error = TEXT("persona has no 'lines'");
		return false;
	}
	TSet<FString> Seen;
	for (const TSharedPtr<FJsonValue>& V : *Lines)
	{
		const TSharedPtr<FJsonObject> L = V->AsObject();
		FNexoraPersonaLine Line;
		if (!L || !L->TryGetStringField(TEXT("id"), Line.Id) || !L->TryGetStringField(TEXT("trigger"), Line.Trigger)
			|| !L->TryGetStringField(TEXT("text"), Line.Text) || !IsValidId(Line.Id) || Seen.Contains(Line.Id)
			|| Line.Text.IsEmpty() || Line.Text.Len() > 200)
		{
			Error = FString::Printf(TEXT("malformed or duplicate line '%s'"), *Line.Id);
			return false;
		}
		L->TryGetStringField(TEXT("when"), Line.When);
		const TArray<TSharedPtr<FJsonValue>>* Moods = nullptr;
		if (L->TryGetArrayField(TEXT("mood"), Moods))
		{
			for (const TSharedPtr<FJsonValue>& M : *Moods)
			{
				Line.Moods.Add(M->AsString().ToLower());
			}
		}
		Seen.Add(Line.Id);
		Out.Lines.Add(MoveTemp(Line));
	}
	return true;
}

bool FNexoraPersona::ParseVoiceManifest(const FString& Json, FString& Error)
{
	const TSharedPtr<FJsonObject> Root = ParseObject(Json, Error);
	if (!Root)
	{
		return false;
	}
	FString ManifestPersona;
	if (!Root->TryGetStringField(TEXT("persona"), ManifestPersona) || ManifestPersona != Id)
	{
		Error = TEXT("voice manifest belongs to another persona");
		return false;
	}
	int32 Fps = 30;
	Root->TryGetNumberField(TEXT("envelope_fps"), Fps);
	EnvelopeFps = FMath::Clamp(Fps, 1, 120);
	const TSharedPtr<FJsonObject>* LinesObj = nullptr;
	if (!Root->TryGetObjectField(TEXT("lines"), LinesObj))
	{
		Error = TEXT("voice manifest has no 'lines'");
		return false;
	}
	for (const auto& Pair : (*LinesObj)->Values)
	{
		const FString LineId(Pair.Key);
		const TSharedPtr<FJsonObject> L = Pair.Value->AsObject();
		if (!L || !FindLine(LineId))
		{
			continue; // a take for a line that no longer exists: ignore
		}
		FNexoraVoiceTake Take;
		L->TryGetNumberField(TEXT("duration_ms"), Take.DurationMs);
		L->TryGetStringField(TEXT("style"), Take.Style);
		FString Hex;
		if (L->TryGetStringField(TEXT("envelope"), Hex) && Hex.Len() % 2 == 0)
		{
			Take.Envelope.SetNumUninitialized(Hex.Len() / 2);
			HexToBytes(Hex, Take.Envelope.GetData());
		}
		Takes.Add(LineId, MoveTemp(Take));
	}
	return true;
}

FString FNexoraPersona::PersonaDirectory()
{
	return FPaths::Combine(FPaths::ProjectDir(), TEXT("Data"), TEXT("Personas"));
}

bool FNexoraPersona::Load(const FString& PersonaId, FNexoraPersona& Out, FString& Error)
{
	if (!IsValidId(PersonaId))
	{
		Error = TEXT("invalid persona id");
		return false;
	}
	FString Json;
	const FString Path = FPaths::Combine(PersonaDirectory(), PersonaId + TEXT(".json"));
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		Error = FString::Printf(TEXT("cannot read %s"), *Path);
		return false;
	}
	if (!Parse(Json, Out, Error))
	{
		Error = FString::Printf(TEXT("%s: %s"), *Path, *Error);
		return false;
	}
	FString VoiceJson;
	const FString VoicePath = FPaths::Combine(PersonaDirectory(), PersonaId + TEXT(".voice.json"));
	if (FFileHelper::LoadFileToString(VoiceJson, *VoicePath))
	{
		FString VoiceError;
		if (!Out.ParseVoiceManifest(VoiceJson, VoiceError))
		{
			Error = FString::Printf(TEXT("%s: %s (lines stay unvoiced)"), *VoicePath, *VoiceError);
			// Not fatal: subtitles still work.
		}
	}
	return true;
}
