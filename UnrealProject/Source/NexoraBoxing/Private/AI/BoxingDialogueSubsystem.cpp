// Copyright Nexora project.
#include "AI/BoxingDialogueSubsystem.h"

#include "Characters/NexoraOpponentBoxer.h"
#include "Game/NexoraBoxingGameMode.h"
#include "Combat/BoxingCombatSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "NexoraLog.h"
#include "NexoraTime.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "Voice/NexoraVoiceSubsystem.h"
#include "UI/NexoraFrontEnd.h"

namespace
{
	const TCHAR* OpponentPersonaId = TEXT("Opponent01");
	const TCHAR* VoiceAssetRoot = TEXT("/Game/Nexora/Audio/Voice/");

	const TCHAR* SourceName(EDialogueSource S)
	{
		switch (S)
		{
		case EDialogueSource::Scripted: return TEXT("scripted");
		case EDialogueSource::Generated: return TEXT("generated");
		case EDialogueSource::Fallback: return TEXT("fallback");
		}
		return TEXT("?");
	}

	/** Nexora.Say <text>: speak to the opponent from the console (tests, accessibility). */
	FAutoConsoleCommandWithWorldAndArgs GSayCommand(
		TEXT("Nexora.Say"),
		TEXT("Say something to the opponent, as if spoken into the microphone. Usage: Nexora.Say You're too slow!"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UBoxingDialogueSubsystem* D = World ? World->GetSubsystem<UBoxingDialogueSubsystem>() : nullptr)
			{
				D->SubmitTypedLine(FString::Join(Args, TEXT(" ")));
			}
		}));
}

bool UBoxingDialogueSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

double UBoxingDialogueSubsystem::Now() const
{
	// The frame clock: pacing and subtitle durations follow what is on screen.
	return NexoraTime::Now();
}

void UBoxingDialogueSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UBoxingCombatSubsystem>();
	Super::Initialize(Collection);
	FString Error;
	bPersonaLoaded = FNexoraPersona::Load(OpponentPersonaId, Persona, Error);
	if (!bPersonaLoaded)
	{
		UE_LOG(LogNexora, Error, TEXT("Dialogue: persona %s not loaded (%s); the opponent stays silent."), OpponentPersonaId, *Error);
	}
	else
	{
		if (!Error.IsEmpty())
		{
			UE_LOG(LogNexora, Warning, TEXT("Dialogue: %s"), *Error);
		}
		UE_LOG(LogNexora, Log, TEXT("Dialogue: persona %s (%s), %d lines, %d recorded takes."), *Persona.Id, *Persona.Name, Persona.Lines.Num(), Persona.Takes.Num());
	}
	Brain.Reset(bPersonaLoaded ? &Persona : nullptr, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	LoadVoiceTakes();
}

void UBoxingDialogueSubsystem::LoadVoiceTakes()
{
	if (!bPersonaLoaded)
	{
		return;
	}
	int32 Missing = 0;
	for (const TPair<FString, FNexoraVoiceTake>& Take : Persona.Takes)
	{
		const FString Name = FString::Printf(TEXT("VO_%s_%s"), *Persona.Id, *Take.Key);
		const FString Path = FString::Printf(TEXT("%s%s/%s.%s"), VoiceAssetRoot, *Persona.Id, *Name, *Name);
		if (USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Takes.Add(Take.Key, Wave);
		}
		else
		{
			++Missing;
		}
	}
	UE_LOG(LogNexora, Log, TEXT("Dialogue: %d recorded takes loaded%s."), Takes.Num(),
		Missing ? *FString::Printf(TEXT(", %d missing (those lines use synthesis or subtitles)"), Missing) : TEXT(""));
}

void UBoxingDialogueSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!Cast<ANexoraBoxingGameMode>(InWorld.GetAuthGameMode()))
	{
		// Another game runs in this world (the hub's drills, the quiz): no boxing talk.
		bActive = false;
		UE_LOG(LogNexora, Log, TEXT("Dialogue: inactive (not a boxing session)"));
		return;
	}
	if (UBoxingCombatSubsystem* C = InWorld.GetSubsystem<UBoxingCombatSubsystem>())
	{
		Combat = C;
		C->OnCombatEvent.AddDynamic(this, &UBoxingDialogueSubsystem::HandleCombatEvent);
	}
	if (UGameInstance* GI = InWorld.GetGameInstance())
	{
		if (UNexoraVoiceSubsystem* V = GI->GetSubsystem<UNexoraVoiceSubsystem>())
		{
			Voice = V;
			V->SetPersona(OpponentPersonaId);
			UtteranceHandle = V->OnUtterance.AddUObject(this, &UBoxingDialogueSubsystem::HandleUtterance);
			ReplyHandle = V->OnReply.AddUObject(this, &UBoxingDialogueSubsystem::HandleReply);
			SpeechHandle = V->OnSpeech.AddUObject(this, &UBoxingDialogueSubsystem::HandleSpeech);
		}
		if (UNexoraFrontEndSubsystem* F = GI->GetSubsystem<UNexoraFrontEndSubsystem>())
		{
			TypedHandle = F->OnTypedLine.AddUObject(this, &UBoxingDialogueSubsystem::SubmitTypedLine);
		}
	}
}

void UBoxingDialogueSubsystem::Deinitialize()
{
	if (UNexoraVoiceSubsystem* V = Voice.Get())
	{
		V->OnUtterance.Remove(UtteranceHandle);
		V->OnReply.Remove(ReplyHandle);
		V->OnSpeech.Remove(SpeechHandle);
	}
	if (UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		if (UNexoraFrontEndSubsystem* F = GI->GetSubsystem<UNexoraFrontEndSubsystem>())
		{
			F->OnTypedLine.Remove(TypedHandle);
		}
	}
	if (UBoxingCombatSubsystem* C = Combat.Get())
	{
		C->OnCombatEvent.RemoveDynamic(this, &UBoxingDialogueSubsystem::HandleCombatEvent);
	}
	Super::Deinitialize();
}

TStatId UBoxingDialogueSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UBoxingDialogueSubsystem, STATGROUP_Tickables);
}

ANexoraOpponentBoxer* UBoxingDialogueSubsystem::FindOpponent() const
{
	if (!Opponent.IsValid() && GetWorld())
	{
		for (TActorIterator<ANexoraOpponentBoxer> It(GetWorld()); It; ++It)
		{
			Opponent = *It;
			break;
		}
	}
	return Opponent.Get();
}

void UBoxingDialogueSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bActive)
	{
		return;
	}
	UBoxingCombatSubsystem* C = Combat.Get();
	const FBoxingCombatSnapshot Snap = C ? C->GetSnapshot() : FBoxingCombatSnapshot();
	const UNexoraVoiceSubsystem* V = Voice.Get();
	Brain.SetModelAvailable(V && V->CanGenerateReplies());
	Brain.Tick(Now(), Snap);
	ProcessOutputs();
	if (C)
	{
		C->SetOpponentTactics(Brain.GetTactics());
	}
	// Lines waiting for synthesized audio: show them without voice if it does not come.
	TArray<int32> Late;
	for (const TPair<int32, FWaitingLine>& W : WaitingSpeech)
	{
		if (Now() - W.Value.Asked > 3.5)
		{
			Late.Add(W.Key);
		}
	}
	for (int32 Id : Late)
	{
		const FBoxingDialogueLine Line = WaitingSpeech.FindChecked(Id).Line;
		WaitingSpeech.Remove(Id);
		if (UNexoraVoiceSubsystem* VS = Voice.Get())
		{
			VS->Cancel(Id);
		}
		PlayOnOpponent(Line, nullptr, TArray<uint8>(), 30, Line.Seconds);
	}
	const double T = Now();
	Subtitles.RemoveAll([T](const FNexoraSubtitle& S) { return T > S.End; });
}

void UBoxingDialogueSubsystem::HandleCombatEvent(const FBoxingCombatEvent& Event)
{
	Brain.OnCombatEvent(Event, Combat.IsValid() ? Combat->GetSnapshot() : FBoxingCombatSnapshot());
	ProcessOutputs();
}

void UBoxingDialogueSubsystem::HandleUtterance(const FNexoraUtterance& U)
{
	AddSubtitle(TEXT("YOU"), U.Text, true, 2.5f + U.Text.Len() / 25.f);
	Brain.SetModelAvailable(Voice.IsValid() && Voice->CanGenerateReplies());
	Brain.OnUtterance(U.Text, U.Confidence, U.bTyped, Combat.IsValid() ? Combat->GetSnapshot() : FBoxingCombatSnapshot());
	UE_LOG(LogNexora, Log, TEXT("Dialogue: \"%s\" -> %s"), *U.Text, *Brain.GetStats().LastIntent);
	ProcessOutputs();
}

void UBoxingDialogueSubsystem::SubmitTypedLine(const FString& Text)
{
	if (!bActive)
	{
		return;
	}
	if (UNexoraVoiceSubsystem* V = Voice.Get())
	{
		V->SubmitTypedLine(Text); // broadcasts back to HandleUtterance
		return;
	}
	FNexoraUtterance U;
	U.Text = Text.TrimStartAndEnd().Left(300);
	U.Confidence = 1.f;
	U.bTyped = true;
	if (!U.Text.IsEmpty())
	{
		HandleUtterance(U);
	}
}

void UBoxingDialogueSubsystem::HandleReply(int32 Id, bool bOk, const FString& TextOrReason, const FString& Action)
{
	int32 Token = 0;
	if (!ReplyTokens.RemoveAndCopyValue(Id, Token))
	{
		return;
	}
	if (bOk)
	{
		UE_LOG(LogNexora, Log, TEXT("Dialogue: model reply \"%s\" (action '%s')"), *TextOrReason, *Action);
	}
	Brain.OnReply(Token, bOk, TextOrReason, Action);
	ProcessOutputs();
}

void UBoxingDialogueSubsystem::HandleSpeech(const FNexoraSpeechChunk& Chunk)
{
	const float Seconds = Chunk.SampleRate > 0 ? static_cast<float>(Chunk.Pcm.Num() / 2) / Chunk.SampleRate : 0.f;
	// A later sentence of the line already playing: queue it behind the first.
	if (Chunk.Id == StreamingId && Chunk.Part > 0)
	{
		if (Chunk.Pcm.Num() > 0)
		{
			if (USoundWaveProcedural* Wave = Cast<USoundWaveProcedural>(CurrentSynth.Get()))
			{
				Wave->QueueAudio(Chunk.Pcm.GetData(), Chunk.Pcm.Num());
			}
			if (ANexoraOpponentBoxer* O = FindOpponent())
			{
				O->ExtendSpeech(NexoraSpeechAudio::ComputeEnvelope(Chunk.Pcm, Chunk.SampleRate, 30), Seconds);
			}
			CurrentEnds += Seconds;
			Brain.NoteSpeaking(Now(), static_cast<float>(CurrentEnds - Now()));
			for (FNexoraSubtitle& S : Subtitles)
			{
				if (!S.bPlayer) S.End += Seconds;
			}
		}
		if (Chunk.bFinal || Chunk.Pcm.Num() == 0)
		{
			StreamingId = 0;
		}
		return;
	}
	FWaitingLine Waiting;
	if (!WaitingSpeech.RemoveAndCopyValue(Chunk.Id, Waiting))
	{
		return;
	}
	if (Chunk.Pcm.Num() == 0)
	{
		UE_LOG(LogNexora, Log, TEXT("Dialogue: no synthesized voice (%s); subtitles only."), *Chunk.Reason);
		PlayOnOpponent(Waiting.Line, nullptr, TArray<uint8>(), 30, Waiting.Line.Seconds);
		return;
	}
	USoundWave* Wave = NexoraSpeechAudio::MakeSpeechWave(this, Chunk.Pcm, Chunk.SampleRate);
	CurrentSynth = Wave;
	StreamingId = Chunk.bFinal ? 0 : Chunk.Id;
	++AudioStats.SynthesizedPlayed;
	PlayOnOpponent(Waiting.Line, Wave, NexoraSpeechAudio::ComputeEnvelope(Chunk.Pcm, Chunk.SampleRate, 30), 30, Seconds);
	if (!Chunk.bFinal)
	{
		// Keep the subtitle up for the whole line, not just the first sentence.
		for (FNexoraSubtitle& S : Subtitles)
		{
			if (!S.bPlayer) S.End = FMath::Max(S.End, Now() + Waiting.Line.Seconds + 0.8);
		}
	}
}

void UBoxingDialogueSubsystem::ProcessOutputs()
{
	TArray<FBoxingDialogueOutput> Outs;
	Brain.ConsumeOutputs(Outs);
	UNexoraVoiceSubsystem* V = Voice.Get();
	UBoxingCombatSubsystem* C = Combat.Get();
	TArray<int32> Unsent;
	for (FBoxingDialogueOutput& O : Outs)
	{
		switch (O.Kind)
		{
		case FBoxingDialogueOutput::EKind::Speak:
			SpeakLine(O.Line);
			break;
		case FBoxingDialogueOutput::EKind::Generate:
		{
			const int32 Id = V ? V->RequestReply(O.Request) : 0;
			if (Id == 0)
			{
				Unsent.Add(O.Token); // answered with the scripted fallback below
				break;
			}
			ReplyTokens.Add(Id, O.Token);
			break;
		}
		case FBoxingDialogueOutput::EKind::Cancel:
			for (auto It = ReplyTokens.CreateIterator(); It; ++It)
			{
				if (It.Value() == O.Token)
				{
					if (V) V->Cancel(It.Key());
					It.RemoveCurrent();
				}
			}
			break;
		case FBoxingDialogueOutput::EKind::Command:
			if (!C)
			{
				break;
			}
			++AudioStats.CommandsApplied;
			UE_LOG(LogNexora, Log, TEXT("Dialogue: voice command %s"), NexoraDialogue::CommandName(O.Command));
			switch (O.Command)
			{
			case EVoiceCommand::Pause: C->SetCombatPaused(true); break;
			case EVoiceCommand::Resume: C->SetCombatPaused(false); break;
			case EVoiceCommand::Start: C->StartSession(); break;
			case EVoiceCommand::EndSession: C->FinishSession(); break;
			default: break;
			}
			break;
		}
	}
	for (int32 Token : Unsent)
	{
		Brain.OnReply(Token, false, TEXT("not available"), FString());
	}
	if (Unsent.Num() > 0)
	{
		ProcessOutputs();
	}
}

void UBoxingDialogueSubsystem::SpeakLine(const FBoxingDialogueLine& Line)
{
	// A more important line interrupts the current one; a less important one is skipped.
	const bool bBusy = Now() < CurrentEnds;
	if (bBusy && Line.Priority < CurrentPriority)
	{
		return;
	}
	if (Line.Source == EDialogueSource::Generated)
	{
		++AudioStats.GeneratedSpoken;
	}
	UE_LOG(LogNexora, Log, TEXT("Dialogue: %s says \"%s\" [%s, %s]"), *Persona.Name, *Line.Text, *Line.Trigger, SourceName(Line.Source));
	TObjectPtr<USoundWave>* Take = Line.LineId.IsEmpty() ? nullptr : Takes.Find(Line.LineId);
	UNexoraVoiceSubsystem* V = Voice.Get();
	const bool bVoiceOn = !V || V->IsVoiceEnabled();
	if (Take && *Take && bVoiceOn && !(bPreferSynthesis && V && V->CanSynthesize()))
	{
		const FNexoraVoiceTake* Info = Persona.FindTake(Line.LineId);
		++AudioStats.RecordedTakesPlayed;
		PlayOnOpponent(Line, *Take, Info ? Info->Envelope : TArray<uint8>(), Persona.EnvelopeFps, Info ? Info->DurationMs / 1000.f : Line.Seconds);
		return;
	}
	const int32 Id = V ? V->RequestSpeech(Line.Text, Line.Style) : 0;
	if (Id != 0)
	{
		WaitingSpeech.Add(Id, { Line, Now() });
		CurrentPriority = Line.Priority;
		CurrentEnds = Now() + 3.5 + Line.Seconds; // reserved while the audio is made
		return;
	}
	PlayOnOpponent(Line, nullptr, TArray<uint8>(), 30, Line.Seconds);
}

void UBoxingDialogueSubsystem::PlayOnOpponent(const FBoxingDialogueLine& Line, USoundBase* Sound, const TArray<uint8>& Envelope, int32 Fps, float Seconds)
{
	if (!Sound)
	{
		++AudioStats.SubtitleOnly;
	}
	AudioStats.LastLine = Line.Text;
	AudioStats.LastSource = SourceName(Line.Source);
	CurrentPriority = Line.Priority;
	CurrentEnds = Now() + Seconds;
	Brain.NoteSpeaking(Now(), Seconds);
	if (ANexoraOpponentBoxer* O = FindOpponent())
	{
		O->PlaySpeech(Sound, Envelope, Fps, Seconds);
	}
	if (NexoraTime::CueLogEnabled() && Sound)
	{
		UE_LOG(LogNexora, Display, TEXT("NEXORA_CUE frame=%llu voice=%s seconds=%.2f"), static_cast<unsigned long long>(GFrameCounter),
			Line.LineId.IsEmpty() ? TEXT("-") : *Line.LineId, Seconds);
	}
	FString Speaker, Rest;
	if (!Persona.Name.Split(TEXT(" "), &Speaker, &Rest))
	{
		Speaker = Persona.Name;
	}
	AddSubtitle(Speaker.IsEmpty() ? TEXT("OPPONENT") : Speaker.ToUpper(), Line.Text, false, FMath::Max(1.8f, Seconds + 0.8f));
}

void UBoxingDialogueSubsystem::AddSubtitle(const FString& Speaker, const FString& Text, bool bPlayer, float Seconds)
{
	// One caption per speaker: a new line replaces that speaker's previous one.
	Subtitles.RemoveAll([bPlayer](const FNexoraSubtitle& S) { return S.bPlayer == bPlayer; });
	FNexoraSubtitle S;
	S.Speaker = Speaker;
	S.Text = Text;
	S.bPlayer = bPlayer;
	S.Start = Now();
	S.End = S.Start + Seconds;
	Subtitles.Add(S);
}

TArray<FNexoraSubtitle> UBoxingDialogueSubsystem::GetSubtitles() const
{
	return Subtitles;
}
