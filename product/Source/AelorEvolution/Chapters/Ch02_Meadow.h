#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "BehaviorTree/BTTaskNode.h"
#include "Chapters/Ch01_Village.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "Perception/AIPerceptionTypes.h"
#include "Ch02_Meadow.generated.h"

class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UAISenseConfig_Hearing;
class UBehaviorTree;
class UAnimSequence;
class UPointLightComponent;
class UTargetPoint;

UCLASS()
class AAelorMeadowNavBounds : public ANavMeshBoundsVolume
{
    GENERATED_BODY()
public:
    AAelorMeadowNavBounds();
private:
    UPROPERTY() TObjectPtr<UBoxComponent> Extent;
};

UCLASS()
class AAelorMeadowBeacon : public AAelorOpeningLandmark
{
    GENERATED_BODY()
public:
    AAelorMeadowBeacon();
    virtual void BeginPlay() override;
    void SetLit(bool bLit, bool bPresent);
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> GlowingCore;
    UPROPERTY() TObjectPtr<UPointLightComponent> BeaconLight;
    UPROPERTY() TObjectPtr<USoundBase> RekindleSound;
};

UENUM()
enum class EMeadowGuardBranch : uint8 { Recover, Engage, Search, Patrol };

UCLASS()
class UAelorMeadowGuardTask : public UBTTaskNode
{
    GENERATED_BODY()
public:
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& Owner, uint8* Memory) override;
    void SetBranch(EMeadowGuardBranch Branch);
private:
    // BehaviorTreeManager duplicates the task template through reflection.
    UPROPERTY() EMeadowGuardBranch Action = EMeadowGuardBranch::Patrol;
};

UCLASS()
class AAelorMeadowGuardBrain : public AAIController
{
    GENERATED_BODY()
public:
    AAelorMeadowGuardBrain();
    virtual void OnPossess(APawn* InPawn) override;
    virtual void OnUnPossess() override;
    bool RunBranch(EMeadowGuardBranch Action);
    void StopGuard();
private:
    UFUNCTION() void OnSensed(AActor* Actor, FAIStimulus Stimulus);
    void UpdateBlackboard();
    void MoveOnNav(const FVector& Destination, float Radius, float Speed);
    UPROPERTY() TObjectPtr<UAIPerceptionComponent> Senses;
    UPROPERTY() TObjectPtr<UAISenseConfig_Sight> Sight;
    UPROPERTY() TObjectPtr<UAISenseConfig_Hearing> Hearing;
    UPROPERTY() TObjectPtr<UBehaviorTree> Tree;
    FTimerHandle SenseTimer;
    FVector Home = FVector::ZeroVector;
    FVector LastMove = FVector::ZeroVector;
    double SearchUntil = 0.;
    double HeardUntil = 0.;
    TOptional<EMeadowGuardBranch> LastBranch;
    void NoteBranch(EMeadowGuardBranch Branch);
    bool bPatrolFar = false;
};

UCLASS()
class AAelorMeadowGuard : public ACharacter
{
    GENERATED_BODY()
public:
    AAelorMeadowGuard();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    bool ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage);
    bool TryWindup(APawn& Target);
    void Retire();
    bool IsRecovering() const;
    bool IsDefeated() const { return Health <= 0; }
    double CooldownUntil() const { return AttackAfter; }
    int32 StaggerCount() const { return Staggers; }
private:
    void HitWindow();
    void SetTelegraph(bool bVisible);
    void PlayClip(UAnimSequence* Clip, bool bLoop);
    UPROPERTY(VisibleInstanceOnly) int32 Health = 100;
    UPROPERTY(VisibleInstanceOnly) int32 Staggers = 0;
    UPROPERTY() TObjectPtr<UPointLightComponent> AttackTell;
    UPROPERTY() TObjectPtr<UAnimSequence> Idle;
    UPROPERTY() TObjectPtr<UAnimSequence> Jog;
    UPROPERTY() TObjectPtr<UAnimSequence> Attack;
    UPROPERTY() TObjectPtr<UAnimSequence> Flinch;
    UPROPERTY() TObjectPtr<UAnimSequence> Death;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayingClip;
    TWeakObjectPtr<APawn> AttackTarget;
    FTimerHandle HitTimer;
    double AttackAfter = 0.;
    double RecoveryEnd = 0.;
    bool bRetired = false;
};
