// Copyright Nexora project.
#include "UI/NexoraPoseHud.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "HAL/PlatformTime.h"
#include "Settings/NexoraUserSettings.h"
#include "Tracking/PlayerTrackingSubsystem.h"

namespace
{
	const FLinearColor PoseGood(0.3f, 1.f, 0.45f);
	const FLinearColor PoseWarm(1.f, 0.6f, 0.15f);
	const FLinearColor PoseDim(0.6f, 0.65f, 0.7f);

	void PoseText(UCanvas* Canvas, const FString& S, float X, float Y, UFont* Font, float Scale, const FLinearColor& C, float AlignX)
	{
		float W = 0.f, H = 0.f;
		Canvas->TextSize(Font, S, W, H, Scale, Scale);
		FCanvasTextItem Item(FVector2D(X - W * AlignX, Y), FText::FromString(S), Font, C);
		Item.Scale = FVector2D(Scale, Scale);
		Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.8f));
		Canvas->DrawItem(Item);
	}
}

FString NexoraPoseHud::StatusLine(const UPlayerTrackingSubsystem* T, FLinearColor& OutColor)
{
	OutColor = PoseDim;
	if (!T)
	{
		return TEXT("Camera: not available");
	}
	const FTrackingStatus S = T->GetStatus();
	if (!S.bEnabled)
	{
		return TEXT("Camera: off   |   keyboard / gamepad");
	}
	const FNexoraPlayerPose* P = T->GetFreshPose(2.0);
	if (!P)
	{
		if (S.bConnected)
		{
			OutColor = PoseGood;
			return TEXT("Camera: connected (moves only)");
		}
		return S.bListening ? TEXT("Camera: waiting for the camera program   |   keyboard / gamepad") : TEXT("Camera: cannot listen (retrying)   |   keyboard / gamepad");
	}
	const FString Hint = NexoraPose::HintText(*P);
	if (const UNexoraUserSettings* Settings = UNexoraUserSettings::Get(); Settings && !Settings->bFollowArms && P->HasPerson())
	{
		OutColor = PoseWarm;
		return TEXT("Camera: on, but \"Arms and head follow you\" is OFF (Settings > Gameplay)");
	}
	if (P->State == ENexoraPoseState::Ok && Hint.IsEmpty())
	{
		OutColor = PoseGood;
		return FString::Printf(TEXT("Camera: FOLLOWING YOU   %.0f pictures/s"), P->Fps);
	}
	OutColor = P->HasPerson() ? PoseGood : PoseWarm;
	return TEXT("Camera: ") + (Hint.IsEmpty() ? FString(TEXT("following you")) : Hint);
}

void NexoraPoseHud::Draw(UCanvas* Canvas, const UPlayerTrackingSubsystem* T, float UIScale, bool bPlaying)
{
	if (!Canvas || !T || !T->GetStatus().bEnabled || !GEngine)
	{
		return;
	}
	const FNexoraPlayerPose* P = T->GetFreshPose(2.0);
	if (!P)
	{
		return; // no camera program: keyboard or gamepad play, nothing to show
	}
	const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	const FString Hint = NexoraPose::HintText(*P);
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	// A message is shown when it is news; a keyboard player without a camera is not reminded forever.
	static FString ShownHint;
	static double HintSince = 0.0;
	const double Now = FPlatformTime::Seconds();
	if (Hint != ShownHint)
	{
		ShownHint = Hint;
		HintSince = Now;
	}
	const bool bNews = Now - HintSince < 8.0;
	if (!P->HasPerson() && P->State == ENexoraPoseState::NoCamera && !bNews)
	{
		return;
	}
	if (!Settings || Settings->bShowCameraFigure)
	{
		const float BW = 200.f * UIScale, BH = 150.f * UIScale;
		const float X0 = W - BW - 30.f * UIScale, Y0 = H - BH - 112.f * UIScale;
		FCanvasTileItem Back(FVector2D(X0, Y0), FVector2D(BW, BH), FLinearColor(0.01f, 0.02f, 0.035f, 0.5f));
		Back.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Back);
		// The arms in the figure are coloured only while the game moves that arm: what the player sees
		// here is what the gloves do.
		const bool bFollow = !Settings || Settings->bFollowArms;
		const bool bArm[2] = { bFollow && P->Arms[0].bValid, bFollow && P->Arms[1].bValid };
		const FLinearColor Edge = P->State == ENexoraPoseState::Ok && bFollow ? PoseGood : PoseWarm;
		FCanvasBoxItem Box(FVector2D(X0, Y0), FVector2D(BW, BH));
		Box.SetColor(Edge.CopyWithNewOpacity(0.8f));
		Box.LineThickness = 1.5f;
		Canvas->DrawItem(Box);
		if (P->HasPerson() && P->Figure.Num() == NexoraPose::FigurePoints)
		{
			// Zoom on the upper body, however far away the player stands.
			const FVector Mid = (P->Figure[1] + P->Figure[2]) * 0.5;
			const double Span = FMath::Max(0.03, FMath::Abs(P->Figure[1].X - P->Figure[2].X));
			const double Zoom = FMath::Clamp(0.26 / Span, 1.0, 4.0);
			const double CX = FMath::Lerp(Mid.X, 0.5, 1.0 - 0.75 * FMath::Min(1.0, Zoom - 1.0)), CY = Zoom > 1.05 ? Mid.Y : 0.5;
			const double AimY = Zoom > 1.05 ? 0.5 : 0.5;
			auto At = [&](int32 I)
			{
				const double X = (P->Figure[I].X - CX) * Zoom + 0.5, Y = (P->Figure[I].Y - CY) * Zoom + AimY;
				return FVector2D(X0 + FMath::Clamp(X, 0.0, 1.0) * BW, Y0 + FMath::Clamp(Y, 0.0, 1.0) * BH);
			};
			auto Bone = [&](int32 A, int32 B, const FLinearColor& C, float Thick)
			{
				if (FMath::Min(P->Figure[A].Z, P->Figure[B].Z) < 0.3)
				{
					return;
				}
				FCanvasLineItem L(At(A), At(B));
				L.SetColor(C);
				L.LineThickness = Thick * UIScale;
				Canvas->DrawItem(L);
			};
			const FLinearColor Still(0.42f, 0.44f, 0.47f);
			const FLinearColor Body(0.8f, 0.85f, 0.9f), Left = bArm[0] ? FLinearColor(0.2f, 0.75f, 1.f) : Still, RightC = bArm[1] ? FLinearColor(1.f, 0.5f, 0.2f) : Still;
			Bone(1, 2, Body, 4.f); Bone(1, 7, Body, 3.f); Bone(2, 8, Body, 3.f); Bone(7, 8, Body, 3.f);
			Bone(1, 3, Left, 5.f); Bone(3, 5, Left, 5.f);
			Bone(2, 4, RightC, 5.f); Bone(4, 6, RightC, 5.f);
			const float R = 9.f * UIScale;
			const FVector2D N = At(0);
			FCanvasTileItem HeadTile(N - FVector2D(R, R), FVector2D(2 * R, 2 * R), Body.CopyWithNewOpacity(0.9f));
			HeadTile.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(HeadTile);
		}
		else
		{
			PoseText(Canvas, TEXT("?"), X0 + BW * 0.5f, Y0 + BH * 0.3f, GEngine->GetLargeFont(), UIScale * 1.6f, PoseWarm, 0.5f);
		}
		PoseText(Canvas, Hint.IsEmpty() ? FString::Printf(TEXT("YOU   %.0f fps"), P->Fps) : FString(TEXT("YOU")), X0 + 6.f * UIScale, Y0 + 4.f * UIScale, GEngine->GetSmallFont(), UIScale, Edge, 0.f);
		// Why the gloves do not follow, for as long as it lasts.
		FString Note;
		if (!bFollow)
		{
			Note = TEXT("Arms follow: OFF (Settings)");
		}
		else if (P->HasPerson() && !bArm[0] && !bArm[1])
		{
			Note = TEXT("Hands not seen");
		}
		else if (P->HasPerson() && (!bArm[0] || !bArm[1]))
		{
			Note = bArm[0] ? TEXT("Right hand not seen") : TEXT("Left hand not seen");
		}
		else if (P->HasPerson() && P->Fps > 0.f && P->Fps < 8.f)
		{
			Note = FString::Printf(TEXT("Camera slow: %.0f pictures/s"), P->Fps);
		}
		if (!Note.IsEmpty())
		{
			PoseText(Canvas, Note, X0 + BW * 0.5f, Y0 + BH - 19.f * UIScale, GEngine->GetSmallFont(), UIScale * 0.95f, PoseWarm, 0.5f);
		}
	}
	if (bPlaying && bNews && !Hint.IsEmpty() && P->State != ENexoraPoseState::Starting && Now - HintSince > 0.7)
	{
		const FLinearColor C = P->HasPerson() ? FLinearColor(1.f, 0.85f, 0.4f) : PoseWarm;
		PoseText(Canvas, Hint, W * 0.5f, H * 0.79f, GEngine->GetMediumFont(), UIScale * 1.15f, C, 0.5f);
	}
}
