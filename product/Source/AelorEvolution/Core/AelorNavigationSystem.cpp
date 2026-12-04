#include "Core/AelorNavigationSystem.h"

#include "Misc/ScopeLock.h"
#include "NavigationData.h"

void UAelorNavigationSystem::SpawnMissingNavigationData()
{
    DiscardExpiredRegistrationCandidates();
    Super::SpawnMissingNavigationData();
}

void UAelorNavigationSystem::ProcessRegistrationCandidates()
{
    DiscardExpiredRegistrationCandidates();
    Super::ProcessRegistrationCandidates();
}

void UAelorNavigationSystem::DiscardExpiredRegistrationCandidates()
{
    // A hidden streamed level can retire before its deferred Recast registration.
    // UE 5.8's missing-agent check dereferences every queued entry.
    FScopeLock Lock(&NavDataRegistrationSection);
    const int32 Removed = NavDataRegistrationQueue.RemoveAll(
        [](const TObjectPtr<ANavigationData>& Candidate) { return !IsValid(Candidate.Get()); });
    if (Removed > 0)
        UE_LOG(LogNavigation, Display, TEXT("Aelor: discarded %d expired navigation registration candidates"), Removed);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "NavMesh/RecastNavMesh.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAelorExpiredNavRegistrationTest, "Aelor.Navigation.ExpiredRegistration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAelorExpiredNavRegistrationTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Nav = NewObject<UAelorNavigationSystem>(World);
    auto* Retired = World->SpawnActor<ARecastNavMesh>();
    auto* Neighbor = World->SpawnActor<ARecastNavMesh>();
    const bool bSpawned = TestNotNull(TEXT("Retiring navigation data"), Retired) &&
        TestNotNull(TEXT("Live neighboring navigation data"), Neighbor);
    if (bSpawned)
    {
        Nav->NavDataRegistrationQueue.Add(Retired);
        Nav->NavDataRegistrationQueue.Add(Neighbor);
        Retired->Destroy();
        TestFalse(TEXT("Retired navigation data is invalid before processing"), IsValid(Retired));
        Nav->DiscardExpiredRegistrationCandidates();
        TestEqual(TEXT("Only one registration remains"), Nav->NavDataRegistrationQueue.Num(), 1);
        TestTrue(TEXT("The valid neighboring registration survives"),
            Nav->NavDataRegistrationQueue.Num() == 1 && Nav->NavDataRegistrationQueue[0].Get() == Neighbor);
    }
    World->DestroyWorld(false);
    return bSpawned;
}
#endif
