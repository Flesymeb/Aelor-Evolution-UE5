#include "Chapters/Ch01_Village.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Chapters/Ch02_Meadow.h"
#include "UI/AelorOpeningUI.h"

#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Animation/AnimInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "InputModifiers.h"

#define LOCTEXT_NAMESPACE "AelorOpening"
namespace
{
const FString OpeningSlot(TEXT("Aelor_Opening_Auto_v1"));
const FName SwordSocket(TEXT("hand_r"));
constexpr float Reach = 215.f;

constexpr TCHAR Greystone[] = TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Meshes/Greystone.Greystone");
constexpr TCHAR TravelAnim[] = TEXT("/Game/Aelor/Animation/Unarmed/ABP_AelorUnarmedTravel.ABP_AelorUnarmedTravel_C");
constexpr TCHAR PatrolSword[] = TEXT("/Game/MS/3D/Sword_uitlbiaga/SM_Sword_uitlbiaga_00_N1.SM_Sword_uitlbiaga_00_N1");
}

AAelorOpeningLandmark::AAelorOpeningLandmark()
{
    Solid = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Solid"));
    SetRootComponent(Solid);
    Solid->InitCapsuleSize(33.f, 84.f);
    Solid->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Interaction = CreateDefaultSubobject<UBoxComponent>(TEXT("Interaction"));
    Interaction->SetupAttachment(Solid);
    Interaction->SetBoxExtent(FVector(Reach, Reach, 150.f));
    Interaction->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Interaction->SetCollisionResponseToAllChannels(ECR_Ignore);
    Interaction->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    Person = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Person"));
    Person->SetupAttachment(Solid);
    Person->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Prop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Prop"));
    Prop->SetupAttachment(Solid);
    Prop->SetCollisionProfileName(TEXT("BlockAll"));
}

bool AAelorOpeningLandmark::InRange(const APawn& OpeningPawn) const
{
    return Interaction->IsOverlappingActor(&OpeningPawn) &&
        FVector::DistSquared2D(OpeningPawn.GetActorLocation(), GetActorLocation()) <= FMath::Square(Reach);
}

FVector AAelorOpeningLandmark::GetMarkerPoint() const
{
    return GetActorLocation() + FVector(0, 0, Kind == EOpeningLandmark::Isha ? 115.f : 95.f);
}

AAelorOpeningPawn::AAelorOpeningPawn()
{
    GetCapsuleComponent()->InitCapsuleSize(34.f, 88.f);
    GetCapsuleComponent()->SetCanEverAffectNavigation(false);
    GetMesh()->SetCanEverAffectNavigation(false);
    GetCharacterMovement()->MaxWalkSpeed = 435.f;
    GetCharacterMovement()->JumpZVelocity = 420.f;
    GetCharacterMovement()->AirControl = .35f;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0, 640, 0);
    bUseControllerRotationYaw = false;
    Boom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
    Boom->SetupAttachment(GetCapsuleComponent());
    Boom->TargetArmLength = 355.f;
    Boom->TargetOffset.Z = 45.f;
    Boom->SocketOffset.Y = 46.f;
    Boom->ProbeSize = 14.f;
    Boom->bUsePawnControlRotation = true;
    View = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
    View->SetupAttachment(Boom, USpringArmComponent::SocketName);
    View->FieldOfView = 82.f;
    GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -88.f), FRotator(0, -90.f, 0));
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Sword = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PatrolSword"));
    Sword->SetupAttachment(GetMesh(), SwordSocket);
    Sword->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Sword->SetVisibility(false);

    Mapping = CreateDefaultSubobject<UInputMappingContext>(TEXT("OpeningInput"));
    MoveAction = CreateDefaultSubobject<UInputAction>(TEXT("Move"));
    MoveAction->ValueType = EInputActionValueType::Axis2D;
    LookAction = CreateDefaultSubobject<UInputAction>(TEXT("Look"));
    LookAction->ValueType = EInputActionValueType::Axis2D;
    JumpAction = CreateDefaultSubobject<UInputAction>(TEXT("Jump"));
    InteractAction = CreateDefaultSubobject<UInputAction>(TEXT("Interact"));
    PauseAction = CreateDefaultSubobject<UInputAction>(TEXT("Pause"));
    auto Key = [&](UInputAction* Action, FKey Button, bool bY, bool bNegate)
    {
        auto& Binding = Mapping->MapKey(Action, Button);
        if (bNegate) Binding.Modifiers.Add(NewObject<UInputModifierNegate>(Mapping));
        if (bY)
        {
            auto* Swizzle = NewObject<UInputModifierSwizzleAxis>(Mapping);
            Swizzle->Order = EInputAxisSwizzle::YXZ;
            Binding.Modifiers.Add(Swizzle);
        }
    };
    Key(MoveAction, EKeys::W, true, false);
    Key(MoveAction, EKeys::S, true, true);
    Key(MoveAction, EKeys::A, false, true);
    Key(MoveAction, EKeys::D, false, false);
    Key(LookAction, EKeys::MouseX, false, false);
    Key(LookAction, EKeys::MouseY, true, true);
    Mapping->MapKey(JumpAction, EKeys::SpaceBar);
    Mapping->MapKey(InteractAction, EKeys::E);
    Mapping->MapKey(PauseAction, EKeys::Escape);
    Mapping->MapKey(PauseAction, EKeys::P);
    StrikeAction = CreateDefaultSubobject<UInputAction>(TEXT("Strike"));
    StrikeAction->ValueType = EInputActionValueType::Boolean;
    Mapping->MapKey(StrikeAction, EKeys::LeftMouseButton);
}

void AAelorOpeningPawn::PawnClientRestart()
{
    Super::PawnClientRestart();
    if (auto* PC = Cast<APlayerController>(GetController()))
        if (auto* Manager = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
        {
            MappingOwner = PC->GetLocalPlayer();
            Manager->RemoveMappingContext(Mapping);
            Manager->AddMappingContext(Mapping, 0);
        }
}

void AAelorOpeningPawn::BeginPlay()
{
    Super::BeginPlay();
    if (!GetMesh()->GetSkeletalMeshAsset())
    {
        GetMesh()->SetSkeletalMesh(LoadObject<USkeletalMesh>(nullptr, Greystone));
        // Paragon's blade/shield are skinned into Greystone, not the PatrolSword component.
        // Suppress the source gear in every pose; only the equipped prop represents inventory.
        for (const FName Bone : {FName(TEXT("sword_top")), FName(TEXT("sword_bottom")),
            FName(TEXT("shield_inner")), FName(TEXT("shield_outer"))})
            if (GetMesh()->GetBoneIndex(Bone) != INDEX_NONE)
                GetMesh()->HideBoneByName(Bone, PBO_None);
        for (int32 Index = 0; Index < GetMesh()->GetNumMaterials(); ++Index)
        {
            UMaterialInterface* Original = GetMesh()->GetMaterial(Index);
            if (!Original || !Original->GetName().Contains(TEXT("Greystone_legs"))) continue;
            TArray<FMaterialParameterInfo> Parameters;
            TArray<FGuid> Guids;
            Original->GetAllVectorParameterInfo(Parameters, Guids);
            if (auto* Cloth = GetMesh()->CreateDynamicMaterialInstance(Index))
                for (const auto& Param : Parameters)
                    if (Param.Name == TEXT("LeatherPantsColor") || Param.Name == TEXT("Fabric Color"))
                        Cloth->SetVectorParameterValueByInfo(Param, FLinearColor(.16f, .1f, .065f));
        }
        if (UClass* Anim = LoadClass<UAnimInstance>(nullptr, TravelAnim)) GetMesh()->SetAnimInstanceClass(Anim);
    }
}

void AAelorOpeningPawn::UnPossessed()
{
    if (auto* Manager = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(MappingOwner.Get()))
        Manager->RemoveMappingContext(Mapping);
    MappingOwner.Reset();
    CancelStrike();
    Super::UnPossessed();
}

void AAelorOpeningPawn::SetupPlayerInputComponent(UInputComponent* Component)
{
    Super::SetupPlayerInputComponent(Component);
    if (auto* Input = Cast<UEnhancedInputComponent>(Component))
    {
        Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AAelorOpeningPawn::Move);
        Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AAelorOpeningPawn::Look);
        Input->BindAction(JumpAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::JumpPressed);
        Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &AAelorOpeningPawn::JumpReleased);
        Input->BindAction(JumpAction, ETriggerEvent::Canceled, this, &AAelorOpeningPawn::JumpReleased);
        Input->BindAction(InteractAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::Interact);
        Input->BindAction(PauseAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::Pause);
        Input->BindAction(StrikeAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::Strike);
    }
}

void AAelorOpeningPawn::Move(const FInputActionValue& Value)
{
    if (bStriking || !Controller || !CastChecked<AAelorOpeningController>(Controller)->IsPlaying()) return;
    const FVector2D Axis = Value.Get<FVector2D>().GetClampedToMaxSize(1.f);
    const FRotationMatrix Yaw(FRotator(0, Controller->GetControlRotation().Yaw, 0));
    AddMovementInput(Yaw.GetUnitAxis(EAxis::X), Axis.Y);
    AddMovementInput(Yaw.GetUnitAxis(EAxis::Y), Axis.X);
}

void AAelorOpeningPawn::Look(const FInputActionValue& Value)
{
    if (!Controller || !CastChecked<AAelorOpeningController>(Controller)->IsPlaying()) return;
    const FVector2D Axis = Value.Get<FVector2D>();
    AddControllerYawInput(Axis.X * .42f);
    AddControllerPitchInput(Axis.Y * .42f);
}

void AAelorOpeningPawn::Interact()
{
    if (!bStriking) if (auto* PC = Cast<AAelorOpeningController>(Controller)) PC->UseFocusedTarget();
}

void AAelorOpeningPawn::Pause()
{
    if (auto* PC = Cast<AAelorOpeningController>(Controller)) PC->TogglePause();
}

bool AAelorOpeningPawn::EquipSwordVisual()
{
    if (!GetMesh()->DoesSocketExist(SwordSocket)) return false;
    if (!Sword->GetStaticMesh()) Sword->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, PatrolSword));
    if (!Sword->GetStaticMesh()) return false;
    Sword->SetRelativeLocationAndRotation(FVector(4, 1, 0), FRotator(0, 0, 90));
    Sword->SetVisibility(true);
    return true;
}

AAelorOpeningGameMode::AAelorOpeningGameMode()
{
    DefaultPawnClass = nullptr;
    PlayerControllerClass = AAelorOpeningController::StaticClass();
}

UChapterDirectorSubsystem* AAelorOpeningController::Director() const
{
    return GetGameInstance()->GetSubsystem<UChapterDirectorSubsystem>();
}

void AAelorOpeningController::BeginPlay()
{
    Super::BeginPlay();
    if (!IsLocalController()) return;
    if (!Director()->BootDirect(*this)) OpenMenu();
}

void AAelorOpeningController::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
    if (HUD) HUD->RemoveFromParent();
    Super::EndPlay(Reason);
}

const UAelorOpeningSave* AAelorOpeningController::ReadCheckpoint() const
{
    const auto* Save = Cast<UAelorOpeningSave>(UGameplayStatics::LoadGameFromSlot(OpeningSlot, 0));
    if (!Save || Save->Version != 1) return nullptr;
    const auto& P = Save->Progress;
    return P.Step == EOpeningStep::Checkpoint && P.bOldLamp && P.bSwordEquipped && P.bPatrolSword &&
        P.Level == 1 && P.XP == 0 && P.SkillPoints == 0 && P.ActiveSkills == 0 && P.Medicine == 2 &&
        P.CurrentHealth > 0 && P.CurrentHealth <= P.MaxHealth && P.MaxHealth == 100 ? Save : nullptr;
}
bool AAelorOpeningController::HasCheckpoint() const { return ReadCheckpoint() != nullptr; }

FText AAelorOpeningController::ContinueReason() const
{
    if (UGameplayStatics::DoesSaveGameExist(OpeningSlot, 0))
        return LOCTEXT("InvalidSave", "The checkpoint could not be read.");
    return LOCTEXT("NoSave", "No checkpoint yet.");
}

void AAelorOpeningController::EnterVillage(bool bContinue)
{
    if (Mode != EMode::Title || Director()->IsPending()) return;
    if (bContinue)
    {
        const auto* Save = ReadCheckpoint();
        if (!Save)
        {
            OpenMenu();
            return;
        }
        ArrivalProgress = Save->Progress;
    }
    else ArrivalProgress = FOpeningState{};
    bContinueRequested = bContinue;
    if (!Director()->StreamToChapter(GetWorld(), UChapterDirectorSubsystem::VillageId))
        ShowArrivalFailure();
}

void AAelorOpeningController::StartNewGame() { EnterVillage(false); }
void AAelorOpeningController::ContinueGame() { EnterVillage(true); }

FText AAelorOpeningController::LoadingText() const
{
    if (ArrivalChapter == UChapterDirectorSubsystem::MeadowId)
        return LOCTEXT("LoadingMeadow", "Opening the meadow road…");
    if (ArrivalChapter == UChapterDirectorSubsystem::RiversideId)
        return LOCTEXT("LoadingRiverside", "Opening the river valley…");
    return LOCTEXT("LoadingVillage", "Entering the village…");
}

void AAelorOpeningController::BeginArrival(FName ChapterId)
{
    ArrivalChapter = ChapterId;
    ModeBeforeArrival = Mode;
    if (Mode != EMode::Title) bContinueRequested = false;
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->CancelStrike();
    Mode = EMode::Loading;
    OpenMenu();
}

bool AAelorOpeningController::PrepareVillage(ULevel* Level, const APlayerStart& Start)
{
    AAelorOpeningLandmark* DestIsha = nullptr;
    AAelorOpeningLandmark* DestChest = nullptr;
    for (AActor* Actor : Level->Actors)
        if (auto* Target = Cast<AAelorOpeningLandmark>(Actor); IsValid(Target))
        {
            auto*& Found = Target->Kind == EOpeningLandmark::Isha ? DestIsha : DestChest;
            if (Found) return false;
            Found = Target;
        }
    if (!DestIsha || !DestChest ||
        FVector::Dist2D(DestIsha->GetActorLocation(), DestChest->GetActorLocation()) < 200.) return false;
    const APlayerStart* Arrival = &Start;
    if (ArrivalProgress.Step == EOpeningStep::Checkpoint)
    {
        Arrival = nullptr;
        for (AActor* Actor : Level->Actors)
            if (const auto* Point = Cast<APlayerStart>(Actor); IsValid(Point) && Point->PlayerStartTag == TEXT("Ch01_SwordCheckpoint"))
            {
                Arrival = Point;
                break;
            }
        if (!Arrival) return false;
    }
    if (!SpawnAt(*Arrival, ArrivalProgress, DestIsha, DestChest)) return false;
    LockOldMeadow();
    LockOldRiverside();
    Isha = DestIsha;
    Chest = DestChest;
    return true;
}

bool AAelorOpeningController::SpawnAt(const APlayerStart& Arrival, const FOpeningState& Progress,
    const AActor* IgnoreFirst, const AActor* IgnoreSecond)
{
    const FVector Anchor = Arrival.GetActorLocation();
    FHitResult Floor;
    FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(OpeningArrivalFloor), false, GetPawn());
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Anchor - FVector(0, 0, 45),
        Anchor - FVector(0, 0, 155), ECC_Visibility, FloorQuery) ||
        Floor.bStartPenetrating || Floor.ImpactNormal.Z < .72f ||
        Anchor.Z - Floor.ImpactPoint.Z < 72. || Anchor.Z - Floor.ImpactPoint.Z > 120. ||
        Floor.GetActor() == IgnoreFirst || Floor.GetActor() == IgnoreSecond)
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: arrival floor rejected anchor=%s support=%s hit=%s start_inside=%d"),
            *Arrival.PlayerStartTag.ToString(), *GetNameSafe(Floor.GetActor()), *Floor.ImpactPoint.ToCompactString(),
            Floor.bStartPenetrating);
        return false;
    }
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    // The point trace validates support, not clearance for the entire capsule.
    // Preserve the authored capsule center so nearby higher planks don't penetrate the spawn.
    const FVector SpawnPoint = Anchor;
    APawn* PreviousPawn = GetPawn();
    const bool bPreviousCollision = IsValid(PreviousPawn) && PreviousPawn->GetActorEnableCollision();
    if (bPreviousCollision) PreviousPawn->SetActorEnableCollision(false);
    auto* OpeningPawn = GetWorld()->SpawnActor<AAelorOpeningPawn>(
        AAelorOpeningPawn::StaticClass(), SpawnPoint, Arrival.GetActorRotation(), Spawn);
    if (bPreviousCollision) PreviousPawn->SetActorEnableCollision(true);
    if (!OpeningPawn)
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: arrival capsule rejected at %s"), *SpawnPoint.ToCompactString());
        return false;
    }
    // The new pawn initializes presentation on BeginPlay. Restore before transferring focus.
    if (Progress.bSwordEquipped && !OpeningPawn->EquipSwordVisual())
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: saved sword could not attach at chapter arrival"));
        OpeningPawn->Destroy();
        return false;
    }
    Possess(OpeningPawn);
    if (GetPawn() != OpeningPawn)
    {
        OpeningPawn->Destroy();
        if (IsValid(PreviousPawn)) Possess(PreviousPawn);
        return false;
    }
    if (IsValid(PreviousPawn)) PreviousPawn->Destroy();
    SetControlRotation(FRotator(-9, Arrival.GetActorRotation().Yaw, 0));
    return true;
}

void AAelorOpeningController::CompleteArrival(bool bDirect)
{
    State = ArrivalProgress;
    ActiveChapter = ArrivalChapter;
    bCheckpointWritten = bContinueRequested;
    Feedback = FText::GetEmpty();
    Focus.Reset();
    Mode = EMode::Playing;
    if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
    if (HUD) HUD->RemoveFromParent();
    HUD = CreateWidget<UAelorOpeningHUD>(this, UAelorOpeningHUD::StaticClass());
    if (HUD) HUD->AddToViewport(1);
    BindGameInput();
    OnStateChanged.Broadcast();
    if (IsRiverside())
    {
        PresentRiversideArrival(bDirect);
        return;
    }
    if (IsMeadow())
    {
        if (!bMeadowBeaconLit)
            SetFeedback(LOCTEXT("MeadowArrival", "Oren kept these lights burning. Rekindle the lamp road to find where Veyn took him."), 10.f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow ready diagnostic_seed=1 direct=%d guard_defeated=%d beacons=%d/6 xp=%d"),
            bDirect, bMeadowGuardDefeated, bMeadowBeaconLit, State.XP);
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: opening ready direct=%d continue=%d step=%d level=%d xp=%d points=%d sword=%d medicine=%d lamp=%d active_skills=%d"),
        bDirect, bContinueRequested, static_cast<int32>(State.Step), State.Level, State.XP, State.SkillPoints,
        State.bPatrolSword, State.Medicine, State.bOldLamp, State.ActiveSkills);
}

void AAelorOpeningController::ShowArrivalFailure()
{
    Mode = Mode == EMode::Loading ? ModeBeforeArrival : Mode;
    ArrivalProgress = State;
    bContinueRequested = false;
    if (Mode == EMode::Playing)
    {
        if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
        BindGameInput();
        SetFeedback(LOCTEXT("ArrivalRetryPlay", "The route is blocked. Try again."), 4.f);
        return;
    }
    SetFeedback(LOCTEXT("ArrivalRetry", "The route could not open. Please try again."), 0.f);
    OpenMenu();
}

void AAelorOpeningController::BindGameInput()
{
    FlushPressedKeys();
    bShowMouseCursor = false;
    FInputModeGameOnly Input;
    Input.SetConsumeCaptureMouseDown(true);
    SetInputMode(Input);
}

void AAelorOpeningController::OpenMenu()
{
    if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
    Menu = CreateWidget<UAelorOpeningMenu>(this, UAelorOpeningMenu::StaticClass());
    if (!Menu) return;
    Menu->SetMode(Mode == EMode::Paused, Mode == EMode::Loading);
    Menu->AddToViewport(10);
    Menu->ActivateWidget();
    bShowMouseCursor = true;
    FlushPressedKeys();
    FInputModeUIOnly Input;
    Input.SetWidgetToFocus(Menu->GetKeyboardTarget());
    Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Input);
}

void AAelorOpeningController::TogglePause()
{
    if (Mode != EMode::Playing || !SetPause(true)) return;
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->CancelStrike();
    Mode = EMode::Paused;
    if (HUD) HUD->SetVisibility(ESlateVisibility::Collapsed);
    OpenMenu();
}
void AAelorOpeningController::ResumeGame()
{
    if (Mode != EMode::Paused) return;
    if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
    SetPause(false);
    Mode = EMode::Playing;
    if (HUD) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
    BindGameInput();
}

void AAelorOpeningController::ReturnToTitle()
{
    if (Mode != EMode::Paused) return;
    SetPause(false);
    UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Maps/L_Frontend")));
}

void AAelorOpeningController::QuitGame()
{
    if (Mode == EMode::Title)
        UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

AActor* AAelorOpeningController::ObjectiveTarget() const
{
    if (IsRiverside()) return bLookoutInspected ? nullptr : RiversideLookout.Get();
    if (IsMeadow()) return bMeadowBeaconLit ? nullptr : Beacon.Get();
    if (State.Step == EOpeningStep::FindIsha) return Isha.Get();
    return State.Step == EOpeningStep::Checkpoint ? nullptr : Chest.Get();
}

FVector AAelorOpeningController::ObjectivePoint() const
{
    if (const auto* Target = Cast<AAelorOpeningLandmark>(ObjectiveTarget())) return Target->GetMarkerPoint();
    return FVector::ZeroVector;
}

FText AAelorOpeningController::ObjectiveName() const
{
    if (IsRiverside()) return LOCTEXT("RiversideLookoutName", "Riverside Lookout");
    if (IsMeadow()) return LOCTEXT("MeadowBeaconName", "Slope Beacon");
    return State.Step == EOpeningStep::FindIsha ? LOCTEXT("IshaName", "Isha") : LOCTEXT("ChestName", "Supply Chest");
}

FText AAelorOpeningController::ObjectiveText() const
{
    if (IsRiverside())
        return bLookoutInspected ? LOCTEXT("LookoutComplete", "Lookout surveyed")
            : LOCTEXT("ReachLookout", "Survey the riverside lookout");
    if (IsMeadow())
    {
        if (bMeadowBeaconLit) return LOCTEXT("MeadowLit", "Lamps rekindled  1/6");
        if (bMeadowGuardDefeated) return LOCTEXT("MeadowLight", "Light the slope beacon  ·  0/6");
        return LOCTEXT("MeadowClear", "Clear the slope camp  ·  0/1  ·  Lamps 0/6");
    }
    switch (State.Step)
    {
        case EOpeningStep::FindIsha: return LOCTEXT("FindIsha", "Speak with Isha");
        case EOpeningStep::OpenChest: return LOCTEXT("FindChest", "Find the patrol sword");
        case EOpeningStep::ClaimSupplies: return LOCTEXT("Claim", "Take the patrol supplies");
        case EOpeningStep::EquipSword: return LOCTEXT("Equip", "Equip the patrol sword");
        default: return LOCTEXT("OpeningComplete", "The outpost route is not yet open");
    }
}

FText AAelorOpeningController::FocusText() const
{
    if (!Focus.IsValid()) return FText::GetEmpty();
    if (IsRiverside()) return LOCTEXT("LookoutPrompt", "E   Survey the ruins");
    if (IsMeadow())
    {
        if (!bMeadowGuardDefeated) return LOCTEXT("BeaconLocked", "The camp guard bars the beacon");
        if (!bMeadowBeaconLit) return LOCTEXT("UseLamp", "E   Rekindle with the Old Lamp");
        return bMeadowCheckpointWritten ? FText::GetEmpty() : LOCTEXT("RetryMeadow", "E   Retry checkpoint");
    }
    switch (State.Step)
    {
        case EOpeningStep::FindIsha: return LOCTEXT("TalkPrompt", "E   Speak with Isha");
        case EOpeningStep::OpenChest: return LOCTEXT("OpenPrompt", "E   Open supply chest");
        case EOpeningStep::ClaimSupplies: return LOCTEXT("ClaimPrompt", "E   Take sword and medicine");
        case EOpeningStep::EquipSword: return LOCTEXT("EquipPrompt", "E   Equip patrol sword");
        default: return LOCTEXT("RetrySave", "E   Retry checkpoint");
    }
}

bool AAelorOpeningController::CanUse(const AAelorOpeningLandmark& Target) const
{
    const APawn* OpeningPawn = GetPawn();
    if (!OpeningPawn || !Target.InRange(*OpeningPawn)) return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(OpeningInteraction), false, OpeningPawn);
    Query.AddIgnoredActor(&Target);
    const FVector From = OpeningPawn->GetActorLocation() + FVector(0, 0, 22);
    const FVector To = Target.GetMarkerPoint() - FVector(0, 0, 34);
    FHitResult Hit;
    const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Query);
    return !bHit || (Target.Kind == EOpeningLandmark::SwordChest &&
        FVector::DistSquared2D(Hit.ImpactPoint, Target.GetActorLocation()) < FMath::Square(85.));
}

void AAelorOpeningController::UpdateFocus()
{
    auto* Candidate = IsRiverside() ? Cast<AAelorOpeningLandmark>(ObjectiveTarget()) :
        IsMeadow() ? (bMeadowCheckpointWritten ? nullptr : Cast<AAelorOpeningLandmark>(Beacon.Get())) :
        ((State.Step == EOpeningStep::Checkpoint && !bCheckpointWritten) ? Chest.Get() :
            Cast<AAelorOpeningLandmark>(ObjectiveTarget()));
    AAelorOpeningLandmark* Next = Candidate && CanUse(*Candidate) ? Candidate : nullptr;
    if (Next != Focus.Get())
    {
        Focus = Next;
        OnStateChanged.Broadcast();
    }
}

void AAelorOpeningController::PlayerTick(float DeltaTime)
{
    Super::PlayerTick(DeltaTime);
    if (!IsPlaying()) return;
    UpdateFocus();
    if (FeedbackExpires > 0 && FPlatformTime::Seconds() >= FeedbackExpires)
        SetFeedback(FText::GetEmpty(), 0);
}

void AAelorOpeningController::SetFeedback(FText Text, float Seconds)
{
    Feedback = MoveTemp(Text);
    FeedbackExpires = Seconds > 0 ? FPlatformTime::Seconds() + Seconds : 0;
    OnStateChanged.Broadcast();
}

void AAelorOpeningController::UseFocusedTarget()
{
    auto* Target = Focus.Get();
    if (!IsPlaying() || !Target || !CanUse(*Target)) return;
    if (IsRiverside()) { if (Target == RiversideLookout.Get()) InspectRiversideLookout(); return; }
    if (IsMeadow()) { if (Target == Beacon.Get()) UseMeadowBeacon(); return; }
    if (State.Step != EOpeningStep::Checkpoint && Target != ObjectiveTarget()) return;
    switch (State.Step)
    {
        case EOpeningStep::FindIsha:
            State.bOldLamp = true;
            State.Step = EOpeningStep::OpenChest;
            SetFeedback(LOCTEXT("Commission", "Isha: Veyn took my father, Oren. Please bring him home. Take our Old Lamp, then fetch a sword from the supply chest."), 11.f);
            break;
        case EOpeningStep::OpenChest:
            State.Step = EOpeningStep::ClaimSupplies;
            SetFeedback(LOCTEXT("ChestOpen", "Supply chest opened."), 3.f);
            break;
        case EOpeningStep::ClaimSupplies:
            State.bPatrolSword = true;
            State.Medicine = 2;
            State.Step = EOpeningStep::EquipSword;
            SetFeedback(LOCTEXT("LootClaimed", "Taken from the supply chest: Patrol Sword and two healing draughts."), 4.f);
            break;
        case EOpeningStep::EquipSword:
            if (auto* OpeningPawn = Cast<AAelorOpeningPawn>(GetPawn()); OpeningPawn && OpeningPawn->EquipSwordVisual())
            {
                State.bSwordEquipped = true;
                State.Step = EOpeningStep::Checkpoint;
                WriteCheckpoint();
            }
            else SetFeedback(LOCTEXT("EquipFailed", "The patrol sword could not be equipped. Try again."), 4.f);
            break;
        case EOpeningStep::Checkpoint:
            if (!bCheckpointWritten && Target == Chest.Get()) WriteCheckpoint();
            break;
    }
    UpdateFocus();
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: opening step=%d lamp=%d sword=%d equipped=%d medicine=%d saved=%d"),
        static_cast<int32>(State.Step), State.bOldLamp, State.bPatrolSword, State.bSwordEquipped, State.Medicine, bCheckpointWritten);
}
void AAelorOpeningController::WriteCheckpoint()
{
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || bCheckpointWritten ||
        State.Step != EOpeningStep::Checkpoint) return;
    auto* Save = CastChecked<UAelorOpeningSave>(UGameplayStatics::CreateSaveGameObject(UAelorOpeningSave::StaticClass()));
    Save->Progress = State;
    bCheckpointWritten = UGameplayStatics::SaveGameToSlot(Save, OpeningSlot, 0);
    SetFeedback(bCheckpointWritten ? LOCTEXT("Saved", "Patrol sword equipped. Checkpoint saved.")
        : LOCTEXT("SaveFailed", "Checkpoint not saved. Try again at the supply chest."), 5.f);
}
#undef LOCTEXT_NAMESPACE
