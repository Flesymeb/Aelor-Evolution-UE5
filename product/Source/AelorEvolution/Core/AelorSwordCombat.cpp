#include "Chapters/Ch01_Village.h"
#include "Chapters/Ch02_Meadow.h"
#include "Chapters/RiversideRampage.h"
#include "Core/ChapterArrivalAssets.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Perception/AISense_Hearing.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
constexpr float Startup = .23f;
constexpr float ActiveEnd = .41f;
constexpr float RecoveryEnd = .77f;
constexpr float Reach = 170.f;
constexpr TCHAR TravelAnim[] = TEXT("/Game/Aelor/Animation/Unarmed/ABP_AelorUnarmedTravel.ABP_AelorUnarmedTravel_C");
constexpr TCHAR Attack[] = TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Animations/Attack_A_Fast.Attack_A_Fast");
constexpr TCHAR Effects[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/P_SwordContact217.P_SwordContact217");
constexpr TCHAR SwordAudioPath[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/");
}

void AAelorOpeningPawn::Strike()
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsCombatEnabled() || bStriking || bDrinking || bDodging || FPlatformTime::Seconds() < GameplayInputResumedAt || !GetCharacterMovement()->IsMovingOnGround()) return;
    if (!SwordAttack) SwordAttack = LoadObject<UAnimSequence>(nullptr, Attack);
    if (!StrikeSound) StrikeSound = LoadObject<USoundBase>(nullptr, *(FString(SwordAudioPath) + TEXT("knifeSlice.knifeSlice")));
    GetCharacterMovement()->StopMovementImmediately();
    ConsumeMovementInputVector();
    SetActorRotation(FRotator(0, PC->GetControlRotation().Yaw, 0));
    bStriking = true;
    bSolidContact = false;
    StrikeElapsed = 0.f;
    StrikeHitActors.Reset();
    if (SwordAttack)
    {
        GetMesh()->PlayAnimation(SwordAttack, false);
        GetMesh()->SetPlayRate(SwordAttack->GetPlayLength() / RecoveryEnd);
    }
    if (StrikeSound) UGameplayStatics::PlaySoundAtLocation(this, StrikeSound, GetActorLocation(), .6f);
    UAISense_Hearing::ReportNoiseEvent(this, GetActorLocation(), .9f, this, 850.f);
    GetWorldTimerManager().SetTimer(StrikeFinishTimer, this, &AAelorOpeningPawn::FinishStrike, RecoveryEnd, false);
}

void AAelorOpeningPawn::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    TickDodge(DeltaSeconds);
    TickDraught();
    TickBow(DeltaSeconds);
    if (!bStriking) return;
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsCombatEnabled() || !GetCharacterMovement()->IsMovingOnGround())
    {
        CancelStrike();
        return;
    }
    const float Before = StrikeElapsed;
    StrikeElapsed += DeltaSeconds;
    if (Before <= ActiveEnd && StrikeElapsed >= Startup) ResolveStrike();
}

void AAelorOpeningPawn::ResolveStrike()
{
    const auto* PC = CastChecked<AAelorOpeningController>(Controller);
    const FVector Center = GetActorLocation() + FVector(0, 0, 14);
    const FVector Forward = GetActorForwardVector();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorSwordHit), false, this);
    TArray<FHitResult> Contacts;
    const bool bObstructed = GetWorld()->SweepMultiByChannel(Contacts, Center, Center + Forward * Reach,
        FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(28.f), Query);

    // Gather pawn overlaps separately. Visibility provides the true obstruction for each hit,
    // including angled cover that does not intersect the center of the swing.
    TArray<FOverlapResult> Potential;
    GetWorld()->OverlapMultiByObjectType(Potential, Center + Forward * 84.f, FQuat::Identity,
        FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(110.f), Query);
    for (const FOverlapResult& Overlap : Potential)
    {
        auto* Target = Cast<AAelorMeadowGuard>(Overlap.GetActor());
        if (!IsValid(Target) || StrikeHitActors.Contains(Target)) continue;
        const FVector Offset = Target->GetActorLocation() - GetActorLocation();
        if (Offset.SizeSquared2D() > FMath::Square(Reach + 24.f) || FMath::Abs(Offset.Z) > 95.f ||
            FVector::DotProduct(Forward, Offset.GetSafeNormal2D()) < .63f) continue;
        FHitResult Wall;
        const FVector To = Target->GetActorLocation() + FVector(0, 0, 16);
        const bool bBlocked = GetWorld()->LineTraceSingleByChannel(Wall, Center, To, ECC_Visibility, Query);
        if (bBlocked && Wall.GetActor() != Target) continue;
        if (PC->IsRouteGuardActive(*Target) && Target->BlocksStrikeFrom(GetActorLocation()))
        {
            StrikeHitActors.Add(Target);
            PlayContact(bBlocked ? Wall.ImpactPoint : To - Offset.GetSafeNormal2D() * 28.f, true);
            continue;
        }
        if (Target->ReceiveStrike(*this, 34))
        {
            StrikeHitActors.Add(Target);
            PlayContact(bBlocked ? Wall.ImpactPoint : To - Offset.GetSafeNormal2D() * 28.f, false);
        }
    }
    for (const FOverlapResult& Overlap : Potential)
    {
        auto* Boss = Cast<AAelorRiversideRampage>(Overlap.GetActor());
        if (!IsValid(Boss) || StrikeHitActors.Contains(Boss)) continue;
        const FVector Offset = Boss->GetActorLocation() - Center;
        if (FVector::DotProduct(Forward, Offset.GetSafeNormal2D()) < .55) continue;
        // Trace to the capsule at sword height so a large target is hittable from its edge.
        const FVector To(Offset.X + Center.X, Offset.Y + Center.Y, Center.Z);
        FHitResult Hit;
        if (!GetWorld()->LineTraceSingleByChannel(Hit, Center, To, ECC_Visibility, Query) ||
            Hit.GetActor() != Boss || Hit.Distance > Reach + 24.f) continue;
        if (Boss->ReceiveStrike(*this, 34))
        {
            StrikeHitActors.Add(Boss);
            PlayContact(Hit.ImpactPoint, false);
        }
    }
    if (!bSolidContact && bObstructed && !Contacts.IsEmpty())
    {
        const FHitResult& Solid = Contacts.Last();
        if (Solid.bBlockingHit && !Cast<APawn>(Solid.GetActor()))
        {
            bSolidContact = true;
            PlayContact(Solid.ImpactPoint, true);
        }
    }
}

void AAelorOpeningPawn::PlayContact(const FVector& At, bool bSolid)
{
    if (!ContactSound) ContactSound = LoadObject<USoundBase>(nullptr, *(FString(SwordAudioPath) + TEXT("chop.chop")));
    if (!SolidSound) SolidSound = LoadObject<USoundBase>(nullptr, *(FString(SwordAudioPath) + TEXT("metalClick.metalClick")));
    if (!ContactEffect) ContactEffect = LoadObject<UParticleSystem>(nullptr, Effects);
    if (auto* Sound = bSolid ? SolidSound.Get() : ContactSound.Get())
        UGameplayStatics::PlaySoundAtLocation(this, Sound, At, bSolid ? .5f : .75f);
    if (ContactEffect)
        UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), ContactEffect, At, FRotator::ZeroRotator,
            FVector(bSolid ? .5f : .8f), true, EPSCPoolMethod::AutoRelease);
}

void AAelorOpeningPawn::ReactToMeadowHit(const FVector& Origin)
{
    if (auto* Hurt = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::HeroHurt))
    {
        GetMesh()->PlayAnimation(Hurt, false);
        GetMesh()->SetPlayRate(Hurt->GetPlayLength() / .31f);
        GetWorldTimerManager().SetTimer(MeadowHurtTimer, this, &AAelorOpeningPawn::FinishMeadowHurt, .31f, false);
    }
    GameplayInputResumedAt = FMath::Max(GameplayInputResumedAt, FPlatformTime::Seconds() + .31);
    GetCharacterMovement()->AddImpulse((GetActorLocation() - Origin).GetSafeNormal2D() * 155.f, true);
}

void AAelorOpeningPawn::FinishMeadowHurt()
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || PC->GetOpeningState().CurrentHealth <= 0 || bStriking || bDrinking || bBowAiming) return;
    CurrentBowPose = nullptr;
    if (auto* Anim = AelorArrivalAssets::FindLoaded<UClass>(AelorArrivalAssets::TravelAnim))
        GetMesh()->SetAnimInstanceClass(Anim);
}

void AAelorOpeningPawn::FinishStrike()
{
    bStriking = false;
    StrikeHitActors.Reset();
    if (SwordAttack)
        if (auto* Anim = LoadClass<UAnimInstance>(nullptr, TravelAnim)) GetMesh()->SetAnimInstanceClass(Anim);
}

void AAelorOpeningPawn::CancelStrike()
{
    if (!bStriking) return;
    GetWorldTimerManager().ClearTimer(StrikeFinishTimer);
    FinishStrike();
}
