#pragma once

#include "Chapters/Ch02_Meadow.h"
#include "MeadowWyvern.generated.h"

class UDecalComponent;
class UNiagaraSystem;
class USoundAttenuation;

UCLASS()
class AAelorMeadowWyvern : public AAelorMeadowGuard
{
    GENERATED_BODY()

public:
    AAelorMeadowWyvern();
    static TSharedPtr<FStreamableHandle> RequestAssets();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual bool ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage) override;
    virtual bool ReceiveHeavyStrike(AAelorOpeningPawn& Attacker, int32 Damage) override { return ReceiveStrike(Attacker, Damage); }
    virtual bool ReceiveElement(AAelorOpeningPawn& Attacker, int32 Damage, bool) override { return ReceiveStrike(Attacker, Damage); }
    virtual bool TryWindup(APawn& Target) override { return false; }
    virtual FText EncounterLabel() const override;
    bool IsConfigured() const { return bConfigured; }
    void ArmAfterReveal();

private:
    enum class EFlightPhase : uint8 { Reveal, Circle, Telegraph, Dive, Grounded, Climb };
    void FlyTo(const FVector& Destination, float DeltaSeconds);
    bool PickLanding(const APawn& Target);
    void StartTell(AAelorOpeningController& PC);
    void StartClimb(double Now);
    void FinishDive(AAelorOpeningController& PC, bool bClearLanding);
    void Call() const;

    EFlightPhase Phase = EFlightPhase::Reveal;
    FVector Roost = FVector::ZeroVector;
    FVector DiveStart = FVector::ZeroVector;
    FVector Landing = FVector::ZeroVector;
    FVector ClimbStart = FVector::ZeroVector;
    FVector ClimbEnd = FVector::ZeroVector;
    double PhaseStarted = 0.;
    double PhaseEnds = 0.;
    bool bConfigured = false;
    UPROPERTY() TObjectPtr<UDecalComponent> GroundCue;
    UPROPERTY() TObjectPtr<UAnimSequence> DescentClip;
    UPROPERTY() TObjectPtr<UAnimSequence> ClimbClip;
    UPROPERTY() TObjectPtr<USoundAttenuation> WingAttenuation;
    UPROPERTY() TObjectPtr<UNiagaraSystem> LandingEffect;
};
