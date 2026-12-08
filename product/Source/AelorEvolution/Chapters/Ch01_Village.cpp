#include "Engine/OverlapResult.h"
#include "Misc/ScopeExit.h"
#include "Chapters/Ch01_Village.h"
#include "AnimationRuntime.h"
#include "Chapters/Ch01_Outpost.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Chapters/Ch02_Meadow.h"
#include "UI/AelorOpeningUI.h"
#include "UI/AelorInventoryPanel.h"
#include "UI/AelorSkillPanel.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Engine/SkyLight.h"
#include "Animation/AnimInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/TargetPoint.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "InputModifiers.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "AelorOpening"
namespace
{
const FString OpeningSlot(TEXT("Aelor_Opening_Auto_v1"));
const FString CampaignSlots[] = { TEXT("Aelor_Campaign_Auto_A"), TEXT("Aelor_Campaign_Auto_B") };
const FName SwordSocket(TEXT("hand_r"));
const FName ArmorBone(TEXT("spine_03"));
constexpr float Reach = 215.f;
constexpr float HomewardUnregistrationBudgetMs = 4.f;

IConsoleVariable* FindUnregistrationBudget()
{
    return IConsoleManager::Get().FindConsoleVariable(TEXT("s.UnregisterComponentsTimeLimit"));
}

}

UAelorOpeningSave* AAelorOpeningController::ReadOpeningSaveSlot(const FString& Slot)
{
    TArray<uint8> Bytes;
    if (!UGameplayStatics::LoadDataFromSlot(Bytes, Slot, 0)) return nullptr;

    // Aelor's legacy gameplay versions also use Unreal's GVAS container.
    // Other data would take the engine's untagged legacy deserialization path.
    constexpr uint8 SaveGameTag[] = {'G', 'V', 'A', 'S'};
    constexpr int32 VersionOffset = sizeof(SaveGameTag);
    int32 FileVersion = 0;
    if (Bytes.Num() >= VersionOffset + static_cast<int32>(sizeof(FileVersion)) &&
        FMemory::Memcmp(Bytes.GetData(), SaveGameTag, VersionOffset) == 0)
    {
        FMemory::Memcpy(&FileVersion, Bytes.GetData() + VersionOffset, sizeof(FileVersion));
        if (FileVersion >= 1 && FileVersion <= 3)
            return Cast<UAelorOpeningSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    }
    UE_LOG(LogTemp, Warning, TEXT("Aelor: rejected invalid save container slot=%s"), *Slot);
    return nullptr;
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
    Boom = CreateDefaultSubobject<UAelorOpeningSpringArm>(TEXT("CameraBoom"));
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
    Sword = CreateDefaultSubobject<UAelorPatrolBladeComponent>(TEXT("PatrolSword"));
    Sword->SetupAttachment(GetMesh(), SwordSocket);
    Sword->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Sword->SetVisibility(false);

    DraughtProp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DraughtProp"));
    DraughtProp->SetupAttachment(GetMesh());
    DraughtProp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    DraughtProp->SetVisibility(false);

    WornArmor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RuinsWardArmor"));
    WornArmor->SetupAttachment(GetMesh(), ArmorBone);
    WornArmor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    WornArmor->SetCanEverAffectNavigation(false);
    WornArmor->SetVisibility(false);
    WornArmor->SetLightingChannels(true, true, false);

    Mapping = CreateDefaultSubobject<UInputMappingContext>(TEXT("OpeningInput"));
    MoveAction = CreateDefaultSubobject<UInputAction>(TEXT("Move"));
    MoveAction->ValueType = EInputActionValueType::Axis2D;
    LookAction = CreateDefaultSubobject<UInputAction>(TEXT("Look"));
    LookAction->ValueType = EInputActionValueType::Axis2D;
    JumpAction = CreateDefaultSubobject<UInputAction>(TEXT("Jump"));
    InteractAction = CreateDefaultSubobject<UInputAction>(TEXT("Interact"));
    PauseAction = CreateDefaultSubobject<UInputAction>(TEXT("Pause"));
    InventoryAction = CreateDefaultSubobject<UInputAction>(TEXT("Inventory"));
    Mapping->MapKey(InventoryAction, EKeys::I);
    SkillPanelAction = CreateDefaultSubobject<UInputAction>(TEXT("Skills"));
    Mapping->MapKey(SkillPanelAction, EKeys::K);
    PierceAction = CreateDefaultSubobject<UInputAction>(TEXT("PrecisionPierce"));
    Mapping->MapKey(PierceAction, EKeys::Q);
    for (const FAelorSkill& Skill : AelorSkills())
    {
        if (Skill.Id == EAelorSkill::Pierce) continue;
        auto* Action = CreateDefaultSubobject<UInputAction>(*FString::Printf(TEXT("LearnedSkill%d"), static_cast<int32>(Skill.Id)));
        LearnedSkillActions.Add(Skill.Id, Action);
        Mapping->MapKey(Action, Skill.DefaultKey);
    }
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
    DodgeAction = CreateDefaultSubobject<UInputAction>(TEXT("Dodge"));
    Mapping->MapKey(DodgeAction, EKeys::LeftAlt);
    Mapping->MapKey(DodgeAction, EKeys::Gamepad_FaceButton_Right);
    SprintAction = CreateDefaultSubobject<UInputAction>(TEXT("Sprint"));
    Mapping->MapKey(SprintAction, EKeys::LeftShift);
    ShoulderAction = CreateDefaultSubobject<UInputAction>(TEXT("SwitchShoulder"));
    Mapping->MapKey(ShoulderAction, EKeys::C);
    Mapping->MapKey(InteractAction, EKeys::E);
    LampRevealAction = CreateDefaultSubobject<UInputAction>(TEXT("RevealWithOldLamp"));
    Mapping->MapKey(LampRevealAction, EKeys::F);
    Mapping->MapKey(PauseAction, EKeys::Escape);
    Mapping->MapKey(PauseAction, EKeys::P);
    StrikeAction = CreateDefaultSubobject<UInputAction>(TEXT("Strike"));
    StrikeAction->ValueType = EInputActionValueType::Boolean;
    Mapping->MapKey(StrikeAction, EKeys::LeftMouseButton);
    AimBowAction = CreateDefaultSubobject<UInputAction>(TEXT("AimBow"));
    Mapping->MapKey(AimBowAction, EKeys::RightMouseButton);
    WeaponSwapAction = CreateDefaultSubobject<UInputAction>(TEXT("SwitchWeapon"));
    Mapping->MapKey(WeaponSwapAction, EKeys::Two);
    Bow = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("PatrolBow"));
    Bow->SetupAttachment(GetMesh(), TEXT("hand_l"));
    Bow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Bow->SetCanEverAffectNavigation(false);
    Bow->bDisableMorphTarget = true;
    Bow->SetVisibility(false);
    BowNock = CreateDefaultSubobject<USceneComponent>(TEXT("BowNock"));
    BowNock->SetupAttachment(GetMesh(), TEXT("hand_r"));
    BowNock->SetAbsolute(false, true, false);
    NockedArrow = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("NockedFieldArrow"));
    NockedArrow->SetupAttachment(BowNock);
    NockedArrow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    NockedArrow->SetCanEverAffectNavigation(false);
    NockedArrow->SetVisibility(false);
    QuickUseAction = CreateDefaultSubobject<UInputAction>(TEXT("UseQuickItem"));
    QuickUseAction->ValueType = EInputActionValueType::Boolean;
    Mapping->MapKey(QuickUseAction, EKeys::Four);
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
        auto* HeroMesh = AelorArrivalAssets::FindLoaded<USkeletalMesh>(AelorArrivalAssets::Greystone);
        if (!HeroMesh) HeroMesh = LoadObject<USkeletalMesh>(nullptr, AelorArrivalAssets::Greystone);
        GetMesh()->SetSkeletalMesh(HeroMesh);
        // Paragon's blade/shield are skinned into Greystone, not the PatrolSword component.
        // Equipped inventory controls whether the source blade is visible.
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
        UClass* Anim = AelorArrivalAssets::FindLoaded<UClass>(AelorArrivalAssets::TravelAnim);
        if (!Anim) Anim = LoadClass<UAnimInstance>(nullptr, AelorArrivalAssets::TravelAnim);
        if (Anim) GetMesh()->SetAnimInstanceClass(Anim);
    }
}

void AAelorOpeningPawn::UnPossessed()
{
    if (auto* Manager = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(MappingOwner.Get()))
        Manager->RemoveMappingContext(Mapping);
    MappingOwner.Reset();
    StopSprint();
    StopSprintMovement();
    CancelDodge();
    CancelStrike();
    CancelDraught();
    CancelBow();
    ClearArrows();
    Super::UnPossessed();
}

void AAelorOpeningPawn::SetupPlayerInputComponent(UInputComponent* Component)
{
    Super::SetupPlayerInputComponent(Component);
    if (auto* Input = Cast<UEnhancedInputComponent>(Component))
    {
        Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AAelorOpeningPawn::Move);
        Input->BindAction(MoveAction, ETriggerEvent::Completed, this, &AAelorOpeningPawn::StopSprintMovement);
        Input->BindAction(MoveAction, ETriggerEvent::Canceled, this, &AAelorOpeningPawn::StopSprintMovement);
        Input->BindAction(SprintAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::StartSprint);
        Input->BindAction(SprintAction, ETriggerEvent::Completed, this, &AAelorOpeningPawn::StopSprint);
        Input->BindAction(SprintAction, ETriggerEvent::Canceled, this, &AAelorOpeningPawn::StopSprint);
        Input->BindAction(ShoulderAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::SwitchShoulder);
        Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AAelorOpeningPawn::Look);
        Input->BindAction(DodgeAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::StartDodge);
        Input->BindAction(JumpAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::JumpPressed);
        Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &AAelorOpeningPawn::JumpReleased);
        Input->BindAction(JumpAction, ETriggerEvent::Canceled, this, &AAelorOpeningPawn::JumpReleased);
        Input->BindAction(InteractAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::Interact);
        Input->BindAction(LampRevealAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::RevealWithLamp);
        Input->BindAction(PauseAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::Pause);
        Input->BindAction(InventoryAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::ToggleInventory);
        Input->BindAction(StrikeAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::PressPrimary);
        Input->BindAction(StrikeAction, ETriggerEvent::Completed, this, &AAelorOpeningPawn::ReleasePrimary);
        Input->BindAction(SkillPanelAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::ToggleSkills);
        Input->BindAction(PierceAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::StartPierce);
        Input->BindAction(PierceAction, ETriggerEvent::Completed, this, &AAelorOpeningPawn::ReleasePierce);
        Input->BindAction(PierceAction, ETriggerEvent::Canceled, this, &AAelorOpeningPawn::CancelPierce);
        for (const auto& Entry : LearnedSkillActions)
            Input->BindAction(Entry.Value, ETriggerEvent::Started, this, &AAelorOpeningPawn::StartLearnedSkill, Entry.Key);
        Input->BindAction(StrikeAction, ETriggerEvent::Canceled, this, &AAelorOpeningPawn::CancelPrimary);
        Input->BindAction(AimBowAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::StartWeaponDefense);
        Input->BindAction(AimBowAction, ETriggerEvent::Completed, this, &AAelorOpeningPawn::StopWeaponDefense);
        Input->BindAction(AimBowAction, ETriggerEvent::Canceled, this, &AAelorOpeningPawn::StopWeaponDefense);
        Input->BindAction(WeaponSwapAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::SwitchWeapons);
        Input->BindAction(QuickUseAction, ETriggerEvent::Started, this, &AAelorOpeningPawn::UseDraught);
    }
}

void AAelorOpeningPawn::Move(const FInputActionValue& Value)
{
    if (bStriking || bDrinking || bDodging || GuardMontage || HurtMontage || !Controller || !CastChecked<AAelorOpeningController>(Controller)->IsPlaying()) return;
    const FVector2D Axis = Value.Get<FVector2D>().GetClampedToMaxSize(1.f);
    bSprintForward = Axis.Y >= .6f;
    UpdateGait();
    const FRotationMatrix Yaw(FRotator(0, Controller->GetControlRotation().Yaw, 0));
    if (!Axis.IsNearlyZero()) CastChecked<AAelorOpeningController>(Controller)->NoteArrivalMoveInput();
    AddMovementInput(Yaw.GetUnitAxis(EAxis::X), Axis.Y);
    AddMovementInput(Yaw.GetUnitAxis(EAxis::Y), Axis.X);
}

void AAelorOpeningPawn::StartSprint()
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    bSprintHeld = PC && PC->IsPlaying() && FPlatformTime::Seconds() >= GameplayInputResumedAt;
    UpdateGait();
}

void AAelorOpeningPawn::StopSprint()
{
    bSprintHeld = false;
    UpdateGait();
}

void AAelorOpeningPawn::StopSprintMovement()
{
    bSprintForward = false;
    UpdateGait();
}

void AAelorOpeningPawn::UpdateGait()
{
    auto* Movement = GetCharacterMovement();
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    const bool bSprint = bSprintHeld && bSprintForward && PC && PC->IsPlaying() &&
        PC->GetOpeningState().CurrentHealth > 0 && Movement->IsMovingOnGround() &&
        !bStriking && !bDrinking && !bDodging && !GuardMontage && !HurtMontage && !bBowAiming;
    Movement->MaxWalkSpeed = bBowAiming ? 182.f : bSprint ? 650.f : 435.f;
}

void AAelorOpeningPawn::SwitchShoulder()
{
    if (const auto* PC = Cast<AAelorOpeningController>(Controller);
        PC && PC->IsPlaying() && PC->GetOpeningState().CurrentHealth > 0 &&
        FPlatformTime::Seconds() >= GameplayInputResumedAt)
    {
        ShoulderSign *= -1.f;
    }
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
    if (!bStriking && !bDrinking && !bDodging && !HurtMontage && !bBowAiming) if (auto* PC = Cast<AAelorOpeningController>(Controller)) PC->UseFocusedTarget();
}

void AAelorOpeningPawn::RevealWithLamp()
{
    if (!IsBusyForInventory() && !bBowAiming)
        if (auto* PC = Cast<AAelorOpeningController>(Controller)) PC->TryRevealRuins();
}

void AAelorOpeningPawn::Pause()
{
    if (auto* PC = Cast<AAelorOpeningController>(Controller)) PC->TogglePause();
}

void AAelorOpeningPawn::JumpPressed()
{
    if (const auto* PC = Cast<AAelorOpeningController>(Controller); PC && PC->IsPlaying() && !bStriking && !bDrinking && !bDodging && !HurtMontage)
    {
        StopWeaponDefense();
        Jump();
    }
}

void AAelorOpeningPawn::ToggleInventory()
{
    if (auto* PC = Cast<AAelorOpeningController>(Controller)) PC->ToggleInventory();
}

bool AAelorOpeningPawn::IsBusyForInventory() const
{
    return bStriking || bDrinking || bDodging || HurtMontage || !GetCharacterMovement()->IsMovingOnGround();
}

void AAelorOpeningPawn::SetSwordVisible(bool bVisible)
{
    const bool bShowNative = bVisible && !Sword->GetStaticMesh();
    for (const FName Bone : {UAelorPatrolBladeComponent::NativeBladeHeel, UAelorPatrolBladeComponent::NativeBladeTip})
    {
        if (bShowNative) GetMesh()->UnHideBoneByName(Bone);
        else GetMesh()->HideBoneByName(Bone, PBO_None);
    }
    Sword->SetVisibility(bVisible);
}

bool AAelorOpeningPawn::EquipSwordVisual(FName Id)
{
    if (!GetMesh()->DoesSocketExist(SwordSocket)) return false;
    const bool bRidgeSword = Id == FAelorInventory::RidgeSword;
    if (!bRidgeSword && GetMesh()->GetBoneIndex(UAelorPatrolBladeComponent::NativeBladeHeel) != INDEX_NONE &&
        GetMesh()->GetBoneIndex(UAelorPatrolBladeComponent::NativeBladeTip) != INDEX_NONE)
    {
        Sword->SetStaticMesh(nullptr);
        Sword->SetRelativeTransform(FTransform::Identity);
        Sword->UseNativeBlade(true);
        SetSwordVisible(!bBowActive);
        PrimeSwordAssets();
        UE_LOG(LogTemp, Display, TEXT("Aelor: Patrol Sword uses the Greystone blade bones for grip, contact and trail"));
        return true;
    }
    const TCHAR* Path = bRidgeSword ? AelorArrivalAssets::RidgeSword : AelorArrivalAssets::PatrolSword;
    auto* SwordMesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(Path);
    if (!SwordMesh) SwordMesh = LoadObject<UStaticMesh>(nullptr, Path);
    if (!SwordMesh) return false;
    const auto* GripSocket = SwordMesh->FindSocket(TEXT("BladeGrip"));
    if (bRidgeSword && (!GripSocket || !SwordMesh->FindSocket(UAelorPatrolBladeComponent::BladeHeel) ||
        !SwordMesh->FindSocket(UAelorPatrolBladeComponent::BladeTip))) return false;
    // Hidden built-in blade bones have zero scale in the evaluated pose.
    // Read the equipped rig's reference transforms to recover their grip geometry.
    const USkeletalMesh* Rig = GetMesh()->GetSkeletalMeshAsset();
    if (!Rig) return false;
    const FReferenceSkeleton& Ref = Rig->GetRefSkeleton();
    const int32 HandIndex = Ref.FindBoneIndex(SwordSocket);
    const int32 HeelIndex = Ref.FindBoneIndex(TEXT("sword_bottom"));
    const int32 TipIndex = Ref.FindBoneIndex(TEXT("sword_top"));
    if (HandIndex == INDEX_NONE || HeelIndex == INDEX_NONE || TipIndex == INDEX_NONE) return false;
    const FTransform Hand = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, HandIndex);
    const FVector RigHeel = Hand.InverseTransformPosition(
        FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, HeelIndex).GetLocation());
    const FVector RigTip = Hand.InverseTransformPosition(
        FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, TipIndex).GetLocation());
    Sword->UseNativeBlade(false);
    Sword->SetStaticMesh(SwordMesh);
    const FVector Heel = Sword->GetSocketTransform(UAelorPatrolBladeComponent::BladeHeel, RTS_Component).GetLocation();
    const FVector Tip = Sword->GetSocketTransform(UAelorPatrolBladeComponent::BladeTip, RTS_Component).GetLocation();
    const FQuat GripRotation = FQuat::FindBetweenNormals((Tip - Heel).GetSafeNormal(), (RigTip - RigHeel).GetSafeNormal());
    const FVector Grip = GripSocket ? GripSocket->RelativeLocation : Heel;
    Sword->SetRelativeLocationAndRotation(RigHeel - GripRotation.RotateVector(Grip), GripRotation);
    UE_LOG(LogTemp, Display, TEXT("Aelor: sword grip rig=%s hand_heel=%s hand_tip=%s mesh_heel=%s mesh_tip=%s id=%s grip=%s"),
        *Rig->GetName(), *RigHeel.ToCompactString(), *RigTip.ToCompactString(),
        *Heel.ToCompactString(), *Tip.ToCompactString(), *Id.ToString(), *Grip.ToCompactString());
    SetSwordVisible(!bBowActive);
    PrimeSwordAssets();
    return true;
}

bool AAelorOpeningPawn::SetArmorVisual(FName Id)
{
    if (Id.IsNone())
    {
        WornArmor->SetVisibility(false);
        WornArmor->SetStaticMesh(nullptr);
        return true;
    }
    const USkeletalMesh* Rig = GetMesh()->GetSkeletalMeshAsset();
    if (Id != FAelorInventory::RuinsWard || !Rig) return false;
    const FReferenceSkeleton& Skeleton = Rig->GetRefSkeleton();
    const int32 SpineIndex = Skeleton.FindBoneIndex(ArmorBone);
    if (SpineIndex == INDEX_NONE) return false;
    UStaticMesh* Plate = LoadObject<UStaticMesh>(nullptr, AelorArrivalAssets::RuinsWardPlate);
    if (!Plate) return false;

    // The centered Fallen Soldier plate follows the upper torso in the live pose.
    // Fit in Greystone mesh space before converting to the spine's local transform.
    const FTransform Spine = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, SpineIndex);
    const FQuat MeshOrientation = GetMesh()->GetRelativeRotation().Quaternion().Inverse();
    // Clear Greystone's existing cuirass at the front while keeping the plate between the pauldrons.
    const FVector Center = Spine.GetLocation() + MeshOrientation.RotateVector(FVector(9., 0., 1.));
    WornArmor->SetStaticMesh(Plate);
    WornArmor->SetRelativeTransform(FTransform(Spine.GetRotation().Inverse() * MeshOrientation,
        Spine.InverseTransformPosition(Center), FVector(1.22, 1.34, .91)));
    WornArmor->SetVisibility(true);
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
    UAelorOpeningMenu::RestoreAudioPreference(*GetWorld());
    if (ResumeFreshPillarWorld()) return;
    if (const auto* Manual = Director()->TakeManualLoad(*GetWorld()))
    {
        FOpeningState Progress;
        if (DecodeCampaignCheckpoint(*Manual, Progress))
        {
            BeginManualResume(*Manual, MoveTemp(Progress));
            return;
        }
        SetFeedback(LOCTEXT("ManualSessionInvalid", "The manual checkpoint could not be restored."), 0.f);
    }
    if (!Director()->BootDirect(*this))
    {
        const double TitleStart = FPlatformTime::Seconds();
        OpenMenu();
        UE_LOG(LogTemp, Display, TEXT("Aelor: title input mode ready build_ms=%.1f"),
            (FPlatformTime::Seconds() - TitleStart) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorTitleInputReady"));
        if (GetWorld()->URL.HasOption(TEXT("AelorNewGame")))
        {
            EnterVillage(false);
        }
        else
        {
            FOpeningState Checkpoint;
            FName CheckpointChapter = UChapterDirectorSubsystem::VillageId;
            ReadCheckpoint(Checkpoint, CheckpointChapter);
            Director()->PrefetchFrontend(GetWorld(), CheckpointChapter);
        }
    }
}

void AAelorOpeningController::EndPlay(const EEndPlayReason::Type Reason)
{
    RestoreHomewardUnregistrationBudget();
    StopMeadowScore();
    FinishMeadowCinematic(false);
    if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
    if (HUD) HUD->RemoveFromParent();
    if (InventoryPanel) InventoryPanel->RemoveFromParent();
    if (SkillPanel) SkillPanel->RemoveFromParent();
    LockOldRiverside();
    Super::EndPlay(Reason);
}

bool UAelorOpeningSave::ResolveProgress(int32 LegacyVersion, FOpeningState& Out) const
{
    if (Version != LegacyVersion && Version != 3 && Version != 4 && Version != 5 && Version != 6 && Version != 7 && Version != 8 && Version != 9 && Version != 10 && Version != 11 && Version != CurrentVersion) return false;
    FOpeningState Decoded = Progress;
    if (Version == LegacyVersion)
    {
        Decoded.Inventory = FAelorInventory{};
        if (Progress.Medicine < 0 || (Progress.bSwordEquipped && !Progress.bPatrolSword)) return false;
        if (Progress.bOldLamp && !Decoded.Inventory.TryAdd(FAelorInventory::OldLamp, 1)) return false;
        if (Progress.bPatrolSword && !Decoded.Inventory.TryAdd(FAelorInventory::PatrolSword, 1)) return false;
        if (Progress.Medicine > 0 && !Decoded.Inventory.TryAdd(FAelorInventory::HealingDraught, Progress.Medicine)) return false;
        if (Progress.bSwordEquipped && !Decoded.Inventory.TrySetEquipment(
            FAelorInventory::PatrolSword, EAelorEquipmentSlot::Melee, true)) return false;
    }
    if (Version < 4) Decoded.Inventory.QuickItem = NAME_None;
    if (Version < 5)
    {
        Decoded.OutpostDefeats.Reset();
        Decoded.OutpostCollected.Reset();
        Decoded.bBowChestOpened = Decoded.bBowChestClaimed = false;
    }
    if (Version < 6)
    {
        Decoded.FieldArrowsSpent = 0;
        Decoded.bRidgeGuardDefeated = false;
        if (Decoded.Inventory.HasBowEquipped()) return false;
    }
    if (Decoded.XP < 0 || Decoded.Level < 1 || Decoded.Level > FOpeningState::MaxLevel ||
        Decoded.SkillPoints < 0 || (Version < 10 && Decoded.ActiveSkills != 0)) return false;
    if (Version < 9)
    {
        if (LegacyVersion == 1 && (Decoded.Level != 1 || Decoded.SkillPoints != 0)) return false;
        Decoded.bLegacyOutpostAward = !Decoded.OutpostDefeats.IsEmpty();
        Decoded.RecalculateProgression();
    }
    if (Version < 11)
        Decoded.bTwoGuardOutpost = Decoded.OutpostDefeats.Num() == 2 &&
            Decoded.OutpostDefeats.Contains(TEXT("Village_Outpost_Watch")) &&
            Decoded.OutpostDefeats.Contains(TEXT("Village_Outpost_Reaver"));
    if (Version <= 11) Decoded.PackDrops.Reset();
    if (!FAelorPackDrop::Validate(Decoded.PackDrops) || !Decoded.HasValidProgression() ||
        (LegacyVersion == 1 && !AAelorOpeningController::ValidateOutpostProgress(Decoded))) return false;
    Decoded.Medicine = 0;
    Decoded.bOldLamp = Decoded.bPatrolSword = Decoded.bSwordEquipped = false;
    int32 RidgeSwords = Decoded.Inventory.Count(FAelorInventory::RidgeSword);
    for (const auto& Drop : Decoded.PackDrops)
        if (Drop.Stack.Id == FAelorInventory::RidgeSword) RidgeSwords += Drop.Stack.Quantity;
    if (!Decoded.Inventory.IsValid() || (Decoded.bRidgeSwordClaimed && !Decoded.bRidgeGuardDefeated) ||
        RidgeSwords > static_cast<int32>(Decoded.bRidgeSwordClaimed)) return false;
    Out = MoveTemp(Decoded);
    return true;
}

bool AAelorOpeningController::DecodeCampaignCheckpoint(const UAelorOpeningSave& Data, FOpeningState& Out, FName* RecoveryAnchor)
{
    const auto* Save = &Data;
    FOpeningState P;
    if (Save->Progress.Ending != EAelorEnding::None)
    {
        if (Save->Version < 8 ||
            (Save->Progress.Ending != EAelorEnding::ReunionPending && Save->Progress.Ending != EAelorEnding::Complete &&
                Save->Progress.Ending != EAelorEnding::CreditsPending) ||
            Save->ChapterId != UChapterDirectorSubsystem::VillageId || Save->CheckpointId != TEXT("Ch01_Homecoming") ||
            !Save->bRiversideRampageDefeated || !Save->bRiversideOrenRescued ||
            !HasRiversideBeaconHistory(Save->LitBeaconIds) || !Save->ResolveProgress(2, P) || !CanUseVillagePortal(P) ||
            P.CurrentHealth <= 0 || P.CurrentHealth > P.MaxHealth ||
            P.Level < 1 || P.Level > 30 || P.XP < 0 || P.SkillPoints < 0) return false;
        if (RecoveryAnchor) *RecoveryAnchor = Save->CheckpointId;
        Out = MoveTemp(P);
        return true;
    }
    if (Save->ChapterId == UChapterDirectorSubsystem::MeadowId)
    {
        FName ResolvedAnchor;
        if (!Save->bMeadowCampaignEligible || !Save->ResolveProgress(2, P) ||
            !CanUseVillagePortal(P) || !DecodeMeadowHistory(*Save, 3, &ResolvedAnchor) ||
            P.CurrentHealth <= 0 || P.CurrentHealth > P.MaxHealth ||
            P.Level < 1 || P.Level > 30 || P.XP < 0 || P.SkillPoints < 0)
            return false;
        if (RecoveryAnchor) *RecoveryAnchor = ResolvedAnchor;
        Out = MoveTemp(P);
        return true;
    }
    if (Save->ChapterId == UChapterDirectorSubsystem::RiversideId)
    {
        if (Save->CheckpointId != UChapterDirectorSubsystem::RiversideId ||
            !Save->ResolveProgress(2, P) || P.Step != EOpeningStep::Checkpoint ||
            !HasRiversideBeaconHistory(Save->LitBeaconIds) ||
            P.Inventory.Count(FAelorInventory::OldLamp) != 1 || P.Inventory.Count(FAelorInventory::PatrolSword) != 1 ||
            P.CurrentHealth <= 0 || P.CurrentHealth > P.MaxHealth ||
            P.Level < 1 || P.Level > 30 || P.XP < 0 || P.SkillPoints < 0)
            return false;
        if (RecoveryAnchor) *RecoveryAnchor = Save->CheckpointId;
        Out = MoveTemp(P);
        return true;
    }
    if (!Save->ResolveProgress(1, P) || (P.bVillagePortalRestored && !CanUseVillagePortal(P))) return false;
    const FName ExpectedAnchor = P.OutpostDefeats.IsEmpty() ? TEXT("Ch01_SwordCheckpoint") : TEXT("Ch01_OutpostCheckpoint");
    if (Save->Version >= 3 &&
        (Save->ChapterId != UChapterDirectorSubsystem::VillageId || Save->CheckpointId != ExpectedAnchor))
        return false;
    if (P.Step != EOpeningStep::Checkpoint || P.Inventory.Count(FAelorInventory::OldLamp) != 1 ||
        P.Inventory.Count(FAelorInventory::PatrolSword) != 1 ||
        (Save->Version < 4
            ? P.Inventory.Count(FAelorInventory::HealingDraught) != 2
            : P.Inventory.Count(FAelorInventory::HealingDraught) > 2) ||
        P.CurrentHealth <= 0 || P.CurrentHealth > P.MaxHealth || P.MaxHealth != 100 ||
        (Save->Version == 1 && !P.Inventory.HasSwordEquipped())) return false;
    if (RecoveryAnchor) *RecoveryAnchor = ExpectedAnchor;
    Out = MoveTemp(P);
    return true;
}
const UAelorOpeningSave* AAelorOpeningController::ReadCampaignJournal(
    int32& Slot, FOpeningState& Out, bool* bRejectedJournal) const
{
    Slot = INDEX_NONE;
    if (bRejectedJournal) *bRejectedJournal = false;
    const UAelorOpeningSave* Latest = nullptr;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(CampaignSlots); ++Index)
    {
        auto* Save = ReadOpeningSaveSlot(CampaignSlots[Index]);
        FOpeningState Decoded;
        if (!Save || Save->CampaignGeneration <= 0)
        {
            if (bRejectedJournal && UGameplayStatics::DoesSaveGameExist(CampaignSlots[Index], 0))
                *bRejectedJournal = true;
            continue;
        }
        const bool bNewer = !Latest || Save->CampaignGeneration > Latest->CampaignGeneration;
        if (!bNewer && !bRejectedJournal) continue;
        Save->NormalizeLegacyBeaconHistory();
        if (!DecodeCampaignCheckpoint(*Save, Decoded))
        {
            if (bRejectedJournal) *bRejectedJournal = true;
            continue;
        }
        if (!bNewer) continue;
        Latest = Save;
        Out = MoveTemp(Decoded);
        Slot = Index;
    }
    return Latest;
}

bool AAelorOpeningController::WriteCampaignJournal(UAelorOpeningSave& Save)
{
    FOpeningState Decoded;
    if (!DecodeCampaignCheckpoint(Save, Decoded)) return false;
    int32 LatestSlot;
    const auto* Latest = ReadCampaignJournal(LatestSlot, Decoded);
    if (Latest && Latest->CampaignGeneration == MAX_int64) return false;
    Save.CampaignGeneration = Latest ? Latest->CampaignGeneration + 1 : 1;
    const FString& Slot = CampaignSlots[LatestSlot == 0 ? 1 : 0];
    // Rotate writes so a failed or interrupted write leaves the last valid entry readable.
    Save.ManualSavedAt = FDateTime{};
    if (!UGameplayStatics::SaveGameToSlot(&Save, Slot, 0)) return false;
    RunCheckpoint = &Save;
    return true;
}

bool AAelorOpeningController::ReadCheckpoint(FOpeningState& Out, FName& Chapter, bool* bRejectedJournal, const UAelorOpeningSave** Snapshot) const
{
    if (Snapshot) *Snapshot = nullptr;
    int32 Slot;
    if (const auto* Save = ReadCampaignJournal(Slot, Out, bRejectedJournal))
    {
        if (Snapshot) *Snapshot = Save;
        Chapter = Save->ChapterId;
        UE_LOG(LogTemp, Verbose, TEXT("Aelor: campaign checkpoint selected slot=%d generation=%lld chapter=%s"),
            Slot, static_cast<long long>(Save->CampaignGeneration), *Chapter.ToString());
        return true;
    }
    const auto* Legacy = ReadOpeningSaveSlot(OpeningSlot);
    Chapter = UChapterDirectorSubsystem::VillageId;
    if (!Legacy || !DecodeCampaignCheckpoint(*Legacy, Out)) return false;
    if (Snapshot) *Snapshot = Legacy;
    return true;
}

bool AAelorOpeningController::HasCheckpoint() const
{
    FOpeningState Progress;
    FName Chapter;
    return ReadCheckpoint(Progress, Chapter);
}

FText AAelorOpeningController::ContinueReason(bool bCanContinue) const
{
    if (bCanContinue)
    {
        FOpeningState Progress;
        FName Chapter;
        bool bRejectedJournal = false;
        if (ReadCheckpoint(Progress, Chapter, &bRejectedJournal) && bRejectedJournal)
            return LOCTEXT("RecoveredSave", "A checkpoint could not be read. Continue will load the latest usable checkpoint.");
        return FText::GetEmpty();
    }
    if (UGameplayStatics::DoesSaveGameExist(OpeningSlot, 0) ||
        UGameplayStatics::DoesSaveGameExist(CampaignSlots[0], 0) ||
        UGameplayStatics::DoesSaveGameExist(CampaignSlots[1], 0))
        return LOCTEXT("InvalidSave", "The checkpoint could not be read.");
    return LOCTEXT("NoSave", "No checkpoint yet.");
}

void AAelorOpeningController::EnterVillage(bool bContinue)
{
    if (Mode != EMode::Title || Director()->IsPending())
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: frontend action gated mode=%d pending=%d"),
            static_cast<int32>(Mode), Director()->IsPending());
        return;
    }
    FName Destination = UChapterDirectorSubsystem::VillageId;
    if (bContinue)
    {
        bool bRejectedJournal = false;
        const UAelorOpeningSave* Snapshot = nullptr;
        if (!ReadCheckpoint(ArrivalProgress, Destination, &bRejectedJournal, &Snapshot))
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: Title Continue found no eligible checkpoint"));
            OpenMenu();
            return;
        }
        ArrivalCheckpoint = Snapshot;
        UE_LOG(LogTemp, Display, TEXT("Aelor: Title Continue destination=%s ending=%d level=%d xp=%d rejected_journal=%d"),
            *Destination.ToString(), static_cast<int32>(ArrivalProgress.Ending), ArrivalProgress.Level,
            ArrivalProgress.XP, bRejectedJournal);
    }
    else
    {
        ArrivalProgress = FOpeningState{};
        ArrivalCheckpoint = nullptr;
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: Village frontend action=%s"), bContinue ? TEXT("Continue") : TEXT("NewGame"));
    CSV_EVENT_GLOBAL(TEXT("AelorVillageFrontend %s"), bContinue ? TEXT("Continue") : TEXT("NewGame"));
    bContinueRequested = bContinue;
    if (!Director()->StreamToChapter(GetWorld(), Destination))
        ShowArrivalFailure();
}

void AAelorOpeningController::StartNewGame()
{
    if (Mode == EMode::Ending)
    {
        UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Maps/L_Frontend")), true, TEXT("AelorNewGame"));
        return;
    }
    EnterVillage(false);
}
void AAelorOpeningController::ContinueGame() { EnterVillage(true); }

FText AAelorOpeningController::LoadingText() const
{
    if (ArrivalChapter == UChapterDirectorSubsystem::MeadowId)
        return LOCTEXT("LoadingMeadow", "Opening the meadow road…");
    if (ArrivalChapter == UChapterDirectorSubsystem::RiversideId)
        return LOCTEXT("LoadingRiverside", "Opening the river valley…");
    return LOCTEXT("LoadingVillage", "Entering the village…");
}

void AAelorOpeningController::BeginArrival(FName ChapterId, double RequestTime, bool bDiagnostic)
{
    StopMeadowScore();
    bArrivalDiagnostic = bDiagnostic;
    ArrivalRequestTime = RequestTime;
    bArrivalMoveRequested = false;
    ArrivalChapter = ChapterId;
    ModeBeforeArrival = Mode;
    if (Mode != EMode::Title) bContinueRequested = false;
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn()))
    {
        Hero->StopSprint();
        Hero->CancelDodge();
        Hero->CancelStrike();
        Hero->CancelDraught();
    }
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn()))
    {
        Hero->CancelBow();
        Hero->ClearArrows();
    }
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
            if (Target->Kind != EOpeningLandmark::Isha && Target->Kind != EOpeningLandmark::SwordChest) continue;
            auto*& Found = Target->Kind == EOpeningLandmark::Isha ? DestIsha : DestChest;
            if (Found) return false;
            Found = Target;
        }
    if (!DestIsha || !DestChest ||
        FVector::Dist2D(DestIsha->GetActorLocation(), DestChest->GetActorLocation()) < 200.) return false;
    const APlayerStart* Arrival = &Start;
    if (ArrivalProgress.Step == EOpeningStep::Checkpoint && ArrivalProgress.Ending == EAelorEnding::None)
    {
        Arrival = nullptr;
        const FName AnchorTag = ArrivalProgress.OutpostDefeats.IsEmpty()
            ? TEXT("Ch01_SwordCheckpoint") : TEXT("Ch01_OutpostCheckpoint");
        for (AActor* Actor : Level->Actors)
            if (const auto* Point = Cast<APlayerStart>(Actor); IsValid(Point) && Point->PlayerStartTag == AnchorTag)
            {
                Arrival = Point;
                break;
            }
        if (!Arrival) return false;
    }
    const bool bFreshCampaign = ModeBeforeArrival == EMode::Title && !bContinueRequested && !bArrivalDiagnostic;
    TOptional<FTransform> Exterior;
    if (bFreshCampaign || ArrivalProgress.Ending != EAelorEnding::None)
    {
        // Both journeys use the exterior road from ConfigureVillageApproach.
        const FVector Road(600, 460, 0);
        const FVector TraceStart = Road + FVector(0, 0, 220);
        const FVector TraceEnd = Road - FVector(0, 0, 70);
        const ULevel* RetiringLevel = bReturnToVillage && RiversideArrival.IsValid()
            ? RiversideArrival->GetLevel() : nullptr;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(VillageExteriorRoad), false, GetPawn());
        FHitResult Floor;
        while (GetWorld()->LineTraceSingleByChannel(Floor, TraceStart, TraceEnd, ECC_Visibility, Query))
        {
            const AActor* Support = Floor.GetActor();
            if (!Support || !RetiringLevel || Support->GetLevel() != RetiringLevel) break;
            Query.AddIgnoredActor(Support);
        }
        if (!Floor.bBlockingHit || Floor.bStartPenetrating || !Floor.GetActor() ||
            Floor.GetActor()->GetLevel() != Level || Floor.ImpactNormal.Z < .72)
            return false;
        const FVector Facing = FVector(-400, 400, 0) - Road;
        Exterior.Emplace(Facing.Rotation(), FVector(Floor.ImpactPoint) + FVector(0, 0, 94));
    }
    if (!SpawnAt(*Arrival, ArrivalProgress, DestIsha, DestChest, [this]
    {
        return !bReturnToVillage || CommitVillageReturn(ArrivalProgress);
    }, Exterior.IsSet() ? &Exterior.GetValue() : nullptr)) return false;
    if (bReturnToVillage && RiversideArrival.IsValid())
    {
        HomewardRetiringLevel = RiversideArrival->GetLevel();
        HomewardRetirementDeadline = FPlatformTime::Seconds() + 20.;
        // Keep incremental retirement enabled while the return loading view
        // covers the old scene. The journal and Village pawn are already committed.
        if (IConsoleVariable* Budget = FindUnregistrationBudget();
            Budget && Budget->GetFloat() > 0.f && Budget->GetFloat() < HomewardUnregistrationBudgetMs &&
            (Budget->GetFlags() & ECVF_SetByMask) < ECVF_SetByCommandline)
        {
            PreviousHomewardUnregistrationBudgetMs = Budget->GetFloat();
            Budget->SetWithCurrentPriority(HomewardUnregistrationBudgetMs);
            UE_LOG(LogTemp, Display, TEXT("Aelor: Homeward component retirement budget %.1f -> %.1f ms"),
                PreviousHomewardUnregistrationBudgetMs.GetValue(), Budget->GetFloat());
        }
    }
    bReturnToVillage = false;
    LockOldMeadow();
    LockOldRiverside();
    Isha = DestIsha;
    Chest = DestChest;
    BindVillageApproach(*Level);
    bVillageSkyRefreshPending = !bArrivalDiagnostic && ArrivalProgress.Ending == EAelorEnding::None;
    if (ArrivalProgress.Ending == EAelorEnding::None)
    {
        BindOutpost(*Level);
        BindRidge(*Level);
    }
    return true;
}

bool AAelorOpeningController::SpawnAt(const AActor& Arrival, const FOpeningState& Progress,
    const AActor* IgnoreFirst, const AActor* IgnoreSecond, TFunctionRef<bool()> Commit, const FTransform* OverrideAnchor)
{
    const FVector Anchor = OverrideAnchor ? OverrideAnchor->GetLocation() : Arrival.GetActorLocation();
    const FRotator Facing = OverrideAnchor ? OverrideAnchor->Rotator() : Arrival.GetActorRotation();
    UWorld* World = GetWorld();
    const ULevel* RetiringLevel = bReturnToVillage && RiversideArrival.IsValid()
        ? RiversideArrival->GetLevel() : nullptr;
    FHitResult Floor;
    FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(OpeningArrivalFloor), false, GetPawn());
    const FVector TraceStart = Anchor - FVector(0, 0, 45);
    const FVector TraceEnd = Anchor - FVector(0, 0, 155);
    while (World->LineTraceSingleByChannel(Floor, TraceStart, TraceEnd, ECC_Visibility, FloorQuery))
    {
        const AActor* Support = Floor.GetActor();
        if (!Support || !RetiringLevel || Support->GetLevel() != RetiringLevel) break;
        FloorQuery.AddIgnoredActor(Support);
    }
    if (!Floor.bBlockingHit || Floor.bStartPenetrating || !Floor.GetActor() || Floor.ImpactNormal.Z < .72f ||
        Anchor.Z - Floor.ImpactPoint.Z < 72. || Anchor.Z - Floor.ImpactPoint.Z > 120. ||
        Floor.GetActor() == IgnoreFirst || Floor.GetActor() == IgnoreSecond ||
        (Progress.Ending != EAelorEnding::None && Floor.GetActor()->GetLevel() != Arrival.GetLevel()))
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: arrival floor rejected anchor=%s support=%s hit=%s start_inside=%d"),
            *GetNameSafe(&Arrival), *GetNameSafe(Floor.GetActor()), *Floor.ImpactPoint.ToCompactString(),
            Floor.bStartPenetrating);
        return false;
    }
    TArray<AActor*> SuspendedCollision;
    bool bCommitted = false;
    ON_SCOPE_EXIT
    {
        if (!bCommitted)
            for (AActor* Actor : SuspendedCollision)
                if (IsValid(Actor)) Actor->SetActorEnableCollision(true);
    };
    if (RetiringLevel)
    {
        const auto* Capsule = GetDefault<AAelorOpeningPawn>()->GetCapsuleComponent();
        const FName Profile = Capsule->GetCollisionProfileName();
        const FCollisionShape Shape = FCollisionShape::MakeCapsule(
            Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(HomewardArrivalClearance), false, GetPawn());
        TArray<FOverlapResult> Overlaps;
        World->OverlapMultiByProfile(Overlaps, Anchor, FQuat::Identity, Profile, Shape, Query);
        // Only deactivate blockers owned by the exact Riverside instance being retired.
        // A rejected arrival restores them before returning control to Riverside.
        for (const FOverlapResult& Hit : Overlaps)
            if (AActor* Actor = Hit.GetActor(); Hit.bBlockingHit && IsValid(Actor) &&
                Actor->GetLevel() == RetiringLevel && Actor->GetActorEnableCollision())
            {
                Actor->SetActorEnableCollision(false);
                SuspendedCollision.Add(Actor);
            }
        if (World->OverlapBlockingTestByProfile(Anchor, FQuat::Identity, Profile, Shape, Query))
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: Homeward clearance blocked at %s"), *Anchor.ToCompactString());
            return false;
        }
        UE_LOG(LogTemp, Display, TEXT("Aelor: Homeward support level=%s actor=%s normal_z=%.3f capsule_clear=1 retired_blockers=%d"),
            *Arrival.GetLevel()->GetPathName(), *Floor.GetActor()->GetName(),
            Floor.ImpactNormal.Z, SuspendedCollision.Num());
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
        AAelorOpeningPawn::StaticClass(), SpawnPoint, Facing, Spawn);
    if (bPreviousCollision) PreviousPawn->SetActorEnableCollision(true);
    if (!OpeningPawn)
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: arrival capsule rejected at %s"), *SpawnPoint.ToCompactString());
        return false;
    }
    // The new pawn initializes presentation on BeginPlay. Restore before transferring focus.
    if (Progress.Inventory.HasSwordEquipped() && !OpeningPawn->EquipSwordVisual(Progress.Inventory.InSlot(EAelorEquipmentSlot::Melee)))
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: saved sword could not attach at chapter arrival"));
        OpeningPawn->Destroy();
        return false;
    }
    if (!OpeningPawn->SetArmorVisual(Progress.Inventory.InSlot(EAelorEquipmentSlot::Armor)))
        UE_LOG(LogTemp, Warning, TEXT("Aelor: saved armor visual could not attach at chapter arrival"));
    Possess(OpeningPawn);
    if (GetPawn() != OpeningPawn || !Commit())
    {
        OpeningPawn->Destroy();
        if (IsValid(PreviousPawn)) Possess(PreviousPawn);
        return false;
    }
    bCommitted = true;
    if (IsValid(PreviousPawn)) PreviousPawn->Destroy();
    SetControlRotation(FRotator(-9, Facing.Yaw, 0));
    if (ArrivalRequestTime > 0.)
        UE_LOG(LogTemp, Display, TEXT("Aelor: pawn possessed id=%s ms=%.1f"),
            *ArrivalChapter.ToString(), (FPlatformTime::Seconds() - ArrivalRequestTime) * 1000.);
    CSV_EVENT_GLOBAL(TEXT("AelorChapterPossessed %s"), *ArrivalChapter.ToString());
    return true;
}

void AAelorOpeningController::RestoreHomewardUnregistrationBudget()
{
    if (!PreviousHomewardUnregistrationBudgetMs.IsSet()) return;
    if (IConsoleVariable* Budget = FindUnregistrationBudget();
        Budget && Budget->GetFloat() == HomewardUnregistrationBudgetMs &&
        (Budget->GetFlags() & ECVF_SetByMask) < ECVF_SetByCommandline)
        Budget->SetWithCurrentPriority(PreviousHomewardUnregistrationBudgetMs.GetValue());
    PreviousHomewardUnregistrationBudgetMs.Reset();
}

void AAelorOpeningController::CompleteArrival(bool bDirect)
{
    // The return checkpoint is durable. Let the retiring stream remove its
    // components before placing the cast and tracing Village camera paths.
    if (const ULevel* Source = HomewardRetiringLevel.Get(); Source && Source->bIsVisible)
    {
        if (FPlatformTime::Seconds() < HomewardRetirementDeadline)
        {
            GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(
                this, [this, bDirect] { CompleteArrival(bDirect); }));
            return;
        }
        UE_LOG(LogTemp, Warning, TEXT("Aelor: Homeward source retirement exceeded wait budget"));
    }
    if (HomewardRetirementDeadline > 0. || bVillageSkyRefreshPending)
    {
        if (HomewardRetirementDeadline > 0.)
            UE_LOG(LogTemp, Display, TEXT("Aelor: Homeward source retirement settled visible=%d now=%.6f"),
                HomewardRetiringLevel.IsValid() && HomewardRetiringLevel->bIsVisible, FPlatformTime::Seconds());
        bVillageSkyRefreshPending = false;
        RestoreHomewardUnregistrationBudget();
        HomewardRetirementDeadline = 0.;
        HomewardRetiringLevel.Reset();
        // The Village skylight may have captured while Riverside was still visible.
        // Recapture the destination with the loading screen still covering the scene.
        bool bQueuedSkyCapture = false;
        if (const auto* Host = Isha.Get())
            for (AActor* Actor : Host->GetLevel()->Actors)
                if (const auto* Light = Cast<ASkyLight>(Actor); IsValid(Light))
                    if (auto* Sky = Light->GetLightComponent(); Sky && Sky->IsRegistered() &&
                        Sky->SourceType == SLS_CapturedScene && !Sky->IsRealTimeCaptureEnabled())
                    {
                        Sky->RecaptureSky();
                        bQueuedSkyCapture = true;
                    }
        if (bQueuedSkyCapture)
        {
            USkyLightComponent::UpdateSkyCaptureContents(GetWorld());
            GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(
                this, [this, bDirect] { CompleteArrival(bDirect); }));
            UE_LOG(LogTemp, Display, TEXT("Aelor: Village skylight recapture queued after streamed arrival"));
            return;
        }
    }
    const bool bPresentMeadowEntry = !bDirect && !bMeadowEntrySeeded &&
        ActiveChapter == UChapterDirectorSubsystem::VillageId &&
        ArrivalChapter == UChapterDirectorSubsystem::MeadowId;
    if (ArrivalCheckpoint) RunCheckpoint = ArrivalCheckpoint;
    if (bArrivalDiagnostic) RunCheckpoint = nullptr;
    ArrivalCheckpoint = nullptr;
    State = ArrivalProgress;
    if (State.bBowChestClaimed)
        if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->PrimeBowAssets();
    if (!State.Inventory.QuickItem.IsNone())
        if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->PrimeDraughtAssets();
    ActiveChapter = ArrivalChapter;
    RebuildPackDrops();
    bCheckpointWritten = bContinueRequested;
    VillageRetryProgress.Reset();
    bVillageRetrySaved = false;
    if (ActiveChapter == UChapterDirectorSubsystem::VillageId && State.Step == EOpeningStep::Checkpoint &&
        State.Ending == EAelorEnding::None)
    {
        VillageRetryProgress = State;
        bVillageRetrySaved = bCheckpointWritten;
    }
    bFirstEquipPending = false;
    bFirstSwordDrawQueued = false;
    Feedback = FText::GetEmpty();
    FeedbackLane = EFeedbackLane::Status;
    FeedbackExpires = 0.;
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
        ClearOutpostRuntime(true);
        ClearRidge(true);
        PresentRiversideArrival(bDirect);
        return;
    }
    if (IsMeadow())
    {
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->SetMeadowCameraTreatment(true);
        ClearOutpostRuntime(true);
        ClearRidge(true);
        PresentMeadowArrivalRest();
        if (bFreshPillarRollback)
        {
            bFreshPillarRollback = false;
            SetFeedback(LOCTEXT("FreshPillarRollback", "The crossing failed. Your Meadow checkpoint is safe. Try the pillar again."), 6.f);
        }
        if (MeadowLit.Num() >= 2) Director()->ScheduleRiversidePrefetch();
        if (bPresentMeadowEntry) StartMeadowArrivalReveal();
        if (MeadowLit.IsEmpty() && !bMeadowArrivalShot) PresentMeadowArrivalObjective();
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow ready diagnostic_seed=%d direct=%d defeated=%d beacons=%d/3 xp=%d"),
            bMeadowEntrySeeded, bDirect, MeadowDefeated.Num(), MeadowLit.Num(), State.XP);
        return;
    }
    if (State.Ending != EAelorEnding::None)
    {
        PresentVillageEpilogue();
        return;
    }
    PresentVillageGate();
    BindVillageSwordChest();
    if (auto* Host = Isha.Get())
        if (const APawn* Hero = GetPawn()) StageVillageWelcome(*Host, *Hero, nullptr, true);
    if (auto* Crate = BowChest.Get())
        Crate->PresentChest(!HasClearedOutpost(State), State.bBowChestOpened, State.bBowChestClaimed, false);
    if (State.Step == EOpeningStep::Checkpoint) PrimeOutpost();
    if (!bDirect && !bContinueRequested && State.Step == EOpeningStep::FindIsha)
        PresentVillageRaid();
    UE_LOG(LogTemp, Display, TEXT("Aelor: opening ready direct=%d continue=%d step=%d level=%d xp=%d points=%d sword=%d medicine=%d lamp=%d active_skills=%d"),
        bDirect, bContinueRequested, static_cast<int32>(State.Step), State.Level, State.XP, State.SkillPoints,
        State.Inventory.Count(FAelorInventory::PatrolSword), State.Inventory.Count(FAelorInventory::HealingDraught),
        State.Inventory.Count(FAelorInventory::OldLamp), State.ActiveSkills);
}

void AAelorOpeningController::ShowArrivalFailure()
{
    Mode = Mode == EMode::Loading ? ModeBeforeArrival : Mode;
    ArrivalRequestTime = 0.;
    bArrivalMoveRequested = false;
    const bool bManualFailed = ArrivalCheckpoint && ArrivalCheckpoint->ManualSavedAt.GetTicks() > 0;
    ArrivalCheckpoint = nullptr;
    ArrivalProgress = State;
    bMeadowRiversideTravel = false;
    bShowRiversideArrivalReveal = false;
    if (bFreshPillarArrival)
    {
        bFreshPillarArrival = false;
        GetWorldTimerManager().SetTimerForNextTick(this, &AAelorOpeningController::RecoverFreshPillarMeadow);
        return;
    }
    PillarCrossingSettledAt = 0.;
    bReturnToVillage = false;
    bContinueRequested = false;
    if (Mode == EMode::Playing)
    {
        if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
        BindGameInput();
        SetFeedback(LOCTEXT("ArrivalRetryPlay", "The route is blocked. Try again."), 4.f);
        return;
    }
    SetFeedback(bManualFailed
        ? LOCTEXT("ManualArrivalRetry", "The manual checkpoint could not open. Try again or use Continue.")
        : LOCTEXT("ArrivalRetry", "The route could not open. Please try again."), 0.f);
    OpenMenu();
}

void AAelorOpeningController::BindGameInput(bool bRebuildMappings)
{
    if (bRebuildMappings)
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->RebuildGameplayMappings();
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
    Menu->SetMode(Mode == EMode::Paused, Mode == EMode::Loading, Mode == EMode::Ending);
    Menu->AddToViewport(10);
    Menu->ActivateWidget();
    bShowMouseCursor = true;
    FlushPressedKeys();
    FInputModeUIOnly Input;
    Input.SetWidgetToFocus(Menu->GetKeyboardTarget());
    Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Input);
    if (!Menu->FocusInitialButton()) Menu->SetUserFocus(this);
}

void AAelorOpeningController::TogglePause()
{
    if (Mode != EMode::Playing || !SetPause(true)) return;
    if (bVillageRaidShot) SetVillageRaidPaused(true);
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn()))
    {
        Hero->StopSprint();
        Hero->CancelDodge();
        Hero->CancelStrike();
        Hero->CancelDraught();
        Hero->CancelBow();
    }
    Mode = EMode::Paused;
    if (HUD) HUD->SetVisibility(ESlateVisibility::Collapsed);
    if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetVisibility(ESlateVisibility::Collapsed);
    OpenMenu();
}
void AAelorOpeningController::ResumeGame()
{
    if (Mode != EMode::Paused) return;
    const double ResumeStartedAt = FPlatformTime::Seconds();
    if (bVillageRaidShot)
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 resume requested elapsed=%.3f"), MeadowShotElapsed);
    if (Menu) { Menu->DeactivateWidget(); Menu->RemoveFromParent(); }
    SetPause(false);
    Mode = EMode::Playing;
    if (HUD && !bMeadowCinematic) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
    if (MeadowCinematicOverlay)
    {
        MeadowCinematicOverlay->RefreshControlHints();
        MeadowCinematicOverlay->SetVisibility(ESlateVisibility::HitTestInvisible);
    }
    // The cinematic handback applies any remapping from Options before gameplay resumes.
    BindGameInput(!bVillageRaidShot);
    if (bVillageRaidShot)
    {
        SetVillageRaidPaused(false);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 resume completed elapsed=%.3f ms=%.2f"),
            MeadowShotElapsed, (FPlatformTime::Seconds() - ResumeStartedAt) * 1000.);
    }
}

void AAelorOpeningController::ToggleInventory()
{
    if (!IsPlaying() || (ActiveChapter != UChapterDirectorSubsystem::VillageId && !IsMeadow() && !IsRiverside()) ||
        State.CurrentHealth <= 0 || Director()->IsPending()) return;
    if (IsRiverside() && ActiveRiversideBoss())
    {
        SetFeedback(LOCTEXT("PackInCombat", "Retreat from the Rampage to open your pack."), 2.5f);
        return;
    }
    auto* Hero = Cast<AAelorOpeningPawn>(GetPawn());
    if (!Hero || Hero->IsBusyForInventory()) return;
    if (MeadowCombatNearby(*Hero))
    {
        SetFeedback(LOCTEXT("MeadowPackInCombat", "Move to safety to open your pack."), 2.5f);
        return;
    }
    auto* Panel = CreateWidget<UAelorInventoryPanel>(this, UAelorInventoryPanel::StaticClass());
    if (!Panel || !SetPause(true)) return;
    Mode = EMode::Inventory;
    Hero->StopSprint();
    Hero->CancelStrike();
    Hero->CancelBow();
    Hero->StopJumping();
    Hero->ConsumeMovementInputVector();
    Hero->GetCharacterMovement()->StopMovementImmediately();
    if (HUD) HUD->SetVisibility(ESlateVisibility::Collapsed);
    InventoryPanel = Panel;
    Panel->AddToViewport(10);
    Panel->CaptureHero();
    bShowMouseCursor = true;
    FlushPressedKeys();
    FInputModeUIOnly Input;
    Input.SetWidgetToFocus(Panel->KeyboardTarget());
    Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Input);
    UE_LOG(LogTemp, Display, TEXT("Aelor: inventory opened occupied=%d quest=%d"),
        State.Inventory.Bag.Num(), State.Inventory.Quest.Num());
}

void AAelorOpeningController::CloseInventory()
{
    if (Mode != EMode::Inventory) return;
    if (InventoryPanel)
    {
        InventoryPanel->ReleaseHero();
        InventoryPanel->RemoveFromParent();
        InventoryPanel = nullptr;
    }
    Mode = EMode::Playing;
    SetPause(false);
    if (HUD) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
    BindGameInput();
    if (IsRiverside() && bRiversidePackChanged)
    {
        bRiversidePackChanged = false;
        CommitRiversideState();
        if (bRiversideSavePending)
            SetFeedback(WithInteractKey(LOCTEXT("RiversidePackSave", "Checkpoint unavailable. Press {0} to retry.")), 0.f);
    }
    if (bFirstSwordDrawQueued) PresentFirstSwordDraw();
    UE_LOG(LogTemp, Display, TEXT("Aelor: inventory closed"));
}

void AAelorOpeningController::ReturnToTitle()
{
    if (Mode != EMode::Paused && Mode != EMode::Ending) return;
    StopMeadowScore();
    SetPause(false);
    UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Maps/L_Frontend")));
}

void AAelorOpeningController::QuitGame()
{
    if (Mode == EMode::Title || Mode == EMode::Ending || Mode == EMode::Paused)
        UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

AActor* AAelorOpeningController::ObjectiveTarget() const
{
    if (IsRiverside()) return RiversideObjective();
    if (IsMeadow()) return MeadowObjective();
    if (State.Ending != EAelorEnding::None) return nullptr;
    if (State.Step == EOpeningStep::FindIsha) return Isha.Get();
    return State.Step == EOpeningStep::Checkpoint ? OutpostObjective() : Chest.Get();
}

FVector AAelorOpeningController::ObjectivePoint() const
{
    if (const auto Detour = FindVillageMarketDetour()) return Detour.GetValue();
    if (const auto* Waypoint = VillageApproachWaypoint())
        return Waypoint->GetActorLocation() + FVector(0, 0, 115);
    if (const auto* Target = Cast<AAelorOpeningLandmark>(ObjectiveTarget())) return Target->GetMarkerPoint();
    if (const auto* Actor = ObjectiveTarget())
        return Actor->GetActorLocation() + FVector(0, 0, Cast<AAelorMeadowGuard>(Actor) ? 120. : 115.);
    return FVector::ZeroVector;
}

FText AAelorOpeningController::ObjectiveName() const
{
    if (IsRiverside()) return RiversideObjectiveName();
    if (IsMeadow()) return MeadowObjectiveName();
    if (State.Ending != EAelorEnding::None) return FText::GetEmpty();
    if (State.Step == EOpeningStep::Checkpoint)
    {
        if (State.bBowChestClaimed && !State.bRidgeGuardDefeated)
            if (const AActor* Approach = RidgeApproachObjective())
                return Approach == RidgeApproach.Get() ? LOCTEXT("RidgeApproach", "Ridge Approach") :
                    LOCTEXT("RidgeOpening", "Fence Opening");
        return CanUseVillagePortal(State) && RidgeMarker.IsValid() ? LOCTEXT("PortalName", "Meadow Gate") :
            !HasClearedOutpost(State) ? LOCTEXT("OutpostName", "Abandoned Outpost") :
            State.bBowChestClaimed ? LOCTEXT("RidgeName", "Watch Ridge") : LOCTEXT("BowChestName", "Bow Chest");
    }
    if (FindVillageMarketDetour().IsSet()) return LOCTEXT("MarketLane", "Market Lane");
    if (const auto* Waypoint = VillageApproachWaypoint())
        return Waypoint->ActorHasTag(TEXT("CH01ApproachVillageGate"))
            ? LOCTEXT("VillageGateWaypoint", "Village Gate") : LOCTEXT("MarketWaypoint", "Village Market");
    return State.Step == EOpeningStep::FindIsha ? LOCTEXT("IshaName", "Isha") : LOCTEXT("ChestName", "Supply Chest");
}

FText AAelorOpeningController::ObjectiveText() const
{
    if (IsRiverside()) return RiversideObjectiveText();
    if (IsMeadow()) return MeadowObjectiveText();
    if (State.Ending != EAelorEnding::None) return LOCTEXT("ReturnedHome", "Oren is home");
    switch (State.Step)
    {
        case EOpeningStep::FindIsha: return LOCTEXT("FindIsha", "Speak with Isha");
        case EOpeningStep::OpenChest: return LOCTEXT("FindChest", "Find the patrol sword");
        case EOpeningStep::ClaimSupplies: return LOCTEXT("Claim", "Take the patrol supplies");
        case EOpeningStep::EquipSword: return LOCTEXT("Equip", "Equip the patrol sword");
        default: return OutpostObjectiveText();
    }
}

FText AAelorOpeningController::FocusText() const
{
    if (!Focus.IsValid()) return FText::GetEmpty();
    if (Focus->Kind == EOpeningLandmark::PackDrop) return PackDropPrompt(*Focus.Get());
    if (Focus.Get() == RidgeMarker.Get() && CanUseVillagePortal(State))
        return State.bVillagePortalRestored ? WithInteractKey(LOCTEXT("EnterGate", "{0}   Enter Meadow"))
            : WithInteractKey(LOCTEXT("RestoreGate", "{0}   Restore with the Old Lamp"));
    if (Focus.Get() == Isha.Get()) return WithInteractKey(LOCTEXT("TalkPrompt", "{0}   Speak with Isha"));
    if (HasOutpostFocus()) return OutpostPrompt(*Focus.Get());
    if (Focus.Get() == RiversideVictoryLoot.Get()) return WithInteractKey(LOCTEXT("VictoryLootPrompt", "{0}   Take victory spoils"));
    if (Focus.Get() == RiversideReturn.Get()) return WithInteractKey(LOCTEXT("HomePrompt", "{0}   Return to the village"));
    if (IsRiverside()) return Focus.Get() == RiversideSupply.Get()
        ? WithInteractKey(LOCTEXT("RiversideSupplyPrompt", "{0}   Take 2 healing draughts"))
        : WithInteractKey(LOCTEXT("LookoutPrompt", "{0}   Survey the ruins"));
    if (IsMeadow()) return MeadowPrompt();
    switch (State.Step)
    {
        case EOpeningStep::OpenChest: return WithInteractKey(LOCTEXT("OpenPrompt", "{0}   Open supply chest"));
        case EOpeningStep::ClaimSupplies: return WithInteractKey(LOCTEXT("ClaimPrompt", "{0}   Take sword and medicine"));
        case EOpeningStep::EquipSword: return WithInteractKey(LOCTEXT("EquipPrompt", "{0}   Equip patrol sword"));
        default: return WithInteractKey(LOCTEXT("RetrySave", "{0}   Retry checkpoint"));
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
    auto* Candidate = IsRiverside() ? (bRiversideRampageDefeated ? RiversideReturn.Get() : Cast<AAelorOpeningLandmark>(ObjectiveTarget())) :
        IsMeadow() ? FindMeadowFocus() :
        (State.Step == EOpeningStep::Checkpoint ? FindOutpostFocus() :
            Cast<AAelorOpeningLandmark>(ObjectiveTarget()));
    AAelorOpeningLandmark* Next = Candidate && CanUse(*Candidate) ? Candidate : nullptr;
    if (ActiveChapter == UChapterDirectorSubsystem::VillageId && !Next)
        if (auto* Host = Isha.Get(); Host && CanUse(*Host)) Next = Host;
    if (IsRiverside())
        if (auto* Loot = RiversideVictoryLoot.Get(); Loot && CanUse(*Loot))
            if (!Next || FVector::DistSquared2D(GetPawn()->GetActorLocation(), Loot->GetActorLocation()) <
                FVector::DistSquared2D(GetPawn()->GetActorLocation(), Next->GetActorLocation()))
                Next = Loot;
    if (!Next) Next = FindPackDropFocus();
    if (Next != Focus.Get())
    {
        Focus = Next;
        OnStateChanged.Broadcast();
    }
}

void AAelorOpeningController::NoteArrivalMoveInput()
{
    if (ArrivalRequestTime <= 0. || bArrivalMoveRequested || !GetPawn()) return;
    ArrivalInputOrigin = GetPawn()->GetActorLocation();
    bArrivalMoveRequested = true;
}

void AAelorOpeningController::PlayerTick(float DeltaTime)
{
    Super::PlayerTick(DeltaTime);
    if (IsLocalController()) Director()->ObserveTravelFrame(IsPlaying());
    if (Mode != EMode::Playing) return;
    if (bMeadowCinematic)
    {
        TickMeadowCinematic(DeltaTime);
        UpdateMeadowScore();
        return;
    }
    if (bArrivalMoveRequested && GetPawn() &&
        FVector::DistSquared2D(ArrivalInputOrigin, GetPawn()->GetActorLocation()) >= 1.)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: first movement response id=%s ms=%.1f"),
            *ActiveChapter.ToString(), (FPlatformTime::Seconds() - ArrivalRequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterMoveResponse %s"), *ActiveChapter.ToString());
        Director()->NoteTravelMovement();
        if (ActiveChapter == UChapterDirectorSubsystem::VillageId && State.Ending == EAelorEnding::None)
            Director()->ScheduleMeadowPrefetch(GetWorld());
        ArrivalRequestTime = 0.;
        bArrivalMoveRequested = false;
    }
    TickOutpost();
    TickRidge();
    if (IsMeadow()) TickMeadow();
    UpdateMeadowScore();
    if (IsRiverside()) TickRiverside();
    if (ActiveChapter == UChapterDirectorSubsystem::VillageId &&
        (State.Ending == EAelorEnding::Complete || State.Ending == EAelorEnding::None))
        TickVillageWelcome();
    UpdateFocus();
    if (FeedbackExpires > 0 && FPlatformTime::Seconds() >= FeedbackExpires)
        SetFeedback(FText::GetEmpty(), 0);
}

void AAelorOpeningController::SetFeedback(FText Text, float Seconds, EFeedbackLane Lane)
{
    FeedbackLane = Lane;
    Feedback = MoveTemp(Text);
    FeedbackExpires = Seconds > 0 ? FPlatformTime::Seconds() + Seconds : 0;
    OnStateChanged.Broadcast();
}

void AAelorOpeningController::UseFocusedTarget()
{
    if (bMeadowCinematic && Mode == EMode::Playing)
    {
        if (bVillageReunionShot && !bVillageCreditsShown)
        {
            MeadowShotElapsed = 8.f;
            PresentVillageCredits();
            FlushPressedKeys();
            return;
        }
        FinishMeadowCinematic(true);
        return;
    }
    auto* Target = Focus.Get();
    if (!IsPlaying()) return;
    if (State.Ending == EAelorEnding::ReunionPending || State.Ending == EAelorEnding::CreditsPending)
    {
        if (bVillageCreditsShown) FinishVillageEpilogue();
        return;
    }
    if (IsRiverside() && bRiversideSavePending)
    {
        CommitRiversideState();
        SetFeedback(bRiversideSavePending ? WithInteractKey(LOCTEXT("RiversideSaveRetry", "Checkpoint unavailable. Press {0} to retry."))
            : LOCTEXT("RiversideSaved", "Riverside checkpoint saved."), bRiversideSavePending ? 0.f : 4.f);
        return;
    }
    if (!Target || !CanUse(*Target)) return;
    if (Target->Kind == EOpeningLandmark::PackDrop) { ClaimPackDrop(*Target); return; }
    if (IsRiverside())
    {
        if (Target == RiversideReturn.Get()) UseRiversideReturn();
        else if (Target == RiversideLookout.Get()) InspectRiversideLookout();
        else if (Target == RiversideSupply.Get()) ClaimRiversideSupply();
        else if (Target == RiversideVictoryLoot.Get()) ClaimRiversideVictoryLoot();
        return;
    }
    if (IsMeadow()) { UseMeadowTarget(*Target); return; }
    if (Target == RidgeMarker.Get() && CanUseVillagePortal(State)) { UseVillagePortal(); return; }
    if (HasOutpostFocus()) { UseOutpostTarget(*Target); return; }
    if (Target == Isha.Get() && State.Step != EOpeningStep::FindIsha)
    {
        AddressIsha(false);
        return;
    }
    if (State.Step != EOpeningStep::Checkpoint && Target != ObjectiveTarget()) return;
    switch (State.Step)
    {
        case EOpeningStep::FindIsha:
            if (!State.Inventory.TryAdd(FAelorInventory::OldLamp, 1)) return;
            State.Step = EOpeningStep::OpenChest;
            AddressIsha(true);
            break;
        case EOpeningStep::OpenChest:
            State.Step = EOpeningStep::ClaimSupplies;
            if (auto* Lid = SwordChestPresentation.Get()) Lid->PresentChest(false, true, false, true);
            SetFeedback(LOCTEXT("ChestOpen", "Supply chest opened."), 3.f);
            break;
        case EOpeningStep::ClaimSupplies:
            if (!State.Inventory.TryClaimOpeningChest())
            {
                SetFeedback(LOCTEXT("BagFull", "Make room in your pack. The supplies remain in the chest."), 4.f);
                return;
            }
            State.Step = EOpeningStep::EquipSword;
            if (auto* Lid = SwordChestPresentation.Get()) Lid->PresentChest(false, true, true, false);
            SetFeedback(LOCTEXT("LootClaimed", "Taken from the supply chest: Patrol Sword and two healing draughts."), 4.f);
            break;
        case EOpeningStep::EquipSword:
            SetInventoryEquipment(FAelorInventory::PatrolSword, EAelorEquipmentSlot::Melee, true);
            break;
        case EOpeningStep::Checkpoint:
            if (!bCheckpointWritten && Target == Chest.Get()) WriteCheckpoint();
            break;
    }
    UpdateFocus();
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: opening step=%d lamp=%d sword=%d equipped=%d medicine=%d saved=%d"),
        static_cast<int32>(State.Step), State.Inventory.Count(FAelorInventory::OldLamp),
        State.Inventory.Count(FAelorInventory::PatrolSword), State.Inventory.HasSwordEquipped(),
        State.Inventory.Count(FAelorInventory::HealingDraught), bCheckpointWritten);
}

bool AAelorOpeningController::SortInventory()
{
    const bool bMeadow = IsMeadow();
    const bool bRiverside = IsRiverside();
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (Mode != EMode::Inventory || (ActiveChapter != UChapterDirectorSubsystem::VillageId && !bMeadow && !bRiverside) ||
        State.CurrentHealth <= 0 || Director()->IsPending() || !Hero || Hero->IsBusyForInventory() ||
        VillageCombatUncommitted() || MeadowCombatNearby(*Hero) || (bRiverside && ActiveRiversideBoss()))
    {
        SetFeedback(LOCTEXT("PackSortUnsafe", "Move to safety to sort your pack."), 4.f);
        return false;
    }
    if (bMeadow && (bSlopeRekindlePending || bFinalRekindlePending || bBridgeVictoryPending || bRuinsVictoryPending))
    {
        SetFeedback(LOCTEXT("PackSortPending", "Secure the nearby checkpoint before sorting your pack."), 4.f);
        return false;
    }
    FAelorInventory Proposed = State.Inventory;
    if (!Proposed.SortBag())
    {
        SetFeedback(LOCTEXT("PackAlreadySorted", "Your pack is already sorted."), 3.f);
        return false;
    }
    const bool bSaveMeadow = bMeadow && (bMeadowRunHasCheckpoint || !MeadowDefeated.IsEmpty());
    const bool bSaveVillage = !bMeadow && !bRiverside && State.Step == EOpeningStep::Checkpoint;
    const auto PreviousVillageRetry = VillageRetryProgress;
    const bool bPreviousVillageRetrySaved = bVillageRetrySaved;
    Swap(State.Inventory, Proposed);
    if ((bSaveMeadow && !WriteMeadowCheckpoint()) || (bSaveVillage && !SaveVillageProgress()))
    {
        Swap(State.Inventory, Proposed);
        VillageRetryProgress = PreviousVillageRetry;
        bVillageRetrySaved = bPreviousVillageRetrySaved;
        SetFeedback(LOCTEXT("PackSortFailed", "Checkpoint unavailable. Pack order unchanged."), 4.f);
        return false;
    }
    if (bSaveMeadow) bMeadowCheckpointWritten = true;
    if (bMeadow && !bSaveMeadow) MeadowEntryProgress.Inventory.SortBag();
    if (bSaveVillage) bCheckpointWritten = true;
    if (bRiverside) bRiversidePackChanged = true;
    SetFeedback(LOCTEXT("PackSorted", "Pack sorted by category and item."), 3.f);
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: pack sorted occupied=%d first=%s quickslot=%s"),
        State.Inventory.Bag.Num(), *State.Inventory.Bag[0].Id.ToString(), *State.Inventory.QuickItem.ToString());
    return true;
}

bool AAelorOpeningController::SetInventoryEquipment(FName Id, EAelorEquipmentSlot Slot, bool bEquip)
{
    const bool bMeadow = IsMeadow();
    if ((Mode != EMode::Playing && Mode != EMode::Inventory) ||
        (ActiveChapter != UChapterDirectorSubsystem::VillageId && !((bMeadow || IsRiverside()) && Mode == EMode::Inventory)) ||
        State.CurrentHealth <= 0 || Director()->IsPending()) return false;
    auto* Hero = Cast<AAelorOpeningPawn>(GetPawn());
    const auto* Definition = FAelorInventory::Find(Id);
    const bool bMelee = Slot == EAelorEquipmentSlot::Melee && Definition && Definition->Slot == Slot;
    const bool bRanged = Slot == EAelorEquipmentSlot::Ranged && Definition && Definition->Slot == Slot;
    const bool bArmor = Slot == EAelorEquipmentSlot::Armor && Definition && Definition->Slot == Slot;
    if (!Hero || Hero->IsBusyForInventory() || VillageCombatUncommitted() || MeadowCombatNearby(*Hero) ||
        (Mode == EMode::Inventory && IsRiverside() && ActiveRiversideBoss()) ||
        (!bMelee && !bRanged && !bArmor)) return false;
    if (bRanged && bEquip && !Hero->IsBowReady(Id))
    {
        Hero->PrimeBowAssets();
        SetFeedback(LOCTEXT("BowPreparing", "The bow is still being prepared. Try again in a moment."), 4.f);
        return false;
    }
    FAelorInventory Proposed = State.Inventory;
    if (!Proposed.TrySetEquipment(Id, Slot, bEquip)) return false;
    if (bMelee && bEquip && !Hero->EquipSwordVisual(Id))
    {
        SetFeedback(LOCTEXT("EquipFailed", "The sword could not be equipped. Try again."), 4.f);
        return false;
    }
    if (bArmor && !Hero->SetArmorVisual(Proposed.InSlot(EAelorEquipmentSlot::Armor)))
    {
        SetFeedback(LOCTEXT("ArmorEquipFailed", "The armor could not be equipped. Try again."), 4.f);
        return false;
    }
    const FName PreviousSword = State.Inventory.InSlot(EAelorEquipmentSlot::Melee);
    const bool bCommitRidgeEquip = !bMeadow && !IsRiverside() && bMelee &&
        (Id == FAelorInventory::RidgeSword || PreviousSword == FAelorInventory::RidgeSword);
    Swap(State.Inventory, Proposed);
    if ((bMeadow && !WriteMeadowCheckpoint()) || (bCommitRidgeEquip && !SaveVillageProgress()))
    {
        Swap(State.Inventory, Proposed);
        if (bMelee)
        {
            if (PreviousSword.IsNone()) Hero->HideSwordVisual();
            else Hero->EquipSwordVisual(PreviousSword);
        }
        if (bArmor) Hero->SetArmorVisual(State.Inventory.InSlot(EAelorEquipmentSlot::Armor));
        SetFeedback(LOCTEXT("RidgeEquipmentSaveFailed", "Checkpoint unavailable. Equipment was restored."), 4.f);
        return false;
    }
    if (bMelee && !bEquip) Hero->HideSwordVisual();
    if (bRanged || (State.Inventory.HasBowEquipped() && !State.Inventory.HasSwordEquipped()))
        Hero->SetBowActive(State.Inventory.HasBowEquipped() &&
            (Hero->IsBowActive() || !State.Inventory.HasSwordEquipped()));
    if (State.Step == EOpeningStep::EquipSword && bEquip && bMelee)
    {
        State.Step = EOpeningStep::Checkpoint;
        bFirstEquipPending = true;
        bFirstSwordDrawQueued = true;
        SwordEquippedAt = FPlatformTime::Seconds();
        CSV_EVENT_GLOBAL(TEXT("AelorOutpostSwordEquipped"));
    }
    if (IsRiverside())
    {
        bRiversidePackChanged = true;
        SetFeedback(LOCTEXT("RiversideEquipmentUpdated", "Equipment updated."), 3.f);
    }
    else if (bMeadow)
    {
        bMeadowCheckpointWritten = true;
        SetFeedback(LOCTEXT("MeadowEquipmentSaved", "Equipment saved."), 4.f);
    }
    else if (bCommitRidgeEquip)
    {
        bCheckpointWritten = true;
        SetFeedback(LOCTEXT("RidgeEquipmentSaved", "Equipment saved."), 4.f);
    }
    else
    {
        bCheckpointWritten = false;
        WriteCheckpoint();
        PrimeOutpost();
    }
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: inventory melee equipped=%d saved=%d step=%d"),
        State.Inventory.HasSwordEquipped(), bCheckpointWritten, static_cast<int32>(State.Step));
    if (Mode == EMode::Playing && bFirstSwordDrawQueued) PresentFirstSwordDraw();
    return true;
}

void AAelorOpeningController::WriteCheckpoint(bool bEquipmentChange)
{
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || bCheckpointWritten ||
        State.Step != EOpeningStep::Checkpoint || VillageCombatUncommitted()) return;
    bCheckpointWritten = SaveVillageProgress();
    const bool bFirst = bFirstEquipPending;
    if (bCheckpointWritten) bFirstEquipPending = false;
    SetFeedback(bCheckpointWritten ?
        (bFirst ? LOCTEXT("Saved", "Patrol sword equipped. Checkpoint saved.") :
            (bEquipmentChange ? LOCTEXT("KitSaved", "Equipment saved.") : LOCTEXT("PackSaved", "Pack saved."))) :
        LOCTEXT("SaveFailed", "Checkpoint not saved. Try again at the supply chest."), 5.f);
}
bool AAelorOpeningController::SaveVillageProgress()
{
    if (ActiveChapter == UChapterDirectorSubsystem::VillageId && State.Ending != EAelorEnding::None)
        return SaveVillageEpilogue(State);
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || State.Step != EOpeningStep::Checkpoint ||
        VillageCombatUncommitted() || !ValidateOutpostProgress(State)) return false;
    const bool bSaved = WriteCampaignJournal(*MakeVillageCheckpoint());
    if (bSaved || !VillageRetryProgress.IsSet())
    {
        // The first safe sword checkpoint can still be used within this run
        // if the journal write fails. A later failed transaction keeps it intact.
        VillageRetryProgress = State;
        bVillageRetrySaved = bSaved;
    }
    return bSaved;
}
#undef LOCTEXT_NAMESPACE
