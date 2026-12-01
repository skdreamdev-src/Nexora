// Copyright Nexora project.
#include "Combat/BoxingCombatModel.h"

namespace
{
	int32 HandIndex(EBoxingHand Hand) { return Hand == EBoxingHand::Left ? 0 : 1; }
}

FBoxingCombatModel::FBoxingCombatModel(const FBoxingCombatConfig& InConfig, int32 InSeed)
{
	Reset(InConfig, InSeed);
}

void FBoxingCombatModel::Reset(const FBoxingCombatConfig& InConfig, int32 InSeed)
{
	Config = InConfig;
	Config.OpponentIdleMaxSeconds = FMath::Max(Config.OpponentIdleMaxSeconds, Config.OpponentIdleMinSeconds);
	Config.OpponentGuardMaxSeconds = FMath::Max(Config.OpponentGuardMaxSeconds, Config.OpponentGuardMinSeconds);
	Random.Initialize(InSeed);
	PendingEvents.Reset();
	Now = 0.0;
	bPaused = false;
	Phase = EBoxingSessionPhase::NotStarted;
	PhaseDuration = PhaseRemaining = 0.f;
	Round = 0;
	Score = Combo = BestCombo = 0;
	bEndedEarly = false;
	PunchesThrown = PunchesLanded = PunchesBlocked = CounterHits = HitsTaken = StrikesBlocked = StrikesDodged = 0;
	ResetFighters();
}

void FBoxingCombatModel::ResetFighters()
{
	PlayerStamina = Config.PlayerMaxStamina;
	bGuard = false;
	NextPunchTime[0] = NextPunchTime[1] = Now;
	NextDodgeTime = Now;
	DodgeEndTime = -1.0;
	LastLandedTime = -1000.0;
	Combo = 0;
	OpponentStamina = Config.OpponentMaxStamina;
	GuardHitsTaken = 0;
	LastAttackStartTime = Now; // aggression clock restarts each round
	OpponentState = EOpponentCombatState::Idle;
	OpponentStateDuration = OpponentStateRemaining = Config.OpponentIdleMaxSeconds;
}

void FBoxingCombatModel::StartSession()
{
	const bool bWasPaused = bPaused;
	Reset(Config, Random.GetInitialSeed());
	if (bWasPaused)
	{
		// Reset() unpaused the fight; tell listeners.
		Emit(EBoxingEventType::PauseChanged).bFlag = false;
	}
	EnterPhase(EBoxingSessionPhase::Countdown, Config.CountdownSeconds);
	Emit(EBoxingEventType::CountdownStarted);
	if (Config.CountdownSeconds <= 0.f)
	{
		BeginRound(1);
	}
}

void FBoxingCombatModel::SetPaused(bool bInPaused)
{
	if (bPaused == bInPaused)
	{
		return;
	}
	bPaused = bInPaused;
	Emit(EBoxingEventType::PauseChanged).bFlag = bPaused;
}

void FBoxingCombatModel::EnterPhase(EBoxingSessionPhase NewPhase, float Duration)
{
	Phase = NewPhase;
	PhaseDuration = PhaseRemaining = FMath::Max(0.f, Duration);
}

void FBoxingCombatModel::BeginRound(int32 RoundNumber)
{
	Round = RoundNumber;
	const int32 KeepScore = Score;
	ResetFighters();
	Score = KeepScore;
	EnterOpponentState(EOpponentCombatState::Idle, IdleDuration());
	EnterPhase(EBoxingSessionPhase::Fighting, Config.RoundDurationSeconds);
	Emit(EBoxingEventType::RoundStarted);
}

void FBoxingCombatModel::EndRound()
{
	Emit(EBoxingEventType::RoundEnded);
	if (bGuard)
	{
		bGuard = false;
		Emit(EBoxingEventType::GuardChanged).bFlag = false;
	}
	DodgeEndTime = -1.0;
	Combo = 0;
	EnterOpponentState(EOpponentCombatState::Idle, 1000.f);
	if (Round >= Config.RoundCount)
	{
		EnterPhase(EBoxingSessionPhase::Finished, 0.f);
		Emit(EBoxingEventType::SessionFinished);
	}
	else
	{
		EnterPhase(EBoxingSessionPhase::RoundBreak, Config.BreakDurationSeconds);
	}
}

void FBoxingCombatModel::Tick(float DeltaSeconds)
{
	if (bPaused || DeltaSeconds <= 0.f)
	{
		return;
	}
	// Long steps are processed in slices so state machines never skip a state.
	// (Frame-hitch clamping is the caller's job: see UBoxingCombatSubsystem::Tick.)
	constexpr float MaxStep = 0.05f;
	float Left = DeltaSeconds;
	while (Left > KINDA_SMALL_NUMBER)
	{
		const float Dt = FMath::Min(Left, MaxStep);
		Left -= Dt;
		if (Phase == EBoxingSessionPhase::NotStarted || Phase == EBoxingSessionPhase::Finished)
		{
			Now += Dt;
			continue;
		}
		Now += Dt;
		PhaseRemaining -= Dt;
		switch (Phase)
		{
		case EBoxingSessionPhase::Countdown:
			if (PhaseRemaining <= 0.f)
			{
				BeginRound(1);
			}
			break;
		case EBoxingSessionPhase::Fighting:
			TickFighting(Dt);
			if (PhaseRemaining <= 0.f)
			{
				EndRound();
			}
			break;
		case EBoxingSessionPhase::RoundBreak:
			PlayerStamina = FMath::Min(Config.PlayerMaxStamina, PlayerStamina + Config.BreakStaminaRegenPerSecond * Dt);
			if (PhaseRemaining <= 0.f)
			{
				BeginRound(Round + 1);
			}
			break;
		default:
			break;
		}
	}
}

void FBoxingCombatModel::TickFighting(float Dt)
{
	const float Regen = Config.StaminaRegenPerSecond * (bGuard ? Config.GuardStaminaRegenMultiplier : 1.f);
	PlayerStamina = FMath::Min(Config.PlayerMaxStamina, PlayerStamina + Regen * Dt);
	TickOpponent(Dt);
}

void FBoxingCombatModel::TickOpponent(float Dt)
{
	if (OpponentState != EOpponentCombatState::Stunned)
	{
		OpponentStamina = FMath::Min(Config.OpponentMaxStamina, OpponentStamina + Config.OpponentStaminaRegenPerSecond * Dt);
	}
	OpponentStateRemaining -= Dt;

	// Aggression clock: an idle or covering opponent always fires back eventually.
	const bool bCanStartAttack = OpponentState == EOpponentCombatState::Idle || OpponentState == EOpponentCombatState::Guarding;
	if (bCanStartAttack && Now - LastAttackStartTime >= Config.MaxAttackGapSeconds * Tactics.AttackGap)
	{
		GuardHitsTaken = 0;
		StartOpponentAttack();
		return;
	}
	if (OpponentStateRemaining > 0.f)
	{
		return;
	}
	switch (OpponentState)
	{
	case EOpponentCombatState::Idle:
		ChooseNextOpponentAction();
		break;
	case EOpponentCombatState::Guarding:
		GuardHitsTaken = 0;
		if (Random.FRand() < FMath::Min(0.95f, Config.OpponentRetaliateChance * Tactics.Retaliate))
		{
			StartOpponentAttack();
		}
		else
		{
			EnterOpponentState(EOpponentCombatState::Idle, IdleDuration());
		}
		break;
	case EOpponentCombatState::WindUp:
		ResolveIncomingStrike();
		EnterOpponentState(EOpponentCombatState::Striking, Config.OpponentStrikeSeconds);
		break;
	case EOpponentCombatState::Striking:
		EnterOpponentState(EOpponentCombatState::Recovering, Config.OpponentRecoverSeconds);
		break;
	case EOpponentCombatState::Recovering:
		EnterOpponentState(EOpponentCombatState::Idle, IdleDuration());
		break;
	case EOpponentCombatState::Stunned:
		OpponentStamina = Config.OpponentMaxStamina * Config.StunRecoverStaminaFraction;
		Emit(EBoxingEventType::OpponentRecovered);
		EnterOpponentState(EOpponentCombatState::Guarding, Config.OpponentGuardMinSeconds);
		break;
	}
}

void FBoxingCombatModel::ChooseNextOpponentAction()
{
	const float Roll = Random.FRand();
	const float AttackChance = FMath::Min(0.95f, Config.OpponentAttackChance * Tactics.AttackChance);
	const float GuardChance = FMath::Min(1.f - AttackChance, Config.OpponentGuardChance * Tactics.GuardChance);
	if (Roll < AttackChance)
	{
		StartOpponentAttack();
	}
	else if (Roll < AttackChance + GuardChance)
	{
		GuardHitsTaken = 0;
		EnterOpponentState(EOpponentCombatState::Guarding, RandRange(Config.OpponentGuardMinSeconds, Config.OpponentGuardMaxSeconds));
	}
	else
	{
		EnterOpponentState(EOpponentCombatState::Idle, IdleDuration());
	}
}

void FBoxingCombatModel::StartOpponentAttack()
{
	LastAttackStartTime = Now;
	EnterOpponentState(EOpponentCombatState::WindUp, WindUpDuration());
	Emit(EBoxingEventType::OpponentWindUp);
}

void FBoxingCombatModel::ResolveIncomingStrike()
{
	if (DodgeEndTime >= Now)
	{
		++StrikesDodged;
		Score += Config.DodgePoints;
		FBoxingCombatEvent& E = Emit(EBoxingEventType::PlayerDodged);
		E.Points = Config.DodgePoints;
		E.DodgeDirection = LastDodgeDirection;
	}
	else if (bGuard)
	{
		++StrikesBlocked;
		PlayerStamina = FMath::Max(0.f, PlayerStamina - Config.GuardedHitStaminaLoss);
		Emit(EBoxingEventType::PlayerBlocked);
	}
	else
	{
		++HitsTaken;
		Combo = 0;
		PlayerStamina = FMath::Max(0.f, PlayerStamina - Config.IncomingHitStaminaLoss);
		Emit(EBoxingEventType::PlayerHit);
	}
}

EBoxingRejectReason FBoxingCombatModel::ThrowPunch(EBoxingHand Hand)
{
	EBoxingRejectReason Reason = EBoxingRejectReason::None;
	const int32 H = HandIndex(Hand);
	if (bPaused)
	{
		Reason = EBoxingRejectReason::Paused;
	}
	else if (Phase != EBoxingSessionPhase::Fighting)
	{
		Reason = EBoxingRejectReason::NotFighting;
	}
	else if (Now < NextPunchTime[H])
	{
		Reason = EBoxingRejectReason::Cooldown;
	}
	else if (PlayerStamina < Config.PunchStaminaCost)
	{
		Reason = EBoxingRejectReason::Stamina;
	}
	if (Reason != EBoxingRejectReason::None)
	{
		FBoxingCombatEvent& E = Emit(EBoxingEventType::PunchRejected);
		E.Hand = Hand;
		E.RejectReason = Reason;
		return Reason;
	}

	NextPunchTime[H] = Now + Config.PunchCooldownSeconds;
	PlayerStamina -= Config.PunchStaminaCost;
	++PunchesThrown;

	// Early in a wind-up the opponent's other hand still covers: only a punch in the
	// late part of the wind-up is a counter. (Without this, steady punching would
	// interrupt every attack and the opponent could never land one.)
	const float WindUpProgress = 1.f - OpponentStateRemaining / FMath::Max(0.01f, OpponentStateDuration);
	const bool bCoveredWindUp = OpponentState == EOpponentCombatState::WindUp && WindUpProgress < 1.f - Config.CounterWindowFraction;

	if (OpponentState == EOpponentCombatState::Guarding || bCoveredWindUp)
	{
		++PunchesBlocked;
		Combo = 0;
		Score += Config.BlockedPoints;
		FBoxingCombatEvent& E = Emit(EBoxingEventType::PunchBlocked);
		E.Hand = Hand;
		E.Points = Config.BlockedPoints;
		if (!bCoveredWindUp && ++GuardHitsTaken >= Config.GuardBreakHits)
		{
			GuardHitsTaken = 0;
			Emit(EBoxingEventType::OpponentGuardBroken);
			EnterOpponentState(EOpponentCombatState::Recovering, Config.OpponentRecoverSeconds);
		}
		return EBoxingRejectReason::None;
	}

	const bool bCounter = OpponentState == EOpponentCombatState::WindUp || OpponentState == EOpponentCombatState::Recovering;
	Combo = (Now - LastLandedTime <= Config.ComboWindowSeconds) ? Combo + 1 : 1;
	BestCombo = FMath::Max(BestCombo, Combo);
	LastLandedTime = Now;
	++PunchesLanded;

	const int32 Points = (bCounter ? Config.CounterPoints : Config.HitPoints) + (Combo - 1) * Config.ComboBonusPerHit;
	Score += Points;
	FBoxingCombatEvent& E = Emit(bCounter ? EBoxingEventType::PunchCounter : EBoxingEventType::PunchLanded);
	E.Hand = Hand;
	E.Points = Points;
	E.Combo = Combo;

	if (bCounter)
	{
		++CounterHits;
		const bool bInterruptedWindUp = OpponentState == EOpponentCombatState::WindUp;
		DamageOpponent(Config.CounterDamage);
		if (bInterruptedWindUp && OpponentState != EOpponentCombatState::Stunned)
		{
			EnterOpponentState(EOpponentCombatState::Recovering, Config.InterruptedRecoverSeconds);
		}
	}
	else
	{
		DamageOpponent(Config.HitDamage);
		if (OpponentState == EOpponentCombatState::Idle && Random.FRand() < Config.OpponentReactGuardChance)
		{
			GuardHitsTaken = 0;
			EnterOpponentState(EOpponentCombatState::Guarding, RandRange(Config.OpponentGuardMinSeconds, Config.OpponentGuardMaxSeconds));
		}
	}
	return EBoxingRejectReason::None;
}

void FBoxingCombatModel::DamageOpponent(float Amount)
{
	if (OpponentState == EOpponentCombatState::Stunned)
	{
		return;
	}
	OpponentStamina = FMath::Max(0.f, OpponentStamina - Amount);
	if (OpponentStamina <= 0.f)
	{
		Emit(EBoxingEventType::OpponentStunned);
		EnterOpponentState(EOpponentCombatState::Stunned, Config.StunDurationSeconds);
	}
}

void FBoxingCombatModel::SetGuard(bool bActive)
{
	if (bGuard == bActive)
	{
		return;
	}
	// Releasing guard is always allowed; raising it needs a live round.
	if (bActive && (bPaused || Phase != EBoxingSessionPhase::Fighting))
	{
		return;
	}
	bGuard = bActive;
	Emit(EBoxingEventType::GuardChanged).bFlag = bGuard;
}

EBoxingRejectReason FBoxingCombatModel::Dodge(EBoxingDodgeDirection Direction)
{
	EBoxingRejectReason Reason = EBoxingRejectReason::None;
	if (bPaused)
	{
		Reason = EBoxingRejectReason::Paused;
	}
	else if (Phase != EBoxingSessionPhase::Fighting)
	{
		Reason = EBoxingRejectReason::NotFighting;
	}
	else if (Now < NextDodgeTime)
	{
		Reason = EBoxingRejectReason::Cooldown;
	}
	if (Reason != EBoxingRejectReason::None)
	{
		FBoxingCombatEvent& E = Emit(EBoxingEventType::DodgeRejected);
		E.DodgeDirection = Direction;
		E.RejectReason = Reason;
		return Reason;
	}
	NextDodgeTime = Now + Config.DodgeCooldownSeconds;
	DodgeEndTime = Now + Config.DodgeDurationSeconds;
	LastDodgeDirection = Direction;
	Emit(EBoxingEventType::DodgeStarted).DodgeDirection = Direction;
	return EBoxingRejectReason::None;
}

void FBoxingCombatModel::EnterOpponentState(EOpponentCombatState State, float Duration)
{
	OpponentState = State;
	OpponentStateDuration = OpponentStateRemaining = FMath::Max(0.01f, Duration);
}

void FBoxingCombatModel::ForceOpponentState(EOpponentCombatState State, float DurationSeconds)
{
	EnterOpponentState(State, DurationSeconds);
}

FBoxingCombatEvent& FBoxingCombatModel::Emit(EBoxingEventType Type)
{
	FBoxingCombatEvent& E = PendingEvents.AddDefaulted_GetRef();
	E.Type = Type;
	E.Round = Round;
	E.TimeSeconds = Now;
	return E;
}

float FBoxingCombatModel::IdleDuration()
{
	return RandRange(Config.OpponentIdleMinSeconds, Config.OpponentIdleMaxSeconds) * Tactics.IdleTime;
}

void FBoxingCombatModel::FinishSession()
{
	if (Phase == EBoxingSessionPhase::NotStarted || Phase == EBoxingSessionPhase::Finished)
	{
		return;
	}
	if (bPaused)
	{
		bPaused = false;
		Emit(EBoxingEventType::PauseChanged).bFlag = false;
	}
	if (bGuard)
	{
		bGuard = false;
		Emit(EBoxingEventType::GuardChanged).bFlag = false;
	}
	DodgeEndTime = -1.0;
	Combo = 0;
	bEndedEarly = true;
	EnterOpponentState(EOpponentCombatState::Idle, 1000.f);
	EnterPhase(EBoxingSessionPhase::Finished, 0.f);
	Emit(EBoxingEventType::SessionFinished);
}

float FBoxingCombatModel::RandRange(float Min, float Max)
{
	return Min + (Max - Min) * Random.FRand();
}

void FBoxingCombatModel::ConsumeEvents(TArray<FBoxingCombatEvent>& Out)
{
	Out.Append(PendingEvents);
	PendingEvents.Reset();
}

FBoxingCombatSnapshot FBoxingCombatModel::MakeSnapshot() const
{
	FBoxingCombatSnapshot S;
	S.Phase = Phase;
	S.bPaused = bPaused;
	S.Round = Round;
	S.RoundCount = Config.RoundCount;
	S.PhaseTimeRemaining = FMath::Max(0.f, PhaseRemaining);
	S.TimeSeconds = Now;
	S.Score = Score;
	S.Combo = (Now - LastLandedTime <= Config.ComboWindowSeconds) ? Combo : 0;
	S.BestCombo = BestCombo;
	S.PlayerStamina = PlayerStamina;
	S.PlayerMaxStamina = Config.PlayerMaxStamina;
	S.bGuardActive = bGuard;
	S.bDodging = DodgeEndTime >= Now;
	S.DodgeDirection = LastDodgeDirection;
	S.DodgeProgress = S.bDodging
		? FMath::Clamp(1.f - static_cast<float>((DodgeEndTime - Now) / FMath::Max(0.01f, Config.DodgeDurationSeconds)), 0.f, 1.f)
		: 0.f;
	S.OpponentStamina = OpponentStamina;
	S.OpponentMaxStamina = Config.OpponentMaxStamina;
	S.OpponentState = OpponentState;
	S.OpponentStateProgress = FMath::Clamp(1.f - OpponentStateRemaining / FMath::Max(0.01f, OpponentStateDuration), 0.f, 1.f);
	S.PunchesThrown = PunchesThrown;
	S.PunchesLanded = PunchesLanded;
	S.PunchesBlocked = PunchesBlocked;
	S.CounterHits = CounterHits;
	S.HitsTaken = HitsTaken;
	S.StrikesBlocked = StrikesBlocked;
	S.StrikesDodged = StrikesDodged;
	S.Tactics = Tactics;
	S.OpponentWindUpSeconds = WindUpDuration();
	S.bEndedEarly = bEndedEarly;
	return S;
}
