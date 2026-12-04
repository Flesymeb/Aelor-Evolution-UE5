#pragma once

#include "NavigationSystem.h"
#include "AelorNavigationSystem.generated.h"

UCLASS()
class UAelorNavigationSystem : public UNavigationSystemV1
{
    GENERATED_BODY()

protected:
    virtual void SpawnMissingNavigationData() override;
    virtual void ProcessRegistrationCandidates() override;

private:
    friend class FAelorExpiredNavRegistrationTest;
    void DiscardExpiredRegistrationCandidates();
};
