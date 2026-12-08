#pragma once

#include "AIController.h"
#include "BehaviorTree/BTTaskNode.h"
#include "GameFramework/Character.h"
#include "Perception/AIPerceptionTypes.h"
#include "RiversideRampage.generated.h"

class AAelorOpeningController;
class UAIPerceptionComponent;
class UBehaviorTree;
class UDecalComponent;
class UAudioComponent;
class UPointLightComponent;
class UNiagaraComponent;

UENUM()
enum class ERampageDecision : uint8 { Hold, Fight, Investigate, Return };

UCLASS()
class UAelorRampageDecision : public UBTTaskNode
{
    GENERATED_BODY()
public:
    void SetDecision(ERampageDecision InDecision);
    EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& Owner, uint8* NodeMemory) override;
private:
    UPROPERTY() ERampageDecision Decision = ERampageDecision::Hold;
};

UCLASS()
class AAelorRampageBrain : public AAIController
{
    GENERATED_BODY()
public:
    AAelorRampageBrain();
    void OnPossess(APawn* InPawn) override;
    bool RunDecision(ERampageDecision Decision);
    bool Sees(const APawn& Target) const;
private:
    UFUNCTION() void OnSensed(AActor* Subject, FAIStimulus Stimulus);
    UPROPERTY() TObjectPtr<UAIPerceptionComponent> Senses;
    UPROPERTY() TObjectPtr<UBehaviorTree> Tree;
    FVector Home = FVector::ZeroVector;
    FVector LastKnown = FVector::ZeroVector;
    double InvestigateUntil = 0.;
    double HeardUntil = 0.;
};

UCLASS()
class AAelorRiversideRampage : public ACharacter
{
    GENERATED_BODY()
public:
    static constexpr float Radius = 108.f;
    static constexpr float HalfHeight = 156.f;
    static constexpr float Leash = 1300.f;
    static TArray<FSoftObjectPath> AssetPaths();
    static bool AssetsReady();

    AAelorRiversideRampage();
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;
    void EndPlay(EEndPlayReason::Type Reason) override;
    bool ReceiveStrike(APawn& Source, int32 Damage);
    void HoldForScene(bool bPhaseTwo);
    bool TryBeginAttack(APawn& Target);
    void ArmAfterScene();
    void CancelAttack();
    bool RecoilFromParry(const APawn& Defender);
    void MarkEngaged();
    bool IsBusy() const;
    bool IsEngaged() const;
    bool CanAct() const;
    int32 Phase() const { return bEnraged ? 2 : 1; }
    float HealthFraction() const;
    double ReadyAt() const { return RecoverUntil; }
    FText EncounterName() const;
private:
    enum class EAttack : uint8 { None, Claw, Pounce, Rock, Rake, Quake };
    void StopCombatMotion();
    void PlayDefeat();
    void PlayPose(const TCHAR* Path, float Duration, bool bLoop = false);
    void ResolveAttack(APawn& Target, float DeltaSeconds);
    bool FindPounceStep(const FVector& From, const FVector& Direction, float Step,
        const APawn& Target, FVector& Landing) const;
    bool CanPounceAt(const APawn& Target, const FVector& Direction) const;
    bool StepPounce(APawn& Target);
    void ResolveRock(APawn& Target, float DeltaSeconds);
    void PlayImpact(const FVector& At, const FVector& Normal, const TCHAR* EffectPath, float Scale);
    AAelorOpeningController* Opening() const;

    UPROPERTY() TObjectPtr<UDecalComponent> Warning;
    UPROPERTY() TObjectPtr<UAudioComponent> AttackVoice;
    UPROPERTY() TObjectPtr<UAudioComponent> SceneVoice;
    UPROPERTY() TObjectPtr<UPointLightComponent> EnrageLight;
    UPROPERTY() TObjectPtr<UPrimitiveComponent> RockVisual;
    TArray<TWeakObjectPtr<UNiagaraComponent>> ImpactEffects;
    TWeakObjectPtr<APawn> AttackTarget;
    FName CurrentPose;
    FVector Home = FVector::ZeroVector;
    FVector Aim = FVector::ZeroVector;
    FVector AttackDirection = FVector::ZeroVector;
    FVector RockPosition = FVector::ZeroVector;
    FVector RockVelocity = FVector::ZeroVector;
    double RecoverUntil = 0.;
    double EngagedUntil = 0.;
    float Elapsed = 0.f;
    float Windup = 0.f;
    float PounceDistance = 0.f;
    int32 Health = 510;
    int32 HitsResolved = 0;
    int32 AttackCount = 0;
    EAttack Attack = EAttack::None;
    bool bEnraged = false;
    bool bRockReleased = false;
};
