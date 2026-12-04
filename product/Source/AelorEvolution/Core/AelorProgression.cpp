#include "Chapters/Ch01_Village.h"

#define LOCTEXT_NAMESPACE "AelorProgression"
TConstArrayView<FAelorSkill> AelorSkills()
{
    static const FAelorSkill Skills[] = {
        {EAelorSkill::Whirlwind, 2, 5, 1, EKeys::Z, TEXT("T_Whirlwind"), LOCTEXT("Whirlwind", "Whirlwind Slash"),
            LOCTEXT("WhirlwindDesc", "Spin through three sweeping cuts with the equipped sword."), 6.f},
        {EAelorSkill::Cleave, 4, 10, 2, EKeys::X, TEXT("T_HeavyCleave"), LOCTEXT("Cleave", "Heavy Cleave"),
            LOCTEXT("CleaveDesc", "Wind up a heavy sword strike that breaks a raised guard."), 8.f},
        {EAelorSkill::Pierce, 1, 15, 3, EKeys::Q, TEXT("T_ArrowIcon"), LOCTEXT("Pierce", "Precision Pierce"),
            LOCTEXT("PierceDesc", "While aiming, hold and release to pierce lined-up foes. Cover and shields stop the arrow."), 7.f},
        {EAelorSkill::Fire, 8, 20, 4, EKeys::V, TEXT("/Game/UI/Texture/T_UI_Skill_FireBall"), LOCTEXT("Fire", "Fire I"),
            LOCTEXT("FireDesc", "Launch a firebolt that burns its target. Reapplication refreshes the burn."), 3.5f},
        {EAelorSkill::Lightning, 16, 25, 5, EKeys::B, TEXT("/Game/FreeGameIconSampler/Scale128/fantasy/T_lantern"), LOCTEXT("Lightning", "Lightning I"),
            LOCTEXT("LightningDesc", "Strike one visible foe near the center of your view."), 9.f},
    };
    return MakeArrayView(Skills);
}

const FAelorSkill& AelorSkill(EAelorSkill Id)
{
    return AelorSkills()[static_cast<int32>(Id)];
}

int32 FOpeningState::SpentSkillPoints() const
{
    int32 Spent = 0;
    for (const FAelorSkill& Skill : AelorSkills())
        if (Knows(Skill.Id)) Spent += Skill.Cost;
    return Spent;
}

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
    SkillPoints = Level - 1 - SpentSkillPoints();
}

bool FOpeningState::HasValidProgression() const
{
    int32 KnownMask = 0;
    for (const FAelorSkill& Skill : AelorSkills())
    {
        KnownMask |= Skill.SaveBit;
        if (Knows(Skill.Id) && Level < Skill.Level) return false;
    }
    return XP >= 0 && Level >= 1 && Level <= MaxLevel && XP >= XPForLevel(Level) &&
        (Level == MaxLevel || XP < XPForLevel(Level + 1)) && (ActiveSkills & ~KnownMask) == 0 &&
        SkillPoints >= 0 && SkillPoints == Level - 1 - SpentSkillPoints();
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

#undef LOCTEXT_NAMESPACE
