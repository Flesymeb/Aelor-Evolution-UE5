#include "Chapters/Ch01_Village.h"

#include "Components/CapsuleComponent.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Core/AelorControls.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"

#define LOCTEXT_NAMESPACE "AelorPackStacks"

namespace
{
constexpr TCHAR RecoveryChest[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/TreasureChest/SM_QuestTreasureChest.SM_QuestTreasureChest");
constexpr TCHAR FallbackCrate[] = TEXT("/Game/Viking_Village_Pack/Meshes/SM_Box_1.SM_Box_1");
bool IsPackChapter(FName Chapter)
{
    return Chapter == UChapterDirectorSubsystem::VillageId ||
        Chapter == UChapterDirectorSubsystem::MeadowId ||
        Chapter == UChapterDirectorSubsystem::RiversideId;
}
}

bool FAelorPackDrop::Validate(const TArray<FAelorPackDrop>& Drops)
{
    if (Drops.Num() > Limit) return false;
    TSet<FGuid> Seen;
    for (const auto& Drop : Drops)
    {
        const auto* Item = FAelorInventory::Find(Drop.Stack.Id);
        if (!Drop.Guid.IsValid() || Seen.Contains(Drop.Guid) || !IsPackChapter(Drop.Chapter) ||
            Drop.Location.ContainsNaN() || !Item || Item->bProtected || Item->Group == EAelorItemGroup::Quest ||
            Drop.Stack.Quantity < 1 || Drop.Stack.Quantity > Item->StackLimit) return false;
        Seen.Add(Drop.Guid);
    }
    return true;
}

bool AAelorOpeningController::CanChangePackStacks(bool bAllowPause) const
{
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    return (Mode == EMode::Inventory || Mode == EMode::Playing || (bAllowPause && Mode == EMode::Paused)) && State.CurrentHealth > 0 &&
        IsPackChapter(ActiveChapter) && !Director()->IsPending() && Hero &&
        !bMeadowCinematic && !bFirstSwordDrawQueued &&
        State.Ending != EAelorEnding::ReunionPending && State.Ending != EAelorEnding::CreditsPending &&
        !Hero->IsBusyForInventory() && !VillageCombatUncommitted() && !MeadowCombatNearby(*Hero) &&
        (!IsMeadow() || (!bSlopeRekindlePending && !bFinalRekindlePending && !bBridgeVictoryPending && !bRuinsVictoryPending)) &&
        (!IsRiverside() || (!ActiveRiversideBoss() && !bRiversideSavePending));
}

bool AAelorOpeningController::CommitPackStackChange()
{
    if (IsMeadow())
    {
        if (!WriteMeadowCheckpoint(true)) return false;
        bMeadowCheckpointWritten = true;
    }
    else if (IsRiverside())
    {
        if (bRiversideCampaign && !SaveRiversideProgress()) return false;
        RiversideRecoveryState = State;
        bRiversidePackChanged = false;
    }
    else if (State.Step == EOpeningStep::Checkpoint)
    {
        const auto Previous = VillageRetryProgress;
        const bool bWasSaved = bVillageRetrySaved;
        if (!SaveVillageProgress())
        {
            VillageRetryProgress = Previous;
            bVillageRetrySaved = bWasSaved;
            return false;
        }
        bCheckpointWritten = true;
    }
    return true;
}

bool AAelorOpeningController::FindPackDropPlacement(FVector& Location) const
{
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Hero || !Hero->GetCharacterMovement()->IsMovingOnGround()) return false;
    const FVector Origin = Hero->GetActorLocation();
    const float HalfHeight = Hero->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const float Radius = Hero->GetCapsuleComponent()->GetScaledCapsuleRadius();
    const FVector Feet = Origin - FVector(0, 0, HalfHeight);
    const FVector Forward = FRotator(0, GetControlRotation().Yaw, 0).Vector();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PackDropPlacement), false, Hero);
    const FCollisionShape PlayerClearance = FCollisionShape::MakeCapsule(Radius, HalfHeight - 8.f);
    const auto TryPlacement = [&](float Yaw, float Distance)
    {
        const FVector Target = Feet + Forward.RotateAngleAxis(Yaw, FVector::UpVector) * Distance;
        FHitResult Floor;
        if (!GetWorld()->LineTraceSingleByChannel(Floor, Target + FVector(0, 0, 65),
                Target - FVector(0, 0, 48), ECC_Visibility, Query) ||
            !Hero->GetCharacterMovement()->IsWalkable(Floor)) return false;
        const FVector Standing = Floor.ImpactPoint + FVector(0, 0, HalfHeight + 5.f);
        if (GetWorld()->SweepTestByProfile(Origin + FVector(0, 0, 5), Standing, FQuat::Identity,
                TEXT("Pawn"), PlayerClearance, Query) ||
            GetWorld()->OverlapBlockingTestByProfile(Standing, FQuat::Identity,
                TEXT("Pawn"), PlayerClearance, Query)) return false;
        bool bCrowded = false;
        for (TActorIterator<AAelorOpeningLandmark> It(GetWorld()); It; ++It)
            if (!It->IsHidden() && It->GetLevel()->bIsVisible &&
                FVector::DistSquared(It->GetActorLocation(), Floor.ImpactPoint) < FMath::Square(200.))
            {
                bCrowded = true;
                break;
            }
        if (bCrowded) return false;
        Location = Floor.ImpactPoint;
        return true;
    };
    // Prefer a point offset into the gameplay view and outside the 215 cm
    // interaction reach. Keep the nearer legal fallback for tight spaces.
    for (const float Distance : {245.f, 145.f})
        for (const float Yaw : {22.f, -22.f, 0.f, 65.f, -65.f, 90.f, -90.f, 180.f})
            if (TryPlacement(Yaw, Distance)) return true;
    return false;
}

AAelorOpeningLandmark* AAelorOpeningController::SpawnPackDrop(const FAelorPackDrop& Drop)
{
    UStaticMesh* Crate = LoadObject<UStaticMesh>(nullptr, RecoveryChest);
    if (!Crate) Crate = LoadObject<UStaticMesh>(nullptr, FallbackCrate);
    if (!Crate) return nullptr;

    // Reconstruct presentation from the saved contact point. Keep actor and
    // interaction geometry upright and never change the persisted transform.
    FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(PackDropGround), false, GetPawn());
    FHitResult Ground;
    const FVector Vertical(0, 0, 12);
    const FRotator Facing = GetWorld()->LineTraceSingleByChannel(Ground, Drop.Location + Vertical,
        Drop.Location - Vertical, ECC_Visibility, GroundQuery) && Ground.ImpactNormal.Z >= .75
        ? FRotationMatrix::MakeFromZX(Ground.ImpactNormal, FVector::ForwardVector).Rotator()
        : FRotator::ZeroRotator;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Actor = GetWorld()->SpawnActor<AAelorOpeningLandmark>(Drop.Location, FRotator::ZeroRotator, Params);
    if (!Actor) return nullptr;
    Actor->Kind = EOpeningLandmark::PackDrop;
    Actor->Tags.Add(TEXT("PackDrop"));
    Actor->Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Actor->Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Actor->Prop->SetStaticMesh(Crate);
    const FBox Bounds = Crate->GetBoundingBox();
    const FVector Size = Bounds.GetSize();
    const double FootprintScale = 78. / FMath::Max(1., FMath::Max(Size.X, Size.Y));
    const FVector Scale(FootprintScale, FootprintScale, FMath::Max(FootprintScale, 56. / FMath::Max(1., Size.Z)));
    const FVector Pivot(-Bounds.GetCenter().X, -Bounds.GetCenter().Y, -Bounds.Min.Z);
    Actor->Prop->SetRelativeScale3D(Scale);
    Actor->Prop->SetRelativeRotation(Facing);
    Actor->Prop->SetRelativeLocation(Facing.RotateVector(Pivot * Scale));
    return Actor;
}

void AAelorOpeningController::RebuildPackDrops()
{
    for (const auto& Pair : PackDropActors)
        if (auto* Actor = Pair.Value.Get()) Actor->Destroy();
    PackDropActors.Reset();
    for (const auto& Drop : State.PackDrops)
        if (Drop.Chapter == ActiveChapter)
            if (auto* Actor = SpawnPackDrop(Drop)) PackDropActors.Add(Drop.Guid, Actor);
}

AAelorOpeningLandmark* AAelorOpeningController::FindPackDropFocus() const
{
    if (!GetPawn()) return nullptr;
    AAelorOpeningLandmark* Nearest = nullptr;
    double Best = TNumericLimits<double>::Max();
    for (const auto& Pair : PackDropActors)
        if (auto* Actor = Pair.Value.Get(); Actor && CanUse(*Actor))
        {
            const double Distance = FVector::DistSquared(GetPawn()->GetActorLocation(), Actor->GetActorLocation());
            if (Distance < Best) { Nearest = Actor; Best = Distance; }
        }
    return Nearest;
}

FText AAelorOpeningController::PackDropPrompt(const AAelorOpeningLandmark& Actor) const
{
    for (const auto& Drop : State.PackDrops)
        if (const auto* Handle = PackDropActors.Find(Drop.Guid); Handle && Handle->Get() == &Actor)
            if (const auto* Item = FAelorInventory::Find(Drop.Stack.Id))
                return FText::Format(LOCTEXT("Pickup", "{0}   Recover {1} ×{2}"),
                    AelorControls::GetKey(EKeys::E).GetDisplayName(), Item->Name, Drop.Stack.Quantity);
    return FText::GetEmpty();
}

bool AAelorOpeningController::ChangePackStack(int32 Index, FName Expected, int32 OriginalCount, int32 Quantity, bool bDiscard)
{
    if (Mode != EMode::Inventory || !CanChangePackStacks())
    {
        SetFeedback(LOCTEXT("Unsafe", "Move to safety before managing stacks."), 4.f);
        return false;
    }
    const auto& Bag = State.Inventory.Bag;
    if (!Bag.IsValidIndex(Index) || Bag[Index].Id != Expected || Bag[Index].Quantity != OriginalCount)
    {
        SetFeedback(LOCTEXT("Changed", "The selected stack changed. Select it again."), 4.f);
        return false;
    }
    FAelorInventory Proposed = State.Inventory;
    if (!(bDiscard ? Proposed.TryRemoveStackQuantity(Index, Expected, Quantity) :
            Proposed.TrySplitStack(Index, Expected, Quantity)))
    {
        SetFeedback(bDiscard ? LOCTEXT("CannotDiscard", "Choose a valid amount of an unequipped, unprotected item.") :
            (Bag.Num() >= FAelorInventory::Capacity ? LOCTEXT("SplitFull", "Free a pack slot to split this stack.") :
                LOCTEXT("CannotSplit", "Choose an amount smaller than the selected stack.")), 4.f);
        return false;
    }

    FAelorPackDrop Drop;
    AAelorOpeningLandmark* Actor = nullptr;
    if (bDiscard)
    {
        if (State.PackDrops.Num() >= FAelorPackDrop::Limit)
        {
            SetFeedback(LOCTEXT("DropLimit", "Recover some discarded supplies first."), 4.f);
            return false;
        }
        Drop.Guid = FGuid::NewGuid();
        Drop.Chapter = ActiveChapter;
        Drop.Stack.Id = Expected;
        Drop.Stack.Quantity = Quantity;
        if (!FindPackDropPlacement(Drop.Location) || !(Actor = SpawnPackDrop(Drop)))
        {
            SetFeedback(LOCTEXT("NoPlacement", "No clear ground nearby. Your item stayed in the pack."), 4.f);
            return false;
        }
        State.PackDrops.Add(Drop);
    }
    Swap(State.Inventory, Proposed);
    if (!CommitPackStackChange())
    {
        Swap(State.Inventory, Proposed);
        if (Actor)
        {
            State.PackDrops.Pop(EAllowShrinking::No);
            Actor->Destroy();
        }
        SetFeedback(LOCTEXT("SaveFailed", "Checkpoint unavailable. Your pack is unchanged."), 4.f);
        return false;
    }
    if (Actor) PackDropActors.Add(Drop.Guid, Actor);
    SetFeedback(bDiscard ? LOCTEXT("Discarded", "Left on the ground nearby.") :
        LOCTEXT("Split", "Stack split into two slots."), 4.f);
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: pack %s id=%s units=%d bag_total=%d quick=%s world_drops=%d"),
        bDiscard ? TEXT("discarded") : TEXT("split"), *Expected.ToString(), Quantity,
        State.Inventory.Count(Expected), *State.Inventory.QuickItem.ToString(), State.PackDrops.Num());
    return true;
}

void AAelorOpeningController::ClaimPackDrop(AAelorOpeningLandmark& Actor)
{
    if (!CanChangePackStacks())
    {
        SetFeedback(LOCTEXT("PickupUnsafe", "Get clear of danger before recovering supplies."), 4.f);
        return;
    }
    const int32 Index = State.PackDrops.IndexOfByPredicate([this, &Actor](const FAelorPackDrop& Drop)
    {
        const auto* Handle = PackDropActors.Find(Drop.Guid);
        return Drop.Chapter == ActiveChapter && Handle && Handle->Get() == &Actor;
    });
    if (Index == INDEX_NONE) return;
    const FAelorPackDrop Before = State.PackDrops[Index];
    FAelorInventory Proposed = State.Inventory;
    const int32 Accepted = FMath::Min(Before.Stack.Quantity, Proposed.RoomFor(Before.Stack.Id));
    if (Accepted == 0 || !Proposed.TryAdd(Before.Stack.Id, Accepted))
    {
        SetFeedback(LOCTEXT("PickupFull", "Your pack is full. The items are still here."), 4.f);
        return;
    }
    const int32 Remaining = Before.Stack.Quantity - Accepted;
    if (Remaining == 0) State.PackDrops.RemoveAt(Index);
    else State.PackDrops[Index].Stack.Quantity = Remaining;
    Swap(State.Inventory, Proposed);
    if (!CommitPackStackChange())
    {
        Swap(State.Inventory, Proposed);
        if (Remaining == 0) State.PackDrops.Insert(Before, Index);
        else State.PackDrops[Index] = Before;
        SetFeedback(LOCTEXT("PickupSaveFailed", "Checkpoint unavailable. The items are still here."), 4.f);
        return;
    }
    if (Remaining == 0)
    {
        PackDropActors.Remove(Before.Guid);
        Actor.Destroy();
        UpdateFocus();
    }
    const auto* Item = FAelorInventory::Find(Before.Stack.Id);
    SetFeedback(FText::Format(Remaining == 0 ? LOCTEXT("Recovered", "Recovered {0} ×{1}.") :
        LOCTEXT("RecoveredPartial", "Recovered {0} ×{1}. The rest is still here."), Item->Name, Accepted), 4.f);
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: pack recovered id=%s units=%d remaining=%d bag_total=%d"),
        *Before.Stack.Id.ToString(), Accepted, Remaining, State.Inventory.Count(Before.Stack.Id));
}

#undef LOCTEXT_NAMESPACE
