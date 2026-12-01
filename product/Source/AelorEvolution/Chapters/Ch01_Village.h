#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SaveGame.h"
#include "Ch01_Village.generated.h"

class UBoxComponent;
class UCameraComponent;
class UCapsuleComponent;
class UInputAction;
struct FInputActionValue;
class UInputMappingContext;
class USpringArmComponent;
class UAelorOpeningMenu;
class UAelorOpeningHUD;
class UChapterDirectorSubsystem;
class APlayerStart;
class AAelorMeadowBeacon;
class AAelorMeadowGuard;
class USoundBase;
class UParticleSystem;
class UAnimSequence;

UENUM()
enum class EOpeningStep : uint8 { FindIsha, OpenChest, ClaimSupplies, EquipSword, Checkpoint };

USTRUCT()
struct FOpeningState
{
    GENERATED_BODY()
    UPROPERTY() EOpeningStep Step = EOpeningStep::FindIsha;
    UPROPERTY() int32 Level = 1;
    UPROPERTY() int32 XP = 0;
    UPROPERTY() int32 SkillPoints = 0;
    UPROPERTY() int32 Medicine = 0;
    UPROPERTY() int32 ActiveSkills = 0;
    UPROPERTY() int32 CurrentHealth = 100;
    UPROPERTY() int32 MaxHealth = 100;
    UPROPERTY() bool bOldLamp = false;
    UPROPERTY() bool bPatrolSword = false;
    UPROPERTY() bool bSwordEquipped = false;
};

UCLASS()
class UAelorOpeningSave : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() int32 Version = 1;
    UPROPERTY() FOpeningState Progress;
    UPROPERTY() FName ChapterId;
    UPROPERTY() FName CheckpointId;
    UPROPERTY() TSet<FName> DefeatedIds;
    UPROPERTY() TSet<FName> LitBeaconIds;
};

UENUM()
enum class EOpeningLandmark : uint8 { Isha, SwordChest, MeadowBeacon, RiversideLookout };

UCLASS()
class AELOREVOLUTION_API AAelorOpeningLandmark : public AActor
{
    GENERATED_BODY()
public:
    AAelorOpeningLandmark();
    bool InRange(const APawn& Pawn) const;
    FVector GetMarkerPoint() const;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UCapsuleComponent> Solid;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Interaction;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Person;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Prop;
    UPROPERTY(EditInstanceOnly) EOpeningLandmark Kind = EOpeningLandmark::Isha;
};

UCLASS()
class AAelorOpeningPawn : public ACharacter
{
    GENERATED_BODY()
public:
    AAelorOpeningPawn();
    virtual void BeginPlay() override;
    virtual void SetupPlayerInputComponent(UInputComponent* Component) override;
    virtual void PawnClientRestart() override;
    virtual void UnPossessed() override;
    bool EquipSwordVisual();
    void CancelStrike();
    void PlayContact(const FVector& At, bool bSolid);
    virtual void Tick(float DeltaSeconds) override;

private:
    void Move(const FInputActionValue& Value);
    void Look(const FInputActionValue& Value);
    void Interact();
    void Strike();
    void ResolveStrike();
    void FinishStrike();
    void Pause();
    void JumpPressed() { if (!bStriking) Jump(); }
    void JumpReleased() { StopJumping(); }
    UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> Boom;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> View;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Sword;
    UPROPERTY() TObjectPtr<UInputMappingContext> Mapping;
    UPROPERTY() TObjectPtr<UInputAction> MoveAction;
    UPROPERTY() TObjectPtr<UInputAction> LookAction;
    UPROPERTY() TObjectPtr<UInputAction> InteractAction;
    UPROPERTY() TObjectPtr<UInputAction> PauseAction;
    UPROPERTY() TObjectPtr<UInputAction> JumpAction;
    UPROPERTY() TObjectPtr<UInputAction> StrikeAction;
    UPROPERTY() TObjectPtr<UAnimSequence> SwordAttack;
    UPROPERTY() TObjectPtr<USoundBase> StrikeSound;
    UPROPERTY() TObjectPtr<USoundBase> ContactSound;
    UPROPERTY() TObjectPtr<USoundBase> SolidSound;
    UPROPERTY() TObjectPtr<UParticleSystem> ContactEffect;
    FTimerHandle StrikeFinishTimer;
    TSet<TWeakObjectPtr<AActor>> StrikeHitActors;
    float StrikeElapsed = 0.f;
    bool bStriking = false;
    bool bSolidContact = false;
    TWeakObjectPtr<ULocalPlayer> MappingOwner;
};

UCLASS()
class AELOREVOLUTION_API AAelorOpeningController : public APlayerController
{
    GENERATED_BODY()
public:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void PlayerTick(float DeltaTime) override;

    void StartNewGame();
    void ContinueGame();
    void ResumeGame();
    void ReturnToTitle();
    void QuitGame();
    void TogglePause();
    void UseFocusedTarget();

    void BeginArrival(FName ChapterId);
    bool CanBeginArrival() const { return Mode == EMode::Title || Mode == EMode::Playing; }
    FText LoadingText() const;
    enum class EArrivalResult { Waiting, Rejected, Ready };
    EArrivalResult PrepareChapter(FName ChapterId, ULevel* Level, const APlayerStart& Start);
    void ReloadMeadowCheckpoint();
    void OnMeadowGuardDefeated(AAelorMeadowGuard& Defeated);
    bool TakeMeadowHit(int32 Amount);
    bool IsMeadowGuardActive(const AAelorMeadowGuard& Candidate) const;
    FName GetActiveChapter() const { return ActiveChapter; }
    bool IsMeadow() const;
    bool IsRiverside() const;
    bool IsCombatEnabled() const { return IsPlaying() && State.bSwordEquipped; }
    void CompleteArrival(bool bDirect);
    void ShowArrivalFailure();

    bool HasCheckpoint() const;
    FText ContinueReason() const;
    const FOpeningState& GetOpeningState() const { return State; }
    AActor* ObjectiveTarget() const;
    FVector ObjectivePoint() const;
    FText ObjectiveName() const;
    FText ObjectiveText() const;
    FText FocusText() const;
    FText FeedbackText() const { return Feedback; }
    bool IsPlaying() const { return Mode == EMode::Playing; }
    FSimpleMulticastDelegate OnStateChanged;

private:
    enum class EMode { Title, Loading, Playing, Paused };
    const UAelorOpeningSave* ReadCheckpoint() const;
    void EnterVillage(bool bContinue);
    void OpenMenu();
    void SetFeedback(FText Text, float Seconds);
    void BindGameInput();
    void UpdateFocus();
    bool CanUse(const AAelorOpeningLandmark& Target) const;
    void WriteCheckpoint();
    bool PrepareVillage(ULevel* Level, const APlayerStart& Start);
    EArrivalResult PrepareMeadow(ULevel* Level, const APlayerStart& Start);
    EArrivalResult PrepareRiverside(ULevel* Level, const APlayerStart& Start);
    void InspectRiversideLookout();
    void LockOldRiverside();
    void PresentRiversideArrival(bool bDirect);
    bool SpawnAt(const APlayerStart& Arrival, const FOpeningState& Progress,
        const AActor* IgnoreFirst, const AActor* IgnoreSecond);
    void UseMeadowBeacon();
    void LockOldMeadow();
    bool WriteMeadowCheckpoint();
    const UAelorOpeningSave* ReadMeadowCheckpoint() const;
    UChapterDirectorSubsystem* Director() const;

    UPROPERTY(VisibleInstanceOnly) FOpeningState State;
    UPROPERTY() TObjectPtr<UAelorOpeningMenu> Menu;
    UPROPERTY() TObjectPtr<UAelorOpeningHUD> HUD;
    TWeakObjectPtr<AAelorOpeningLandmark> Isha;
    TWeakObjectPtr<AAelorOpeningLandmark> Chest;
    TWeakObjectPtr<AAelorOpeningLandmark> Focus;
    FOpeningState ArrivalProgress;
    TWeakObjectPtr<AAelorMeadowBeacon> Beacon;
    TWeakObjectPtr<AAelorMeadowGuard> Guard;
    TWeakObjectPtr<ULevel> MeadowLevel;
    TWeakObjectPtr<APlayerStart> MeadowArrival;
    TWeakObjectPtr<AAelorOpeningLandmark> RiversideLookout;
    bool bLookoutInspected = false;
    FName ActiveChapter;
    FName ArrivalChapter;
    bool bMeadowGuardDefeated = false;
    bool bMeadowBeaconLit = false;
    bool bMeadowCheckpointWritten = false;
    EMode Mode = EMode::Title;
    EMode ModeBeforeArrival = EMode::Title;
    FText Feedback;
    double FeedbackExpires = 0;
    bool bCheckpointWritten = false;
    bool bContinueRequested = false;
};

UCLASS()
class AAelorOpeningGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AAelorOpeningGameMode();
};
