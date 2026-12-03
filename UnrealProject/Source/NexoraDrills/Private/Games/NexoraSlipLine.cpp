// Copyright Nexora project.
#include "Games/NexoraSlipLine.h"

#include "Components/StaticMeshComponent.h"
#include "HAL/PlatformTime.h"
#include "Sound/SoundBase.h"
#include "Visual/NexoraShapeKit.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

using namespace NexoraShapes;

namespace
{
	constexpr float SlipFarX = 430.f;
	constexpr float SlipNearX = 22.f;
	constexpr float SlipBeamZ = 245.f;
	const FLinearColor SlipAmber(1.f, 0.6f, 0.1f);
	const FLinearColor SlipRed(1.f, 0.12f, 0.08f);
}

// ---------------------------------------------------------------- rig

ASlipLineRig::ASlipLineRig()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	auto Part = [this](const FString& Name, EShape Shape, TArray<TObjectPtr<UStaticMeshComponent>>& Into, bool bShadow = true)
	{
		UStaticMeshComponent* P = CreatePart(this, Root, *Name, Shape, bShadow);
		Into.Add(P);
		return P;
	};
	// Gantry: two posts at the far end, a cross beam, and a rail above each lane.
	for (int32 s = 0; s < 2; ++s)
	{
		const float Y = s == 0 ? -75.f : 75.f;
		PlaceRod(Part(FString::Printf(TEXT("Post%d"), s), EShape::Cylinder, Structure), FVector(SlipFarX + 25.f, Y, 0.f), FVector(SlipFarX + 25.f, Y, SlipBeamZ + 4.f), 9.f);
		PlaceBox(Part(FString::Printf(TEXT("Foot%d"), s), EShape::Cube, Structure), FVector(SlipFarX + 25.f, Y, 2.f), FVector(46.f, 46.f, 4.f));
	}
	PlaceBox(Part(TEXT("Cross"), EShape::Cube, Structure), FVector(SlipFarX + 25.f, 0.f, SlipBeamZ + 4.f), FVector(10.f, 160.f, 10.f));
	for (int32 l = 0; l < 3; ++l)
	{
		const float Y = LaneY(static_cast<EBagLane>(l));
		PlaceBox(Part(FString::Printf(TEXT("Rail%d"), l), EShape::Cube, Structure), FVector((SlipFarX + SlipNearX) * 0.5f + 20.f, Y, SlipBeamZ), FVector(SlipFarX - SlipNearX + 20.f, 5.f, 5.f));
	}
	for (int32 i = 0; i < PoolSize; ++i)
	{
		Part(FString::Printf(TEXT("Bag%d"), i), EShape::Cylinder, BagBodies);
		Part(FString::Printf(TEXT("Band%d"), i), EShape::Cylinder, BagBands, false);
		Part(FString::Printf(TEXT("Cable%d"), i), EShape::Cylinder, Cables, false);
		BagBodies[i]->SetVisibility(false);
		BagBands[i]->SetVisibility(false);
		Cables[i]->SetVisibility(false);
		SlotId[i] = -1;
		SlotHeavy[i] = false;
		SlotPos[i] = FVector::ZeroVector;
		AfterAge[i] = 10.f;
		AfterResult[i] = ESlipEventType::Dodged;
		SlotLane[i] = EBagLane::Center;
	}
	for (int32 a = 0; a < 5; ++a)
	{
		Part(FString::Printf(TEXT("Arrow%d"), a), EShape::Cube, Arrows, false);
	}
	// The escape arrows on a low sign at the foot of the gantry (the floor near the player is out of
	// view): shafts and diamond heads pointing left / right, and a square for "guard".
	const float SignX = SlipFarX + 8.f, SignZ = 48.f;
	PlaceBox(Part(TEXT("Sign"), EShape::Cube, Structure), FVector(SignX + 4.f, 0.f, SignZ), FVector(4.f, 128.f, 46.f));
	PlaceRod(Part(TEXT("SignPost"), EShape::Cylinder, Structure), FVector(SignX + 5.f, 0.f, 0.f), FVector(SignX + 5.f, 0.f, SignZ - 20.f), 5.f);
	PlaceBox(Arrows[0], FVector(SignX, -24.f, SignZ), FVector(1.5f, 36.f, 10.f));
	PlaceBox(Arrows[1], FVector(SignX, -44.f, SignZ), FVector(1.5f, 17.f, 17.f), FRotator(0.f, 0.f, 45.f));
	PlaceBox(Arrows[2], FVector(SignX, 24.f, SignZ), FVector(1.5f, 36.f, 10.f));
	PlaceBox(Arrows[3], FVector(SignX, 44.f, SignZ), FVector(1.5f, 17.f, 17.f), FRotator(0.f, 0.f, 45.f));
	PlaceBox(Arrows[4], FVector(SignX, 0.f, SignZ), FVector(1.5f, 30.f, 30.f));
}

void ASlipLineRig::BeginPlay()
{
	Super::BeginPlay();
	for (UStaticMeshComponent* S : Structure)
	{
		ApplySurface(S, FLinearColor(0.09f, 0.09f, 0.1f), 0.35f, 0.9f);
	}
	for (int32 i = 0; i < PoolSize; ++i)
	{
		ApplySurface(Cables[i], FLinearColor(0.5f, 0.5f, 0.52f), 0.3f, 1.f);
		Paint(i, false);
	}
	Arrow(0, 0.f, false);
}

void ASlipLineRig::Paint(int32 Slot, bool bHeavy)
{
	SlotHeavy[Slot] = bHeavy;
	ApplySurface(BagBodies[Slot], bHeavy ? FLinearColor(0.45f, 0.03f, 0.03f) : FLinearColor(0.06f, 0.05f, 0.045f), 0.55f);
	ApplySurface(BagBands[Slot], bHeavy ? FLinearColor(0.9f, 0.85f, 0.8f) : FLinearColor(0.75f, 0.42f, 0.12f), 0.5f, 0.f,
		bHeavy ? SlipRed * 120.f : FLinearColor::Black);
}

void ASlipLineRig::Arrow(int32 Direction, float Level, bool bHeavy)
{
	// Direction: -1 left, +1 right, 0 both (a bag at the head); Level 0 hides them.
	for (int32 a = 0; a < 5; ++a)
	{
		const bool bLeft = a < 2, bRight = a >= 2 && a < 4, bSquare = a == 4;
		bool bOn = false;
		if (Level > 0.f)
		{
			bOn = bHeavy ? bSquare : ((bLeft && Direction <= 0) || (bRight && Direction >= 0));
		}
		Arrows[a]->SetVisibility(bOn);
		if (bOn)
		{
			ApplySurface(Arrows[a], FLinearColor(0.05f, 0.05f, 0.05f), 0.4f, 0.f, (bHeavy ? SlipRed : SlipAmber) * (400.f * Level));
		}
	}
}

void ASlipLineRig::Sync(const TArray<FIncomingBag>& Bags)
{
	bool bSeen[PoolSize] = {};
	const FIncomingBag* Next = nullptr;
	for (const FIncomingBag& B : Bags)
	{
		const int32 Slot = B.Id % PoolSize;
		bSeen[Slot] = true;
		if (SlotId[Slot] != B.Id)
		{
			SlotId[Slot] = B.Id;
			AfterAge[Slot] = 10.f;
			Paint(Slot, B.bHeavy);
		}
		SlotLane[Slot] = B.Lane;
		const float U = FMath::Clamp(B.TimeToImpact / FMath::Max(B.Approach, 0.01f), 0.f, 1.f);
		SlotPos[Slot] = FVector(FMath::Lerp(SlipNearX, SlipFarX, U), LaneY(B.Lane) + FMath::Sin(Clock * 3.f + B.Id) * 4.f * U, B.bHeavy ? 138.f : 150.f);
		if (!Next || B.TimeToImpact < Next->TimeToImpact)
		{
			Next = &B;
		}
	}
	for (int32 i = 0; i < PoolSize; ++i)
	{
		const bool bAfter = AfterAge[i] < 0.45f;
		const bool bShow = bSeen[i] || bAfter;
		BagBodies[i]->SetVisibility(bShow);
		BagBands[i]->SetVisibility(bShow);
		Cables[i]->SetVisibility(bShow);
		if (!bShow)
		{
			SlotId[i] = -1;
			continue;
		}
		FVector P = SlotPos[i];
		if (bAfter)
		{
			const float T = AfterAge[i] / 0.45f;
			// Slipped past: on behind the player; hit or blocked: bounces back.
			P.X = AfterResult[i] == ESlipEventType::Dodged ? SlipNearX - 160.f * T : SlipNearX + 120.f * FMath::Sin(T * PI * 0.5f);
		}
		const float D = SlotHeavy[i] ? 46.f : 34.f, Hgt = SlotHeavy[i] ? 92.f : 72.f;
		PlaceBox(BagBodies[i], P, FVector(D, D, Hgt)); // a cylinder scaled like a box: diameter D, height Hgt
		PlaceBox(BagBands[i], P + FVector(0.f, 0.f, Hgt * 0.18f), FVector(D + 1.2f, D + 1.2f, Hgt * 0.12f));
		PlaceRod(Cables[i], P + FVector(0.f, 0.f, Hgt * 0.5f), FVector(P.X, P.Y * 0.3f, SlipBeamZ), 1.6f);
	}
	if (Next && Next->TimeToImpact < 1.2f)
	{
		const float Level = 1.f - FMath::Clamp(Next->TimeToImpact / 1.2f, 0.f, 1.f) * 0.6f;
		Arrow(FSlipLineModel::EscapeDirection(Next->Lane), Level, Next->bHeavy);
	}
	else
	{
		Arrow(0, 0.f, false);
	}
}

void ASlipLineRig::Resolve(int32 BagId, ESlipEventType Result)
{
	const int32 Slot = BagId % PoolSize;
	SlotId[Slot] = BagId;
	AfterAge[Slot] = 0.f;
	AfterResult[Slot] = Result;
	SlotPos[Slot].X = SlipNearX;
}

void ASlipLineRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (int32 i = 0; i < PoolSize; ++i)
	{
		AfterAge[i] += DeltaSeconds;
	}
}

// ---------------------------------------------------------------- game mode

ANexoraSlipLineGameMode::ANexoraSlipLineGameMode()
{
	ActivityId = TEXT("SlipLine");
	Title = LOCTEXT("SlipTitle", "Slip Line");
}

void ANexoraSlipLineGameMode::SetupScene()
{
	for (int32 i = 1; i <= 5; ++i)
	{
		if (USoundBase* S = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_Whoosh_%02d"), i))) Whooshes.Add(S);
		if (USoundBase* H = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_PlayerHit_%02d"), i))) HitSounds.Add(H);
		if (USoundBase* B = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_PlayerBlock_%02d"), i))) BlockSounds.Add(B);
	}
	Rig = SpawnProp<ASlipLineRig>();
}

void ANexoraSlipLineGameMode::BeginSession()
{
	FSlipConfig C;
	if (bSmoke)
	{
		C.CountdownSeconds = 1.f;
		C.SessionSeconds = 30.f;
		C.HeavyChance = 0.3f;
		Model.Reset(C, 99);
	}
	else
	{
		const float K = DifficultyFactor();
		C.StartApproach /= K;
		C.EndApproach /= K;
		C.StartGap /= K;
		C.EndGap /= K;
		C.SlipWindow /= FMath::Min(1.f, K * 0.85f); // leaning out and back takes a body longer than a key press
		Model.Reset(C, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	}
	Model.Start();
	RedFlash = 0.f;
	SmokeHandled.Reset();
	SmokeLight = 0;
	SmokeGuardBag = -1;
}

void ANexoraSlipLineGameMode::OnMove(ENexoraMove Move)
{
	if (Move == ENexoraMove::SlipLeft || Move == ENexoraMove::SlipRight)
	{
		Model.Slip(Move == ENexoraMove::SlipLeft ? -1 : 1);
	}
}

void ANexoraSlipLineGameMode::TickSession(float DeltaSeconds)
{
	Model.Tick(DeltaSeconds);
	RedFlash = FMath::Max(0.f, RedFlash - DeltaSeconds * 2.5f);
	TArray<FSlipEvent> Events;
	Model.ConsumeEvents(Events);
	for (const FSlipEvent& E : Events)
	{
		switch (E.Type)
		{
		case ESlipEventType::Go: PlayCue(SoundBellStart); break;
		case ESlipEventType::Dodged:
			if (Whooshes.Num()) PlayCue(Whooshes[SoundIndex++ % Whooshes.Num()], 0.9f);
			if (Rig) Rig->Resolve(E.BagId, E.Type);
			Feedback(FString::Printf(TEXT("SLIPPED  +%d"), E.Points), FLinearColor(0.3f, 1.f, 0.45f));
			break;
		case ESlipEventType::Blocked:
			if (BlockSounds.Num()) PlayCue(BlockSounds[SoundIndex++ % BlockSounds.Num()], 1.f, 0.85f);
			if (Rig) Rig->Resolve(E.BagId, E.Type);
			if (ANexoraDrillPawn* P = GetDrillPawn()) P->Shake(0.3f);
			Feedback(FString::Printf(TEXT("BLOCKED  +%d"), E.Points), FLinearColor(0.4f, 0.85f, 1.f));
			break;
		case ESlipEventType::Hit:
			if (HitSounds.Num()) PlayCue(HitSounds[SoundIndex++ % HitSounds.Num()], 1.f);
			if (Rig) Rig->Resolve(E.BagId, E.Type);
			if (ANexoraDrillPawn* P = GetDrillPawn()) P->Shake(1.f);
			RedFlash = 1.f;
			Feedback(E.Lives > 0 ? FString::Printf(TEXT("HIT!  %d %s left"), E.Lives, E.Lives == 1 ? TEXT("life") : TEXT("lives")) : FString(TEXT("OUT!")),
				FLinearColor(1.f, 0.25f, 0.2f));
			break;
		case ESlipEventType::Finished: PlayCue(SoundBellEnd); break;
		default: break;
		}
	}
	if (Rig)
	{
		Rig->Sync(Model.MakeSnapshot().Bags);
	}
}

void ANexoraSlipLineGameMode::FillHud(FNexoraDrillHud& Out) const
{
	const FSlipSnapshot S = Model.MakeSnapshot();
	const int32 Secs = FMath::CeilToInt(S.PhaseRemaining);
	Out.Title = TEXT("SLIP LINE");
	Out.Status = FString::Printf(TEXT("%d:%02d     %d pts     lives %d/%d"), Secs / 60, Secs % 60, S.Score, S.Lives, Model.GetConfig().Lives);
	Out.Instructions = TEXT("Bags swing at you. Slip away from the side they come at (the sign under the bags shows the way); for red heavy bags, guard.");
	const FIncomingBag* Next = nullptr;
	for (const FIncomingBag& B : S.Bags)
	{
		if (!Next || B.TimeToImpact < Next->TimeToImpact) Next = &B;
	}
	if (S.Phase == EDrillPhase::Running && Next && Next->TimeToImpact < 1.2f)
	{
		const int32 Dir = FSlipLineModel::EscapeDirection(Next->Lane);
		Out.Call = Next->bHeavy ? TEXT("GUARD!") : Dir > 0 ? TEXT("SLIP RIGHT!") : Dir < 0 ? TEXT("SLIP LEFT!") : TEXT("SLIP!");
		Out.CallColor = Next->bHeavy ? FLinearColor(1.f, 0.3f, 0.25f) : FLinearColor(1.f, 0.75f, 0.25f);
		Out.CallBar = Next->TimeToImpact / 1.2f;
	}
	Out.Footer = FString::Printf(TEXT("Slipped %d   blocked %d   hits %d   best streak %d"), S.Dodged, S.Blocked, S.Hits, S.BestStreak);
	Out.Hints = TEXT("A / D slip   SPACE guard   Esc pause   (or lean / guard with the webcam)");
	Out.RedFlash = RedFlash;
}

void ANexoraSlipLineGameMode::GetResults(TArray<FText>& OutLines) const
{
	const FSlipSnapshot S = Model.MakeSnapshot();
	const int32 Survived = FMath::RoundToInt(S.Elapsed);
	OutLines = {
		FText::Format(LOCTEXT("SLScore", "Score   {0}"), S.Score),
		FText::Format(LOCTEXT("SLSurvive", "{0}   {1} s on the line, {2} of {3} lives left"),
			S.Lives > 0 ? LOCTEXT("SLStood", "Still standing!") : LOCTEXT("SLOut", "Out of lives."), Survived, S.Lives, Model.GetConfig().Lives),
		FText::Format(LOCTEXT("SLMoves", "Slipped {0}   blocked {1}   hit {2}   best streak {3}"), S.Dodged, S.Blocked, S.Hits, S.BestStreak),
	};
}

void ANexoraSlipLineGameMode::SmokeStep(float DeltaSeconds)
{
	const FSlipSnapshot S = Model.MakeSnapshot();
	if (S.Phase != EDrillPhase::Running)
	{
		return;
	}
	// Lower the guard once the heavy bag it was raised for has arrived.
	if (SmokeGuardBag >= 0 && !S.Bags.ContainsByPredicate([this](const FIncomingBag& B) { return B.Id == SmokeGuardBag; }))
	{
		SmokeGuardBag = -1;
		GuardReleased();
	}
	for (const FIncomingBag& B : S.Bags)
	{
		if (SmokeHandled.Contains(B.Id) || B.TimeToImpact > 0.25f)
		{
			continue;
		}
		SmokeHandled.Add(B.Id);
		if (B.bHeavy)
		{
			SmokeGuardBag = B.Id;
			Move(ENexoraMove::Guard);
			continue;
		}
		// A scripted player: slips every light bag the right way, except the sixth (one hit on purpose).
		if (++SmokeLight == 6)
		{
			continue;
		}
		int32 Dir = FSlipLineModel::EscapeDirection(B.Lane);
		if (Dir == 0)
		{
			Dir = SmokeCenterDir;
			SmokeCenterDir = -SmokeCenterDir;
		}
		Move(Dir > 0 ? ENexoraMove::SlipRight : ENexoraMove::SlipLeft);
	}
}

bool ANexoraSlipLineGameMode::SmokeWantsShot() const
{
	const FSlipSnapshot S = Model.MakeSnapshot();
	return S.Dodged >= 2 && S.Bags.ContainsByPredicate([](const FIncomingBag& B) { return B.TimeToImpact < 0.6f && B.TimeToImpact > 0.3f; });
}

FString ANexoraSlipLineGameMode::SmokeVerdict() const
{
	const FSlipSnapshot S = Model.MakeSnapshot();
	if (S.Dodged < 8) return FString::Printf(TEXT("only %d slips"), S.Dodged);
	if (S.Blocked < 1) return TEXT("no heavy bag blocked");
	if (S.Hits != 1 || S.Lives != Model.GetConfig().Lives - 1) return FString::Printf(TEXT("%d hits, %d lives: expected exactly the one hit on purpose"), S.Hits, S.Lives);
	return FString();
}

FString ANexoraSlipLineGameMode::SmokeSummary() const
{
	const FSlipSnapshot S = Model.MakeSnapshot();
	return FString::Printf(TEXT("slipped=%d blocked=%d hits=%d lives=%d best_streak=%d survived_s=%.0f score=%d"),
		S.Dodged, S.Blocked, S.Hits, S.Lives, S.BestStreak, S.Elapsed, S.Score);
}

#undef LOCTEXT_NAMESPACE
