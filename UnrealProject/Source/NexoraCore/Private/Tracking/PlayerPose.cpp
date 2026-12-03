// Copyright Nexora project.
#include "Tracking/PlayerPose.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void FNexoraPlayerPose::SwapSides()
{
	Swap(Arms[0], Arms[1]);
	for (FNexoraArmPose& A : Arms)
	{
		A.Upper.Y = -A.Upper.Y;
		A.Fore.Y = -A.Fore.Y;
	}
	Head.Y = -Head.Y;
	if (Figure.Num() == NexoraPose::FigurePoints)
	{
		for (int32 I = 1; I < NexoraPose::FigurePoints; I += 2)
		{
			Swap(Figure[I], Figure[I + 1]);
		}
		for (FVector& P : Figure)
		{
			P.X = 1.0 - P.X;
		}
	}
}

namespace
{
	bool Numbers(const FJsonObject& O, const TCHAR* Key, int32 Count, double Limit, TArray<double>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		Out.Reset();
		if (!O.TryGetArrayField(Key, A) || A->Num() != Count)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& V : *A)
		{
			double D = 0.0;
			if (!V.IsValid() || !V->TryGetNumber(D) || !FMath::IsFinite(D) || FMath::Abs(D) > Limit)
			{
				return false;
			}
			Out.Add(D);
		}
		return true;
	}

	/** Player axes on the wire (x right, y up, z towards the camera) -> game axes (X ahead, Y right, Z up). */
	FVector FromWire(double X, double Y, double Z) { return FVector(Z, X, Y); }

	bool Arm(const FJsonObject& O, const TCHAR* Key, FNexoraArmPose& Out, FString& Error)
	{
		if (!O.HasField(Key))
		{
			return true;
		}
		TArray<double> N;
		if (!Numbers(O, Key, 7, 1.5, N))
		{
			Error = FString::Printf(TEXT("%s is not 7 numbers"), Key);
			return false;
		}
		Out.Upper = FromWire(N[0], N[1], N[2]);
		Out.Fore = FromWire(N[3], N[4], N[5]);
		if (FMath::Abs(Out.Upper.Size() - 1.0) > 0.05 || FMath::Abs(Out.Fore.Size() - 1.0) > 0.05)
		{
			Error = FString::Printf(TEXT("%s directions are not unit vectors"), Key);
			return false;
		}
		Out.Upper.Normalize();
		Out.Fore.Normalize();
		Out.Confidence = FMath::Clamp(static_cast<float>(N[6]), 0.f, 1.f);
		Out.bValid = true;
		return true;
	}
}

bool NexoraPose::Parse(TConstArrayView<uint8> Payload, FNexoraPlayerPose& Out, FString& OutError)
{
	Out = FNexoraPlayerPose();
	if (Payload.Num() < 2 || Payload.Num() > 1024)
	{
		OutError = TEXT("size");
		return false;
	}
	for (const uint8 C : Payload)
	{
		if (C < 0x20 || C > 0x7e)
		{
			OutError = TEXT("not plain ASCII");
			return false;
		}
	}
	const FString Text = FString::ConstructFromPtrSize(reinterpret_cast<const ANSICHAR*>(Payload.GetData()), Payload.Num());
	TSharedPtr<FJsonObject> O;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), O) || !O.IsValid())
	{
		OutError = TEXT("not a JSON object");
		return false;
	}
	FString Kind, State;
	double V = 0, Seq = 0, T = 0, Lat = 0, Cam = -1, Fps = 0;
	if (!O->TryGetNumberField(TEXT("v"), V) || V != 1 || !O->TryGetStringField(TEXT("k"), Kind) || Kind != TEXT("pose"))
	{
		OutError = TEXT("not a pose v1 message");
		return false;
	}
	if (!O->TryGetStringField(TEXT("sid"), Out.SessionId) || Out.SessionId.Len() < 8 || Out.SessionId.Len() > 32
		|| !O->TryGetNumberField(TEXT("seq"), Seq) || Seq < 0 || Seq > 9.0e15 || !O->TryGetNumberField(TEXT("t"), T) || T < 0 || T > 9.0e15
		|| !O->TryGetStringField(TEXT("st"), State))
	{
		OutError = TEXT("missing or bad sid/seq/t/st");
		return false;
	}
	if (State == TEXT("starting")) Out.State = ENexoraPoseState::Starting;
	else if (State == TEXT("no_camera")) Out.State = ENexoraPoseState::NoCamera;
	else if (State == TEXT("no_person")) Out.State = ENexoraPoseState::NoPerson;
	else if (State == TEXT("partial")) Out.State = ENexoraPoseState::Partial;
	else if (State == TEXT("ok")) Out.State = ENexoraPoseState::Ok;
	else
	{
		OutError = TEXT("unknown state");
		return false;
	}
	Out.Seq = static_cast<int64>(Seq);
	Out.SenderMs = static_cast<int64>(T);
	O->TryGetStringField(TEXT("hint"), Out.Hint);
	Out.Hint = Out.Hint.Left(24);
	if (O->TryGetNumberField(TEXT("lat"), Lat) && FMath::IsFinite(Lat)) Out.CaptureLatencyMs = FMath::Clamp(static_cast<float>(Lat), 0.f, 5000.f);
	if (O->TryGetNumberField(TEXT("cam"), Cam) && FMath::IsFinite(Cam)) Out.Camera = FMath::Clamp(static_cast<int32>(Cam), -1, 99);
	if (O->TryGetNumberField(TEXT("fps"), Fps) && FMath::IsFinite(Fps)) Out.Fps = FMath::Clamp(static_cast<float>(Fps), 0.f, 240.f);
	if (!Arm(*O, TEXT("al"), Out.Arms[0], OutError) || !Arm(*O, TEXT("ar"), Out.Arms[1], OutError))
	{
		return false;
	}
	TArray<double> N;
	if (O->HasField(TEXT("hd")))
	{
		if (!Numbers(*O, TEXT("hd"), 3, 50.0, N))
		{
			OutError = TEXT("hd is not 3 numbers");
			return false;
		}
		Out.Head = FromWire(N[0], N[1], N[2]);
	}
	if (O->HasField(TEXT("fig")))
	{
		if (!Numbers(*O, TEXT("fig"), FigurePoints * 3, 20.0, N))
		{
			OutError = TEXT("fig is not 27 numbers");
			return false;
		}
		for (int32 I = 0; I < FigurePoints; ++I)
		{
			Out.Figure.Add(FVector(N[I * 3], N[I * 3 + 1], N[I * 3 + 2]));
		}
	}
	return true;
}

FString NexoraPose::HintText(const FNexoraPlayerPose& P)
{
	if (P.Hint == TEXT("CAMERA_BLACK")) return TEXT("The camera picture is black: open its cover, or allow it in Windows Settings > Privacy > Camera");
	if (P.State == ENexoraPoseState::NoCamera) return TEXT("No camera found: plug one in, or close the app that is using it");
	if (P.State == ENexoraPoseState::Starting) return TEXT("Starting the camera...");
	if (P.Hint == TEXT("TOO_DARK")) return TEXT("Too dark: turn on a light in front of you");
	if (P.State == ENexoraPoseState::NoPerson) return TEXT("Nobody in view: step in front of the camera");
	if (P.Hint == TEXT("STEP_BACK")) return TEXT("Step back: your shoulders and hands must fit in the picture");
	if (P.Hint == TEXT("SHOW_HANDS")) return TEXT("Raise your hands into the picture");
	if (P.Hint == TEXT("COME_CLOSER")) return TEXT("Come a little closer to the camera");
	return FString();
}
