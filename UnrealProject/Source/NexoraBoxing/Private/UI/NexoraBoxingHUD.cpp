// Copyright Nexora project.
#include "UI/NexoraBoxingHUD.h"

#include "Combat/BoxingCombatSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Player/NexoraBoxingPlayerController.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "Tracking/TrackingProtocol.h"

namespace
{
	const FLinearColor Accent(0.0f, 0.75f, 1.0f);   // Nexora cyan
	const FLinearColor Warm(1.0f, 0.55f, 0.1f);
	const FLinearColor Danger(1.0f, 0.18f, 0.12f);
	const FLinearColor Good(0.3f, 1.0f, 0.45f);
	const FLinearColor Dim(0.75f, 0.78f, 0.82f);

	FString FormatClock(float Seconds)
	{
		const int32 Total = FMath::CeilToInt(FMath::Max(0.f, Seconds));
		return FString::Printf(TEXT("%d:%02d"), Total / 60, Total % 60);
	}
}

void ANexoraBoxingHUD::BeginPlay()
{
	Super::BeginPlay();
	bShowTrackingDebug = FParse::Param(FCommandLine::Get(), TEXT("NexoraTrackingDebug"));
	if (UBoxingCombatSubsystem* Subsystem = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>())
	{
		Combat = Subsystem;
		Subsystem->OnCombatEvent.AddDynamic(this, &ANexoraBoxingHUD::HandleCombatEvent);
	}
}

void ANexoraBoxingHUD::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UBoxingCombatSubsystem* Subsystem = Combat.Get())
	{
		Subsystem->OnCombatEvent.RemoveDynamic(this, &ANexoraBoxingHUD::HandleCombatEvent);
	}
	Super::EndPlay(Reason);
}

void ANexoraBoxingHUD::Callout(const FString& Text, const FLinearColor& Color)
{
	CalloutText = Text;
	CalloutColor = Color;
	CalloutTime = GetWorld()->GetRealTimeSeconds();
}

void ANexoraBoxingHUD::HandleCombatEvent(const FBoxingCombatEvent& E)
{
	switch (E.Type)
	{
	case EBoxingEventType::PunchLanded:
		Callout(E.Combo > 1 ? FString::Printf(TEXT("%d-HIT COMBO  +%d"), E.Combo, E.Points) : FString::Printf(TEXT("HIT  +%d"), E.Points), Good);
		break;
	case EBoxingEventType::PunchCounter:
		Callout(FString::Printf(TEXT("COUNTER!  +%d"), E.Points), Warm);
		break;
	case EBoxingEventType::PunchBlocked:
		Callout(TEXT("BLOCKED"), Dim);
		break;
	case EBoxingEventType::PunchRejected:
		if (E.RejectReason == EBoxingRejectReason::Stamina)
		{
			LastWarning = TEXT("Out of breath - guard up and recover");
			LastWarningTime = GetWorld()->GetRealTimeSeconds();
		}
		break;
	case EBoxingEventType::PlayerHit:
		Callout(TEXT("YOU GOT TAGGED"), Danger);
		HitFlashTime = GetWorld()->GetRealTimeSeconds();
		break;
	case EBoxingEventType::PlayerBlocked:
		Callout(TEXT("GOOD GUARD"), Accent);
		break;
	case EBoxingEventType::PlayerDodged:
		Callout(FString::Printf(TEXT("SLIPPED IT  +%d"), E.Points), Accent);
		break;
	case EBoxingEventType::OpponentGuardBroken:
		Callout(TEXT("GUARD BROKEN - GO!"), Warm);
		break;
	case EBoxingEventType::OpponentStunned:
		Callout(TEXT("STAGGERED - FINISH THE COMBO!"), Warm);
		break;
	case EBoxingEventType::RoundStarted:
		Callout(FString::Printf(TEXT("ROUND %d - FIGHT!"), E.Round), FLinearColor::White);
		break;
	case EBoxingEventType::RoundEnded:
		Callout(TEXT("BELL!"), FLinearColor::White);
		break;
	default:
		break;
	}
}

void ANexoraBoxingHUD::DrawPanel(float X, float Y, float W, float H, float Alpha)
{
	DrawRect(FLinearColor(0.01f, 0.015f, 0.03f, Alpha), X, Y, W, H);
}

void ANexoraBoxingHUD::DrawTextAt(const FString& Text, float X, float Y, UFont* Font, float Scale, const FLinearColor& Color, float AlignX)
{
	float W = 0.f, H = 0.f;
	GetTextSize(Text, W, H, Font, Scale);
	const float DrawX = X - W * AlignX;
	DrawText(Text, FLinearColor(0, 0, 0, Color.A * 0.8f), DrawX + 2.f * UIScale, Y + 2.f * UIScale, Font, Scale);
	DrawText(Text, Color, DrawX, Y, Font, Scale);
}

void ANexoraBoxingHUD::DrawBar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Fill, const FString& Label, bool bRightAligned)
{
	Fraction = FMath::Clamp(Fraction, 0.f, 1.f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X - 2.f, Y - 2.f, W + 4.f, H + 4.f);
	DrawRect(FLinearColor(0.08f, 0.09f, 0.12f, 0.9f), X, Y, W, H);
	const float FillW = W * Fraction;
	DrawRect(Fill, bRightAligned ? X + W - FillW : X, Y, FillW, H);
	UFont* Small = GEngine->GetSmallFont();
	DrawTextAt(Label, bRightAligned ? X + W : X, Y - 22.f * UIScale, Small, UIScale * 1.1f, Dim, bRightAligned ? 1.f : 0.f);
}

void ANexoraBoxingHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GEngine)
	{
		return;
	}
	UIScale = FMath::Max(0.6f, Canvas->ClipY / 1080.f);
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const double Now = GetWorld()->GetRealTimeSeconds();
	UFont* Large = GEngine->GetLargeFont();
	UFont* Medium = GEngine->GetMediumFont();
	UFont* Small = GEngine->GetSmallFont();

	if (!Combat.IsValid())
	{
		DrawTextAt(TEXT("Combat system unavailable"), W * 0.5f, H * 0.5f, Large, UIScale, Danger, 0.5f);
		return;
	}
	const FBoxingCombatSnapshot S = Combat->GetSnapshot();

	// Red flash when hit.
	const float Flash = FMath::Clamp(1.f - static_cast<float>(Now - HitFlashTime) / 0.45f, 0.f, 1.f);
	if (Flash > 0.f)
	{
		DrawRect(FLinearColor(0.8f, 0.f, 0.f, 0.35f * Flash), 0, 0, W, H);
	}

	// Top centre: round and clock.
	const float PanelW = 360.f * UIScale;
	DrawPanel(W * 0.5f - PanelW * 0.5f, 16.f * UIScale, PanelW, 92.f * UIScale);
	FString RoundText = TEXT("NEXORA BOXING");
	FString ClockText = TEXT("--:--");
	switch (S.Phase)
	{
	case EBoxingSessionPhase::Countdown:
		RoundText = TEXT("GET READY");
		ClockText = FormatClock(S.PhaseTimeRemaining);
		break;
	case EBoxingSessionPhase::Fighting:
		RoundText = FString::Printf(TEXT("ROUND %d / %d"), S.Round, S.RoundCount);
		ClockText = FormatClock(S.PhaseTimeRemaining);
		break;
	case EBoxingSessionPhase::RoundBreak:
		RoundText = FString::Printf(TEXT("REST - ROUND %d NEXT"), S.Round + 1);
		ClockText = FormatClock(S.PhaseTimeRemaining);
		break;
	case EBoxingSessionPhase::Finished:
		RoundText = TEXT("SESSION COMPLETE");
		ClockText = TEXT("0:00");
		break;
	default:
		break;
	}
	DrawTextAt(RoundText, W * 0.5f, 24.f * UIScale, Small, UIScale * 1.3f, Accent, 0.5f);
	const bool bLowTime = S.Phase == EBoxingSessionPhase::Fighting && S.PhaseTimeRemaining < 10.f;
	DrawTextAt(ClockText, W * 0.5f, 48.f * UIScale, Large, UIScale * 1.8f, bLowTime ? Danger : FLinearColor::White, 0.5f);

	// Score (top left) and combo.
	DrawPanel(16.f * UIScale, 16.f * UIScale, 250.f * UIScale, 92.f * UIScale);
	DrawTextAt(TEXT("SCORE"), 30.f * UIScale, 24.f * UIScale, Small, UIScale * 1.2f, Dim);
	DrawTextAt(FString::FromInt(S.Score), 30.f * UIScale, 48.f * UIScale, Large, UIScale * 1.8f, FLinearColor::White);
	if (S.Combo > 1)
	{
		DrawTextAt(FString::Printf(TEXT("x%d"), S.Combo), 250.f * UIScale, 52.f * UIScale, Large, UIScale * 1.4f, Warm, 1.f);
	}

	// Opponent condition (top right).
	const float BarW = 380.f * UIScale;
	const float BarH = 16.f * UIScale;
	DrawBar(W - BarW - 30.f * UIScale, 60.f * UIScale, BarW, BarH, S.OpponentStamina / FMath::Max(1.f, S.OpponentMaxStamina),
		S.OpponentState == EOpponentCombatState::Stunned ? Warm : FLinearColor(0.1f, 0.35f, 0.95f), TEXT("OPPONENT"), true);

	// Player stamina (bottom left) with guard indicator.
	const float PlayerFrac = S.PlayerStamina / FMath::Max(1.f, S.PlayerMaxStamina);
	DrawBar(30.f * UIScale, H - 70.f * UIScale, BarW, BarH, PlayerFrac,
		PlayerFrac < 0.25f ? Danger : Good, S.bGuardActive ? TEXT("STAMINA   [GUARD UP]") : TEXT("STAMINA"), false);

	// Telegraph cue so keyboard players can learn the timing.
	if (S.Phase == EBoxingSessionPhase::Fighting && S.OpponentState == EOpponentCombatState::WindUp)
	{
		const float Pulse = 0.6f + 0.4f * FMath::Sin(static_cast<float>(Now) * 20.f);
		DrawTextAt(TEXT("INCOMING - GUARD, SLIP OR COUNTER"), W * 0.5f, H * 0.72f, Medium, UIScale * 1.2f, Warm * Pulse, 0.5f);
	}

	// Call-out in the centre.
	const float CalloutAge = static_cast<float>(Now - CalloutTime);
	if (CalloutAge < 1.1f && !CalloutText.IsEmpty())
	{
		FLinearColor C = CalloutColor;
		C.A = FMath::Clamp(1.f - (CalloutAge - 0.7f) / 0.4f, 0.f, 1.f);
		const float Pop = 1.f + 0.25f * FMath::Clamp(1.f - CalloutAge / 0.12f, 0.f, 1.f);
		DrawTextAt(CalloutText, W * 0.5f, H * 0.17f - CalloutAge * 30.f * UIScale, Large, UIScale * 1.6f * Pop, C, 0.5f);
	}

	if (Now - LastWarningTime < 1.5)
	{
		DrawTextAt(LastWarning, 30.f * UIScale, H - 120.f * UIScale, Small, UIScale * 1.2f, Danger);
	}

	// Session screens.
	if (S.Phase == EBoxingSessionPhase::Countdown)
	{
		const int32 N = FMath::CeilToInt(S.PhaseTimeRemaining);
		DrawTextAt(N > 0 ? FString::FromInt(N) : TEXT("FIGHT!"), W * 0.5f, H * 0.38f, Large, UIScale * 4.f, FLinearColor::White, 0.5f);
	}
	else if (S.Phase == EBoxingSessionPhase::Finished || S.Phase == EBoxingSessionPhase::NotStarted)
	{
		const float PW = 620.f * UIScale, PH = 330.f * UIScale;
		const float X = W * 0.5f - PW * 0.5f, Y = H * 0.5f - PH * 0.5f;
		DrawPanel(X, Y, PW, PH, 0.8f);
		if (S.Phase == EBoxingSessionPhase::Finished)
		{
			const float Accuracy = S.PunchesThrown > 0 ? 100.f * S.PunchesLanded / S.PunchesThrown : 0.f;
			DrawTextAt(TEXT("SESSION RESULTS"), W * 0.5f, Y + 20.f * UIScale, Large, UIScale * 1.4f, Accent, 0.5f);
			const FString Lines[] = {
				FString::Printf(TEXT("Score  %d"), S.Score),
				FString::Printf(TEXT("Punches  %d thrown, %d landed (%.0f%%), %d counters"), S.PunchesThrown, S.PunchesLanded, Accuracy, S.CounterHits),
				FString::Printf(TEXT("Defence  %d blocked, %d slipped, %d taken"), S.StrikesBlocked, S.StrikesDodged, S.HitsTaken),
				FString::Printf(TEXT("Best combo  %d"), S.BestCombo),
			};
			float LineY = Y + 80.f * UIScale;
			for (const FString& Line : Lines)
			{
				DrawTextAt(Line, W * 0.5f, LineY, Medium, UIScale * 1.1f, FLinearColor::White, 0.5f);
				LineY += 42.f * UIScale;
			}
		}
		else
		{
			DrawTextAt(TEXT("NEXORA BOXING"), W * 0.5f, Y + 20.f * UIScale, Large, UIScale * 1.4f, Accent, 0.5f);
		}
		DrawTextAt(TEXT("Press ENTER (gamepad A) to fight"), W * 0.5f, Y + PH - 50.f * UIScale, Medium, UIScale * 1.1f, Warm, 0.5f);
	}

	if (S.bPaused)
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), 0, 0, W, H);
		DrawTextAt(TEXT("PAUSED"), W * 0.5f, H * 0.4f, Large, UIScale * 2.5f, FLinearColor::White, 0.5f);
		DrawTextAt(TEXT("P / Esc / Start to resume"), W * 0.5f, H * 0.4f + 90.f * UIScale, Medium, UIScale * 1.1f, Dim, 0.5f);
	}

	// Controls hint and input status.
	DrawTextAt(TEXT("Q / E punch    SPACE guard    A / D slip    P pause    F3 tracking debug"), W - 30.f * UIScale, H - 44.f * UIScale, Small, UIScale * 1.1f, Dim, 1.f);
	DrawTrackingStatus(S, W, H);
	if (bShowTrackingDebug)
	{
		DrawTrackingDebug(W, H);
	}
}

void ANexoraBoxingHUD::DrawTrackingStatus(const FBoxingCombatSnapshot& S, float W, float H)
{
	UFont* Small = GEngine->GetSmallFont();
	UFont* Medium = GEngine->GetMediumFont();
	const UGameInstance* GameInstance = GetGameInstance();
	const UPlayerTrackingSubsystem* Tracking = GameInstance ? GameInstance->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	const FTrackingStatus T = Tracking ? Tracking->GetStatus() : FTrackingStatus();

	FString Line;
	FLinearColor Color(0.5f, 0.55f, 0.6f);
	if (!Tracking || !T.bEnabled)
	{
		Line = TEXT("Webcam tracking: off   |   keyboard / gamepad");
	}
	else if (!T.bListening)
	{
		Line = FString::Printf(TEXT("Webcam tracking: cannot listen on %s (retrying)   |   keyboard / gamepad"), *T.Endpoint);
		Color = Warm;
	}
	else if (!T.bConnected)
	{
		Line = FString::Printf(TEXT("Webcam tracking: waiting for the tracker on %s   |   keyboard / gamepad active"), *T.Endpoint);
	}
	else
	{
		Line = FString::Printf(TEXT("Webcam tracking: CONNECTED (%s)   |   keyboard / gamepad also active"), NexoraTracking::SourceName(T.Source));
		Color = Good;
	}
	DrawTextAt(Line, W - 30.f * UIScale, H - 72.f * UIScale, Small, UIScale * 1.0f, Color, 1.f);

	// Tell a webcam player why their moves do nothing (only while a session runs).
	const bool bSessionLive = S.Phase == EBoxingSessionPhase::Countdown || S.Phase == EBoxingSessionPhase::Fighting
		|| S.Phase == EBoxingSessionPhase::RoundBreak;
	if (!T.bConnected || !bSessionLive || S.bPaused)
	{
		return;
	}
	if (T.TrackingOk == ETrackingTriState::No)
	{
		DrawTextAt(TEXT("TRACKING LOST - step back into the camera view"), W * 0.5f, H * 0.62f, Medium, UIScale * 1.2f, Danger, 0.5f);
	}
	else if (T.Calibrated == ETrackingTriState::No)
	{
		DrawTextAt(TEXT("CALIBRATING - hold your guard stance still"), W * 0.5f, H * 0.62f, Medium, UIScale * 1.2f, Warm, 0.5f);
	}
}

void ANexoraBoxingHUD::DrawTrackingDebug(float W, float H)
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UPlayerTrackingSubsystem* Tracking = GameInstance ? GameInstance->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	const FTrackingStatus T = Tracking ? Tracking->GetStatus() : FTrackingStatus();
	const ANexoraBoxingPlayerController* PC = Cast<ANexoraBoxingPlayerController>(GetOwningPlayerController());
	const double Now = FPlatformTime::Seconds();

	struct FLine { FString Text; FLinearColor Color; };
	TArray<FLine> Lines;
	auto Add = [&Lines](const FString& Text, const FLinearColor& Color) { Lines.Add({ Text, Color }); };

	Add(TEXT("WEBCAM TRACKING DEBUG   (F3 to hide)"), Accent);
	if (!Tracking || !T.bEnabled)
	{
		Add(TEXT("Receiver    disabled (-NoNexoraTracking or config)"), Dim);
	}
	else if (!T.bListening)
	{
		Add(FString::Printf(TEXT("Receiver    NOT LISTENING on %s"), *T.Endpoint), Danger);
		Add(FString::Printf(TEXT("            %s"), *T.ListenError), Danger);
	}
	else
	{
		Add(FString::Printf(TEXT("Receiver    %s   listening (loopback only)"), *T.Endpoint), Dim);
	}
	if (T.bConnected)
	{
		Add(FString::Printf(TEXT("Link        CONNECTED   session %s (%s)   disconnects %d"), *T.SessionId, NexoraTracking::SourceName(T.Source), T.Disconnects), Good);
	}
	else
	{
		Add(FString::Printf(TEXT("Link        NO TRACKER   disconnects %d   start it: python -m nexora_tracking run"), T.Disconnects), Warm);
	}
	Add(FString::Printf(TEXT("Tracker     calibrated %s   tracking %s   guard %s"),
		*UPlayerTrackingSubsystem::DescribeTriState(T.Calibrated, TEXT("YES"), TEXT("NO")),
		*UPlayerTrackingSubsystem::DescribeTriState(T.TrackingOk, TEXT("OK"), TEXT("LOST")),
		*UPlayerTrackingSubsystem::DescribeTriState(T.Guard, TEXT("ON"), TEXT("off"))), Dim);
	if (T.bHasLastEvent)
	{
		const FTrackingMessage& E = T.LastEvent;
		const FString Capture = E.CaptureLatencyMs >= 0 ? FString::Printf(TEXT("%d ms"), E.CaptureLatencyMs) : FString(TEXT("n/a"));
		Add(FString::Printf(TEXT("Last event  %s   conf %.2f   seq %lld   t %lld ms   %.1f s ago"),
			NexoraTracking::EventName(E.Event), E.Confidence, E.Seq, E.TimestampMs, T.LastEventAgeSeconds), FLinearColor::White);
		Add(FString::Printf(TEXT("Latency     capture->send %s   arrival->game %.1f ms"), *Capture, T.LastDispatchLatencyMs), Dim);
	}
	else
	{
		Add(TEXT("Last event  none yet"), Dim);
	}
	if (PC)
	{
		const ANexoraBoxingPlayerController::FTrackerInputStats& In = PC->GetTrackerInputStats();
		if (In.LastActionTime >= 0.0)
		{
			Add(FString::Printf(TEXT("In the fight  %s -> %s   (%.1f s ago)"), *In.LastAction, *In.LastResult, Now - In.LastActionTime),
				In.LastResult.StartsWith(TEXT("ignored")) ? Warm : Good);
		}
		Add(FString::Printf(TEXT("Applied     punches %d/%d   slips %d/%d   guard %d/%d   (taken by the fight / sent)"),
			In.PunchesAccepted, In.Punches, In.DodgesAccepted, In.Dodges, In.GuardApplied, In.GuardRaises), Dim);
	}
	Add(FString::Printf(TEXT("Rate        %.0f events/s   %.0f datagrams/s"), T.EventsPerSecond, T.DatagramsPerSecond), Dim);
	const FTrackingReceiverStats& St = T.Stats;
	const int32 Dropped = St.Rejected + St.StaleSeq + St.RateLimited + St.Flooded + St.RetiredSession + T.Expired + T.DroppedQueueFull + T.DroppedNonLoopback;
	Add(FString::Printf(TEXT("Datagrams   %d received   %d accepted   %d rejected   %d stale   %d rate-limited   %d flooded"),
		St.Received, St.Accepted, St.Rejected, St.StaleSeq, St.RateLimited, St.Flooded), Dropped > 0 ? Warm : Dim);
	Add(FString::Printf(TEXT("            %d retired-session   %d expired   %d queue-full   sessions %d   heartbeat fixes %d"),
		St.RetiredSession, T.Expired, T.DroppedQueueFull, St.Sessions, St.StateCorrections), Dropped > 0 ? Warm : Dim);
	if (T.LastProblemAgeSeconds >= 0.f)
	{
		Add(FString::Printf(TEXT("Problem     %s   (%.0f s ago)"), *T.LastProblem.Left(110), T.LastProblemAgeSeconds), Warm);
	}

	UFont* Small = GEngine->GetSmallFont();
	const float Scale = UIScale * 1.05f;
	const float LineH = 24.f * UIScale;
	float MaxW = 0.f;
	for (const FLine& L : Lines)
	{
		float TW = 0.f, TH = 0.f;
		GetTextSize(L.Text, TW, TH, Small, Scale);
		MaxW = FMath::Max(MaxW, TW);
	}
	const float Pad = 12.f * UIScale;
	const float PanelW = MaxW + 2.f * Pad;
	const float X = W - PanelW - 30.f * UIScale;
	const float Y = 104.f * UIScale;
	DrawPanel(X, Y, PanelW, Lines.Num() * LineH + 2.f * Pad, 0.78f);
	float LineY = Y + Pad;
	for (const FLine& L : Lines)
	{
		DrawTextAt(L.Text, X + Pad, LineY, Small, Scale, L.Color);
		LineY += LineH;
	}
}
