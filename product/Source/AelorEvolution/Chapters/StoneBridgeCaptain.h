#pragma once

#include "Chapters/Ch02_Meadow.h"
#include "StoneBridgeCaptain.generated.h"

UCLASS()
class AAelorStoneBridgeCaptain : public AAelorMeadowGuard
{
    GENERATED_BODY()
public:
    AAelorStoneBridgeCaptain();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual bool IsRecovering() const override;
    virtual void LoseAttackTarget() override;
    virtual bool TryWindup(APawn& Target) override;
    virtual bool ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage) override;
    virtual bool ReceiveHeavyStrike(AAelorOpeningPawn& Attacker, int32 Damage) override;
    virtual bool ReceiveElement(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger) override;
    virtual bool BlocksStrikeFrom(const FVector& Origin) const override;
    virtual bool IsBridgeCaptain() const override { return true; }
    virtual bool IsGuardian() const { return false; }
    virtual FText EncounterName() const { return NSLOCTEXT("AelorMeadow", "Captain", "Stone Bridge Captain"); }
    bool IsReady() const;
    void PlayEncounterReveal();
    void UpdateEncounterReveal(float Elapsed);
    void ArmAfterIntro();
    static constexpr int32 MaxHealth = 238;

private:
    bool ReceiveTechniqueDamage(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger);
    void UpdateLocomotionPose(float Speed) override;
    enum class EPhase : uint8 { Intro, Guard, Sweep, ReadyCharge, Charge, Recovery };
    void Recover(double Now, double Seconds, const TCHAR* Outcome);
    void StepCharge(float Delta, double Now);
    void SetShockWarning(bool bVisible);
    bool HitPlayer(APawn& Target, int32 Damage);
    bool SweepReaches(const APawn& Target) const;
    EPhase Phase = EPhase::Intro;
    double PhaseEnd = 0.;
    double StaggerImmuneUntil = 0.;
    FVector ChargeFacing = FVector::ForwardVector;
    FVector ChargeOrigin = FVector::ZeroVector;
    TWeakObjectPtr<APawn> AttackVictim;
    UPROPERTY() TObjectPtr<UAnimSequence> ChargeClip;
    UPROPERTY() TObjectPtr<UAnimSequence> ChargeTellClip;
    double GuardianMeshFloor = -110.;
    UPROPERTY() TObjectPtr<class UDecalComponent> ShockDecal;
    UPROPERTY() TObjectPtr<class USoundAttenuation> GuardianWarningAttenuation;
};

UCLASS()
class AAelorCorruptedGuardian : public AAelorStoneBridgeCaptain
{
    GENERATED_BODY()
public:
    virtual bool IsGuardian() const override { return true; }
    virtual FText EncounterName() const override { return NSLOCTEXT("AelorMeadow", "Guardian", "Corrupted Guardian"); }
};
