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
};

UENUM()
enum class EOpeningLandmark : uint8 { Isha, SwordChest };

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

private:
    void Move(const FInputActionValue& Value);
    void Look(const FInputActionValue& Value);
    void Interact();
    void Pause();
    void JumpPressed() { Jump(); }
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

    void BeginArrival();
    bool PrepareVillage(ULevel* Level, const APlayerStart& Start);
    void CompleteArrival(bool bDirect);
    void ShowArrivalFailure();

    bool HasCheckpoint() const;
    FText ContinueReason() const;
    const FOpeningState& GetOpeningState() const { return State; }
    AAelorOpeningLandmark* ObjectiveTarget() const;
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
    UChapterDirectorSubsystem* Director() const;

    UPROPERTY(VisibleInstanceOnly) FOpeningState State;
    UPROPERTY() TObjectPtr<UAelorOpeningMenu> Menu;
    UPROPERTY() TObjectPtr<UAelorOpeningHUD> HUD;
    TWeakObjectPtr<AAelorOpeningLandmark> Isha;
    TWeakObjectPtr<AAelorOpeningLandmark> Chest;
    TWeakObjectPtr<AAelorOpeningLandmark> Focus;
    FOpeningState ArrivalProgress;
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
