#include "Chapters/Ch01_Village.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
constexpr float DodgeTravelEnd = .39f;
constexpr float DodgeRecoveryEnd = .64f;
constexpr float DodgeDistance = 285.f;
constexpr float DodgeInvulnerabilityStart = .075f;
constexpr float DodgeInvulnerabilityEnd = .30f;
}

void AAelorOpeningPawn::StartDodge()
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying() || PC->GetOpeningState().CurrentHealth <= 0 ||
        IsBusyForInventory() || FPlatformTime::Seconds() < GameplayInputResumedAt) return;

    auto* Roll = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::HeroRoll);
    if (!Roll) Roll = LoadObject<UAnimSequence>(nullptr, AelorArrivalAssets::HeroRoll);
    const USkeletalMesh* Rig = GetMesh()->GetSkeletalMeshAsset();
    if (!Roll || !Rig || Roll->GetSkeleton() != Rig->GetSkeleton()) return;

    auto* Movement = GetCharacterMovement();
    DodgeDirection = GetPendingMovementInputVector().GetSafeNormal2D();
    if (DodgeDirection.IsNearlyZero()) DodgeDirection = Movement->GetCurrentAcceleration().GetSafeNormal2D();
    if (DodgeDirection.IsNearlyZero()) DodgeDirection = GetActorForwardVector().GetSafeNormal2D();
    StopWeaponDefense();
    StopJumping();
    ConsumeMovementInputVector();
    Movement->StopMovementImmediately();
    SetActorRotation(DodgeDirection.Rotation());
    DodgeElapsed = 0.f;
    bDodgeBlocked = false;
    bDodging = true;
    GetMesh()->PlayAnimation(Roll, false);
    GetMesh()->SetPlayRate(Roll->GetPlayLength() / DodgeRecoveryEnd);
    UE_LOG(LogTemp, Display, TEXT("Aelor: dodge started direction=%s"), *DodgeDirection.ToCompactString());
}

bool AAelorOpeningPawn::IsDodgeInvulnerable() const
{
    return bDodging && DodgeElapsed >= DodgeInvulnerabilityStart && DodgeElapsed < DodgeInvulnerabilityEnd;
}

void AAelorOpeningPawn::TickDodge(float DeltaSeconds)
{
    if (!bDodging) return;
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    auto* Movement = GetCharacterMovement();
    if (!PC || !PC->IsPlaying() || !Movement->IsMovingOnGround())
    {
        CancelDodge();
        return;
    }
    const float Before = DodgeElapsed;
    DodgeElapsed += DeltaSeconds;
    if (!bDodgeBlocked && Before < DodgeTravelEnd)
    {
        const float Step = FMath::Min(DodgeElapsed, DodgeTravelEnd) - Before;
        const FVector Destination = GetActorLocation() + DodgeDirection * (DodgeDistance * Step / DodgeTravelEnd);
        FFindFloorResult Floor;
        Movement->FindFloor(Destination, Floor, false);
        FHitResult Contact;
        if (Floor.IsWalkableFloor())
            SetActorLocation(Destination, true, &Contact);
        bDodgeBlocked = !Floor.IsWalkableFloor() || Contact.bBlockingHit;
        if (bDodgeBlocked)
            UE_LOG(LogTemp, Display, TEXT("Aelor: dodge blocked by %s"), *GetNameSafe(Contact.GetActor()));
    }
    if (DodgeElapsed >= DodgeRecoveryEnd) CancelDodge();
}

void AAelorOpeningPawn::CancelDodge()
{
    if (!bDodging) return;
    bDodging = false;
    if (auto* Anim = AelorArrivalAssets::FindLoaded<UClass>(AelorArrivalAssets::TravelAnim))
        GetMesh()->SetAnimInstanceClass(Anim);
}
