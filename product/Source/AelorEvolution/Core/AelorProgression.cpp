#include "Chapters/Ch01_Village.h"

int32 FOpeningState::XPForLevel(int32 TargetLevel)
{
    int32 Total = 0;
    for (int32 At = 1; At < FMath::Min(TargetLevel, MaxLevel); ++At)
        Total += 100 + 25 * At + 5 * At * At;
    return Total;
}

void FOpeningState::RecalculateProgression()
{
    Level = 1;
    for (int32 At = 1, Threshold = 0; At < MaxLevel; ++At)
    {
        Threshold += 100 + 25 * At + 5 * At * At;
        if (XP < Threshold) break;
        ++Level;
    }
    SkillPoints = Level - 1 - (KnowsPierce() ? PierceCost : 0);
}

bool FOpeningState::HasValidProgression() const
{
    return XP >= 0 && Level >= 1 && Level <= MaxLevel && XP >= XPForLevel(Level) &&
        (Level == MaxLevel || XP < XPForLevel(Level + 1)) &&
        (ActiveSkills & ~PrecisionPierce) == 0 && (!KnowsPierce() || Level >= PierceLevel) &&
        SkillPoints == Level - 1 - (KnowsPierce() ? PierceCost : 0);
}

void AAelorOpeningController::AwardExperience(int32 Amount)
{
    const int32 Gain = FMath::Clamp(FOpeningState::XPForLevel(FOpeningState::MaxLevel) - State.XP, 0, Amount);
    if (Gain <= 0) return;
    const int32 PreviousLevel = State.Level;
    State.XP += Gain;
    State.RecalculateProgression();
    OnProgressionAward.Broadcast(Gain, State.Level - PreviousLevel);
    OnStateChanged.Broadcast();
}
