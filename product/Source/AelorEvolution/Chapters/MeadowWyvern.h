#pragma once

#include "Chapters/Ch02_Meadow.h"
#include "MeadowWyvern.generated.h"

class UAIPerceptionComponent;
class UBehaviorTree;
class UDecalComponent;
class UNiagaraSystem;
class USoundAttenuation;

UENUM()
enum class EWyvernBranch : uint8 { Inactive, Telegraph, Dive, Recovery, Acquire, Investigate, Orbit };

UCLASS()
class UAelorWyvernTask : public UBTTaskNode
{
    GENERATED_BODY()
public:
    void SetBranch(EWyvernBranch Branch);
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& Owner, uint8* Memory) override;
private:
    UPROPERTY() EWyvernBranch Action = EWyvernBranch::Orbit;
};

UCLASS()
class AAelorWyvernBrain : public AAIController
{
    GENERATED_BODY()
public:
    AAelorWyvernBrain();
    bool RunBranch(EWyvernBranch Branch);
    void StopFlight();
protected:
    virtual void OnPossess(APawn* InPawn) override;
    virtual void OnUnPossess() override;
private:
    UFUNCTION() void OnSensed(AActor* Actor, FAIStimulus Stimulus);
    void UpdatePerception();

    UPROPERTY() TObjectPtr<UAIPerceptionComponent> Senses;
    UPROPERTY() TObjectPtr<UBehaviorTree> Tree;
    FTimerHandle SenseTimer;
    double HeardUntil = 0.;
    double SearchUntil = 0.;
};

UCLASS()
class AAelorMeadowWyvern : public AAelorMeadowGuard
{
    GENERATED_BODY()

public:
    AAelorMeadowWyvern();
    static TSharedPtr<FStreamableHandle> RequestAssets();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual bool ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage) override;
    virtual bool ReceiveHeavyStrike(AAelorOpeningPawn& Attacker, int32 Damage) override { return ReceiveStrike(Attacker, Damage); }
    virtual bool ReceiveElement(AAelorOpeningPawn& Attacker, int32 Damage, bool) override { return ReceiveStrike(Attacker, Damage); }
    virtual bool TryWindup(APawn& Target) override { return false; }
    virtual FText EncounterLabel() const override;
    bool IsConfigured() const { return bConfigured; }
    void ArmAfterReveal();

private:
    friend class AAelorWyvernBrain;
    enum class EFlightPhase : uint8 { Reveal, Circle, Telegraph, Dive, Grounded, Climb };
    void FlyTo(const FVector& Destination, float DeltaSeconds);
    bool PickLanding(const APawn& Target);
    bool StartTell(AAelorOpeningController& PC, APawn& Target, double Now);
    void StartDive(double Now);
    void ReturnToOrbit(double Now);
    void ClearDive();
    void StartClimb(double Now);
    void FinishDive(AAelorOpeningController& PC, double Now);
    void Call() const;

    EFlightPhase Phase = EFlightPhase::Reveal;
    FVector Roost = FVector::ZeroVector;
    FVector Investigation = FVector::ZeroVector;
    FVector DiveStart = FVector::ZeroVector;
    FVector Landing = FVector::ZeroVector;
    FVector ClimbStart = FVector::ZeroVector;
    FVector ClimbEnd = FVector::ZeroVector;
    double PhaseStarted = 0.;
    double PhaseEnds = 0.;
    TWeakObjectPtr<APawn> LockedTarget;
    FHitResult DiveContact;
    bool bInvestigating = false;
    bool bMotionFinished = false;
    bool bConfigured = false;
    UPROPERTY() TObjectPtr<UDecalComponent> GroundCue;
    UPROPERTY() TObjectPtr<UAnimSequence> DescentClip;
    UPROPERTY() TObjectPtr<UAnimSequence> ClimbClip;
    UPROPERTY() TObjectPtr<USoundAttenuation> WingAttenuation;
    UPROPERTY() TObjectPtr<UNiagaraSystem> LandingEffect;
};
