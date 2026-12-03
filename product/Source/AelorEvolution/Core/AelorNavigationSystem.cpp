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
