// Copyright Nexora project.
#include "Settings/NexoraGraphicsSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NexoraLog.h"
#include "RHI.h"
#include "RHIGlobals.h"
#include "RHIStats.h"
#include "RenderCore.h"
#include "Settings/NexoraUserSettings.h"
#include "UnrealClient.h"

#define LOCTEXT_NAMESPACE "NexoraGraphics"

namespace
{
	constexpr int32 GfxLevels = 4;
	constexpr float GfxTargetMs = 1000.f / 45.f;  // slower than this on average: step down
	constexpr float GfxHeadroomMs = 1000.f / 60.f * 0.45f;
	constexpr double GfxWindowSeconds = 2.5;
	/** Picture height in pixels each level renders at (then scaled to the window). */
	const int32 GfxHeight[GfxLevels] = { 600, 810, 1080, 1440 };

	void SetCVar(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			V->Set(Value, ECVF_SetByCode);
		}
	}
}

const TCHAR* UNexoraGraphicsSubsystem::LevelName(int32 InLevel)
{
	switch (InLevel)
	{
	case 0: return TEXT("Low");
	case 1: return TEXT("Medium");
	case 2: return TEXT("High");
	case 3: return TEXT("Ultra");
	default: return TEXT("-");
	}
}

FText UNexoraGraphicsSubsystem::DescribeSetting(const UNexoraUserSettings& S)
{
	if (S.GraphicsQuality >= 0)
	{
		return FText::FromString(LevelName(S.GraphicsQuality));
	}
	return S.AutoGraphicsLevel >= 0
		? FText::Format(LOCTEXT("AutoLevel", "Automatic ({0})"), FText::FromString(LevelName(S.AutoGraphicsLevel)))
		: LOCTEXT("Auto", "Automatic");
}

int32 UNexoraGraphicsSubsystem::GuessLevel(const FString& Adapter, bool bIntegrated, int64 DedicatedMB)
{
	const FString A = Adapter.ToLower();
	if (A.Contains(TEXT("basic")) || A.Contains(TEXT("remote")) || A.Contains(TEXT("warp")))
	{
		return 0;
	}
	// Intel's integrated chips report as discrete on some drivers: go by the name and the memory too.
	const bool bIntelIntegrated = A.Contains(TEXT("intel")) && !A.Contains(TEXT("arc"));
	if (bIntegrated || bIntelIntegrated || DedicatedMB < 1500)
	{
		return 0;
	}
	if (DedicatedMB < 3500)
	{
		return 1;
	}
	return DedicatedMB < 7500 ? 2 : 3;
}

int32 UNexoraGraphicsSubsystem::Judge(float AverageFrameMs, float BusyMs, int32 InLevel, int32 InHighest)
{
	if (AverageFrameMs > GfxTargetMs)
	{
		return -1;
	}
	// No measurement (0) is not headroom.
	return BusyMs > 0.5f && BusyMs < GfxHeadroomMs && InLevel < InHighest ? 1 : 0;
}

void UNexoraGraphicsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!FApp::CanEverRender())
	{
		return;
	}
	SettingsHandle = UNexoraUserSettings::OnChanged().AddUObject(this, &UNexoraGraphicsSubsystem::OnSettingsChanged);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UNexoraGraphicsSubsystem::Tick), 0.f);
	OnSettingsChanged();
}

void UNexoraGraphicsSubsystem::Deinitialize()
{
	UNexoraUserSettings::OnChanged().Remove(SettingsHandle);
	FTSTicker::RemoveTicker(TickHandle);
	Super::Deinitialize();
}

void UNexoraGraphicsSubsystem::OnSettingsChanged()
{
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	int32 Wanted = S ? S->GraphicsQuality : -1;
	int32 Forced = -1;
	if (FParse::Value(FCommandLine::Get(), TEXT("NexoraGraphics="), Forced) && Forced >= 0)
	{
		Wanted = FMath::Min(Forced, GfxLevels - 1);
	}
	const bool bNowAuto = Wanted < 0;
	if (bNowAuto)
	{
		if (Level < 0 || !bAuto)
		{
			FTextureMemoryStats Mem;
			RHIGetTextureMemoryStats(Mem);
			const int64 MB = Mem.DedicatedVideoMemory > 0 ? Mem.DedicatedVideoMemory / (1024 * 1024) : 0;
			const int32 Guess = GuessLevel(GRHIAdapterName, GRHIDeviceIsIntegrated, MB);
			bAuto = true;
			Apply(S && S->AutoGraphicsLevel >= 0 ? S->AutoGraphicsLevel : Guess, TEXT("automatic"));
		}
		return;
	}
	bAuto = false;
	ResolutionScaleCut = 1.f;
	if (Wanted != Level)
	{
		Apply(Wanted, TEXT("chosen"));
	}
}

void UNexoraGraphicsSubsystem::Apply(int32 NewLevel, const TCHAR* Why)
{
	Level = FMath::Clamp(NewLevel, 0, GfxLevels - 1);
	// Anti-aliasing: FXAA, FXAA, TAA, TSR.
	SetCVar(TEXT("r.AntiAliasingMethod"), Level >= 3 ? 4.f : Level == 2 ? 2.f : 1.f);
	const bool bLumen = Level >= 3;
	SetCVar(TEXT("r.DynamicGlobalIlluminationMethod"), bLumen ? 1.f : 0.f);
	SetCVar(TEXT("r.ReflectionMethod"), bLumen ? 1.f : Level >= 2 ? 2.f : 0.f);
	SetCVar(TEXT("r.Shadow.Virtual.Enable"), Level >= 3 ? 1.f : 0.f);
	SetCVar(TEXT("r.ShadowQuality"), Level == 0 ? 3.f : Level == 1 ? 4.f : 5.f);
	SetCVar(TEXT("r.Shadow.MaxResolution"), Level == 0 ? 1024.f : 2048.f);
	SetCVar(TEXT("r.AmbientOcclusionLevels"), Level <= 1 ? 0.f : 2.f);
	SetCVar(TEXT("r.MotionBlurQuality"), Level <= 1 ? 0.f : 3.f);
	SetCVar(TEXT("r.BloomQuality"), Level == 0 ? 2.f : 4.f);
	SetCVar(TEXT("r.VolumetricFog"), Level <= 1 ? 0.f : 1.f);
	SetCVar(TEXT("r.SSR.Quality"), Level <= 1 ? 0.f : 2.f);
	SetCVar(TEXT("r.DepthOfFieldQuality"), Level <= 1 ? 0.f : 2.f);
	SetCVar(TEXT("r.LensFlareQuality"), Level == 0 ? 0.f : 2.f);
	SetCVar(TEXT("r.MaxAnisotropy"), Level == 0 ? 2.f : Level == 1 ? 4.f : 8.f);
	// Leave the processor some room for the camera and the voice: 60 pictures a second are enough.
	SetCVar(TEXT("t.MaxFPS"), 60.f);
	SetCVar(TEXT("r.GTSyncType"), 0.f);
	SetCVar(TEXT("r.OneFrameThreadLag"), 1.f);
	UpdateResolution(true);
	SumMs = SumBusyMs = 0.0;
	Frames = GoodWindows = 0;
	SettleUntil = FPlatformTime::Seconds() + 3.0; // switching compiles shaders: do not judge those frames
	UE_LOG(LogNexora, Display, TEXT("Graphics: %s (%s), %s, rendering at %.0f %%"), LevelName(Level), Why, *GRHIAdapterName, LastScreenPercentage);
}

void UNexoraGraphicsSubsystem::UpdateResolution(bool bForce)
{
	int32 H = 1080;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport && GEngine->GameViewport->Viewport->GetSizeXY().Y > 100)
	{
		H = GEngine->GameViewport->Viewport->GetSizeXY().Y;
	}
	const float Percent = FMath::Clamp(100.f * GfxHeight[Level] * ResolutionScaleCut / H, 35.f, 100.f);
	if (bForce || FMath::Abs(Percent - LastScreenPercentage) > 1.f)
	{
		LastScreenPercentage = Percent;
		SetCVar(TEXT("r.ScreenPercentage"), Percent);
	}
}

bool UNexoraGraphicsSubsystem::Tick(float)
{
	const double Now = FPlatformTime::Seconds();
	const double Ms = (Now - LastTime) * 1000.0;
	LastTime = Now;
	if (Level < 0)
	{
		return true;
	}
	UpdateResolution(false); // the window may have been resized
	if (!bAuto || Ms > 250.0 || Now < SettleUntil)
	{
		return true; // a loading hitch says nothing about the picture quality
	}
	const double Busy = FPlatformTime::ToMilliseconds(FMath::Max3(GGameThreadTime, GRenderThreadTime, RHIGetGPUFrameCycles()));
	SumMs += Ms;
	SumBusyMs += Busy;
	++Frames;
	if (SumMs < GfxWindowSeconds * 1000.0 || Frames < 5)
	{
		return true;
	}
	const float Avg = static_cast<float>(SumMs / Frames);
	const float AvgBusy = static_cast<float>(SumBusyMs / Frames);
	SumMs = SumBusyMs = 0.0;
	Frames = 0;
	const int32 Step = Judge(Avg, AvgBusy, Level, HighestAllowed);
	if (Step < 0)
	{
		GoodWindows = 0;
		if (Level > 0)
		{
			HighestAllowed = Level - 1; // it was too slow once: never try it again in this run
			Apply(Level - 1, *FString::Printf(TEXT("automatic, %.0f ms per frame"), Avg));
		}
		else if (ResolutionScaleCut > 0.62f)
		{
			ResolutionScaleCut = FMath::Max(0.6f, ResolutionScaleCut - 0.15f);
			Apply(0, *FString::Printf(TEXT("automatic, smaller picture, %.0f ms per frame"), Avg));
		}
		else
		{
			return true;
		}
	}
	else if (Step > 0 && ++GoodWindows >= 4)
	{
		Apply(Level + 1, TEXT("automatic, plenty of headroom"));
	}
	else
	{
		return true;
	}
	if (UNexoraUserSettings* S = UNexoraUserSettings::Get(); S && S->AutoGraphicsLevel != Level)
	{
		S->AutoGraphicsLevel = Level;
		S->SaveSettings();
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
