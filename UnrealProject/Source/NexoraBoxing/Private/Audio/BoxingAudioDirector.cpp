// Copyright Nexora project.
#include "Audio/BoxingAudioDirector.h"

#include "Characters/NexoraOpponentBoxer.h"
#include "Combat/BoxingCombatSubsystem.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "NexoraLog.h"
#include "NexoraTime.h"
#include "Settings/NexoraUserSettings.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "UI/NexoraFrontEnd.h"
#include "Engine/GameInstance.h"

namespace
{
	const TCHAR* AudioRoot = TEXT("/Game/Nexora/Audio");

	/** Asset base names per cue; numbered variants _01.._NN are loaded until one is missing. */
	const TCHAR* CueAsset(EBoxingCue Cue)
	{
		switch (Cue)
		{
		case EBoxingCue::PunchLand: return TEXT("Sfx/SFX_PunchLand");
		case EBoxingCue::PunchCounter: return TEXT("Sfx/SFX_PunchCounter");
		case EBoxingCue::PunchBlocked: return TEXT("Sfx/SFX_PunchBlocked");
		case EBoxingCue::PlayerHit: return TEXT("Sfx/SFX_PlayerHit");
		case EBoxingCue::PlayerBlock: return TEXT("Sfx/SFX_PlayerBlock");
		case EBoxingCue::Whoosh: return TEXT("Sfx/SFX_Whoosh");
		case EBoxingCue::StepIn: return TEXT("Sfx/SFX_StepIn");
		case EBoxingCue::BellStart: return TEXT("Sfx/SFX_BellStart");
		case EBoxingCue::BellEnd: return TEXT("Sfx/SFX_BellEnd");
		case EBoxingCue::CountdownTick: return TEXT("Ui/UI_Tick");
		case EBoxingCue::GuardBreak: return TEXT("Sfx/SFX_GuardBreak");
		case EBoxingCue::Stagger: return TEXT("Sfx/SFX_Stagger");
		case EBoxingCue::UiMove: return TEXT("Ui/UI_Move");
		case EBoxingCue::UiSelect: return TEXT("Ui/UI_Select");
		case EBoxingCue::UiBack: return TEXT("Ui/UI_Back");
		default: return TEXT("");
		}
	}

	template <typename T>
	T* LoadAudio(const FString& Relative)
	{
		const FString Name = FPaths::GetBaseFilename(Relative);
		const FString Path = FString::Printf(TEXT("%s/%s.%s"), AudioRoot, *Relative, *Name);
		return LoadObject<T>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
}

bool UBoxingAudioDirector::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UBoxingAudioDirector::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UBoxingCombatSubsystem>();
	Super::Initialize(Collection);
	Model = FBoxingAudioDirectorModel(static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	LoadAssets();
	SettingsHandle = UNexoraUserSettings::OnChanged().AddUObject(this, &UBoxingAudioDirector::ApplyVolumes);
}

void UBoxingAudioDirector::LoadAssets()
{
	for (int32 C = 0; C < static_cast<int32>(EBoxingCue::Count); ++C)
	{
		const FString Base = CueAsset(static_cast<EBoxingCue>(C));
		CueSounds[C].Reset();
		if (Base.IsEmpty())
		{
			continue;
		}
		if (USoundBase* Single = LoadAudio<USoundBase>(Base))
		{
			CueSounds[C].Add(Single);
			LoadedSounds.Add(Single);
		}
		for (int32 V = 1; V <= 12; ++V)
		{
			USoundBase* S = LoadAudio<USoundBase>(FString::Printf(TEXT("%s_%02d"), *Base, V));
			if (!S)
			{
				break;
			}
			CueSounds[C].Add(S);
			LoadedSounds.Add(S);
		}
		Model.SetVariantCount(static_cast<EBoxingCue>(C), CueSounds[C].Num());
		Stats.VariantsLoaded += CueSounds[C].Num();
	}
	MusicCalm = LoadAudio<USoundBase>(TEXT("Music/MUS_Training"));
	MusicFight = LoadAudio<USoundBase>(TEXT("Music/MUS_Fight"));
	Ambience = LoadAudio<USoundBase>(TEXT("Ambience/AMB_Gym"));
	SettingsMix = LoadAudio<USoundMix>(TEXT("Mix/SCM_Settings"));
	DuckMix = LoadAudio<USoundMix>(TEXT("Mix/SCM_DialogueDuck"));
	for (const TCHAR* Name : { TEXT("SC_Master"), TEXT("SC_Music"), TEXT("SC_Ambience"), TEXT("SC_Dialogue"), TEXT("SC_Effects"), TEXT("SC_UI") })
	{
		if (USoundClass* SC = LoadAudio<USoundClass>(FString(TEXT("Mix/")) + Name))
		{
			Classes.Add(Name, SC);
		}
	}
	Stats.bMusicLoaded = MusicCalm && MusicFight;
	Stats.bAmbienceLoaded = Ambience != nullptr;
	Stats.bMixLoaded = SettingsMix && DuckMix && Classes.Num() == 6;

	// The ring: sounds at the opponent are placed in 3D, softly attenuated (he is 1-2 m away).
	RingAttenuation = NewObject<USoundAttenuation>(this);
	FSoundAttenuationSettings& A = RingAttenuation->Attenuation;
	A.bAttenuate = true;
	A.bSpatialize = true;
	A.AttenuationShape = EAttenuationShape::Sphere;
	A.AttenuationShapeExtents = FVector(250.f, 0.f, 0.f);
	A.FalloffDistance = 2500.f;
	A.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	A.StereoSpread = 60.f;
	UE_LOG(LogNexora, Log, TEXT("Audio: %d effect variants, music %s, ambience %s, mix %s."), Stats.VariantsLoaded,
		Stats.bMusicLoaded ? TEXT("yes") : TEXT("MISSING"), Stats.bAmbienceLoaded ? TEXT("yes") : TEXT("MISSING"),
		Stats.bMixLoaded ? TEXT("yes") : TEXT("MISSING"));
}

void UBoxingAudioDirector::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UBoxingCombatSubsystem* C = InWorld.GetSubsystem<UBoxingCombatSubsystem>())
	{
		Combat = C;
		C->OnCombatEvent.AddDynamic(this, &UBoxingAudioDirector::HandleCombatEvent);
	}
	if (UNexoraFrontEndSubsystem* F = InWorld.GetGameInstance() ? InWorld.GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>() : nullptr)
	{
		TWeakObjectPtr<UBoxingAudioDirector> Self = this;
		F->PlayUiSound = [Self](const TCHAR* Which) { if (Self.IsValid()) Self->PlayUi(Which); };
	}
	AmbienceComponent = StartLoop(Ambience, 1.f);
	// A game with its own soundtrack (Beat Pads) tags its game mode "NexoraOwnMusic": no gym music then.
	const AGameModeBase* Mode = InWorld.GetAuthGameMode();
	if (!(Mode && Mode->ActorHasTag(TEXT("NexoraOwnMusic"))))
	{
		CalmComponent = StartLoop(MusicCalm, 1.f);
		FightComponent = StartLoop(MusicFight, 0.f);
	}
	ApplyVolumes();
}

UAudioComponent* UBoxingAudioDirector::StartLoop(USoundBase* Sound, float Volume)
{
	if (!Sound || !GetWorld())
	{
		return nullptr;
	}
	UAudioComponent* C = UGameplayStatics::CreateSound2D(GetWorld(), Sound, 1.f, 1.f, 0.f, nullptr, false, false);
	if (C)
	{
		C->bIsUISound = true; // keep playing while the game is paused (menus), like music should
		C->SetVolumeMultiplier(FMath::Max(Volume, 0.001f));
		C->Play();
	}
	return C;
}

void UBoxingAudioDirector::Deinitialize()
{
	UNexoraUserSettings::OnChanged().Remove(SettingsHandle);
	if (UBoxingCombatSubsystem* C = Combat.Get())
	{
		C->OnCombatEvent.RemoveDynamic(this, &UBoxingAudioDirector::HandleCombatEvent);
	}
	for (UAudioComponent* C : { AmbienceComponent.Get(), CalmComponent.Get(), FightComponent.Get() })
	{
		if (C) C->Stop();
	}
	Super::Deinitialize();
}

TStatId UBoxingAudioDirector::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UBoxingAudioDirector, STATGROUP_Tickables);
}

void UBoxingAudioDirector::ApplyVolumes()
{
	UWorld* World = GetWorld();
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	if (!World || !SettingsMix || !S)
	{
		return;
	}
	if (!bSettingsMixPushed)
	{
		UGameplayStatics::PushSoundMixModifier(World, SettingsMix);
		bSettingsMixPushed = true;
	}
	// Each class gets master x its own slider; the classes are siblings under SC_Master.
	const TPair<const TCHAR*, float> Volumes[] = {
		{ TEXT("SC_Master"), 1.f },
		{ TEXT("SC_Music"), S->MasterVolume * S->MusicVolume },
		{ TEXT("SC_Ambience"), S->MasterVolume * S->AmbienceVolume },
		{ TEXT("SC_Dialogue"), S->MasterVolume * S->DialogueVolume * (S->bOpponentVoice ? 1.f : 0.f) },
		{ TEXT("SC_Effects"), S->MasterVolume * S->EffectsVolume },
		{ TEXT("SC_UI"), S->MasterVolume * S->UiVolume },
	};
	for (const auto& V : Volumes)
	{
		if (TObjectPtr<USoundClass>* SC = Classes.Find(V.Key))
		{
			UGameplayStatics::SetSoundMixClassOverride(World, SettingsMix, *SC, V.Value, 1.f, 0.2f, false);
		}
	}
}

void UBoxingAudioDirector::HandleCombatEvent(const FBoxingCombatEvent& Event)
{
	Model.OnCombatEvent(Event);
	PlayRequests();
}

void UBoxingAudioDirector::PlayUi(const TCHAR* Which)
{
	const FString W(Which);
	Model.PlayUi(W == TEXT("select") ? EBoxingCue::UiSelect : W == TEXT("back") ? EBoxingCue::UiBack : EBoxingCue::UiMove);
	++Stats.UiSounds;
	PlayRequests();
}

void UBoxingAudioDirector::PlayRequests()
{
	TArray<FBoxingCueRequest> Requests;
	Model.ConsumeRequests(Requests);
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	ANexoraOpponentBoxer* Opponent = nullptr;
	for (TActorIterator<ANexoraOpponentBoxer> It(World); It; ++It)
	{
		Opponent = *It;
		break;
	}
	for (const FBoxingCueRequest& R : Requests)
	{
		const TArray<USoundBase*>& Variants = CueSounds[static_cast<int32>(R.Cue)];
		if (!Variants.IsValidIndex(R.Variant) || !Variants[R.Variant])
		{
			++Stats.CuesMissing;
			continue;
		}
		USoundBase* Sound = Variants[R.Variant];
		const float Volume = FMath::Pow(10.f, R.VolumeDb / 20.f);
		if (R.Space == ECueSpace::Opponent && Opponent)
		{
			// Head height between him and the player: where gloves meet.
			const FVector Where = Opponent->GetActorLocation() + Opponent->GetActorForwardVector() * 35.f + FVector(0.f, 0.f, 150.f);
			UGameplayStatics::PlaySoundAtLocation(World, Sound, Where, Volume, R.Pitch, 0.f, RingAttenuation);
		}
		else
		{
			UGameplayStatics::PlaySound2D(World, Sound, Volume, R.Pitch, 0.f, nullptr, nullptr, R.Space == ECueSpace::Screen);
		}
		if (NexoraTime::CueLogEnabled())
		{
			UE_LOG(LogNexora, Display, TEXT("NEXORA_CUE frame=%llu sound=%s pitch=%.3f db=%.2f space=%d"), static_cast<unsigned long long>(GFrameCounter),
				*Sound->GetName(), R.Pitch, R.VolumeDb, static_cast<int32>(R.Space));
		}
		++Stats.CuesPlayed;
	}
}

void UBoxingAudioDirector::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const FBoxingCombatSnapshot Snap = Combat.IsValid() ? Combat->GetSnapshot() : FBoxingCombatSnapshot();
	bool bSpeaking = false;
	for (TActorIterator<ANexoraOpponentBoxer> It(GetWorld()); It; ++It)
	{
		bSpeaking = It->IsSpeaking();
		break;
	}
	Model.Tick(DeltaTime, Snap, bSpeaking);
	PlayRequests();
	if (Model.DuckStarted() && DuckMix && !bDuckPushed)
	{
		UGameplayStatics::PushSoundMixModifier(GetWorld(), DuckMix);
		bDuckPushed = true;
		++Stats.DuckPushes;
	}
	else if (Model.DuckEnded() && DuckMix && bDuckPushed)
	{
		UGameplayStatics::PopSoundMixModifier(GetWorld(), DuckMix);
		bDuckPushed = false;
		++Stats.DuckPops;
	}
	const float Scale = Model.GetMusicMasterScale();
	if (NexoraTime::CueLogEnabled())
	{
		// Music layer and level, when they change noticeably (a capture's soundtrack is rebuilt from these).
		const FIntVector Levels(FMath::RoundToInt(Model.GetCalmLayer() * Scale * 10.f), FMath::RoundToInt(Model.GetFightLayer() * Scale * 10.f),
			Model.IsDucking() ? 1 : 0);
		if (Levels != LoggedMusicLevels)
		{
			LoggedMusicLevels = Levels;
			UE_LOG(LogNexora, Display, TEXT("NEXORA_CUE frame=%llu music calm=%.1f fight=%.1f duck=%d"), static_cast<unsigned long long>(GFrameCounter),
				Levels.X / 10.f, Levels.Y / 10.f, Levels.Z);
		}
	}
	if (CalmComponent) CalmComponent->SetVolumeMultiplier(FMath::Max(0.001f, Model.GetCalmLayer() * Scale));
	if (FightComponent) FightComponent->SetVolumeMultiplier(FMath::Max(0.001f, Model.GetFightLayer() * Scale));
	// The room recedes a little while a round is on: attention on the fight.
	if (AmbienceComponent) AmbienceComponent->SetVolumeMultiplier(Snap.Phase == EBoxingSessionPhase::Fighting ? 0.8f : 1.f);
}
