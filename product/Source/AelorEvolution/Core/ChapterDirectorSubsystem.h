#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/SoftObjectPath.h"
#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
#include "UObject/StrongObjectPtr.h"
#endif
#include "ChapterDirectorSubsystem.generated.h"

class ULevel;
class ULevelStreaming;
class ULevelStreamingDynamic;
struct FStreamableHandle;
class APlayerStart;
class AAelorOpeningController;
class UAelorOpeningSave;

USTRUCT()
struct FHoHChapterEntry
{
    GENERATED_BODY()
    UPROPERTY() TSoftObjectPtr<UWorld> ChapterWorld;
    UPROPERTY() FName StartTag;
};

UCLASS()
class AELOREVOLUTION_API UChapterDirectorSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    static const FName VillageId;
    static const FName MeadowId;
    static const FName RiversideId;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    bool StreamToChapter(UObject* Context, FName ChapterId, bool bDiagnostic = false);
    bool BootDirect(AAelorOpeningController& Controller);
    void PrefetchFrontend(UWorld* World, FName ChapterId);
    void ScheduleMeadowPrefetch(UWorld* World);
    void ScheduleRiversidePrefetch();
    void PrefetchRiverside();
    void PrefetchVillageHomecoming();
    void NotePillarInteraction();
    bool QueueFreshPillarWorld(UWorld& World, UAelorOpeningSave& Intent, double SettledAt, bool bReveal);
    const UAelorOpeningSave* TakeFreshPillarWorld(UWorld& World, double& SettledAt, bool& bReveal);
    bool QueueManualLoad(UWorld& World, const UAelorOpeningSave& Snapshot);
    const UAelorOpeningSave* TakeManualLoad(UWorld& World);
    void NoteTravelMovement() const;
    void ObserveTravelFrame(bool bGameplayInputAvailable = false);
    FName GetActiveChapterId() const { return ActiveId; }
    bool IsPending() const { return !PendingId.IsNone(); }

private:
    void PollTransition();
    void RecordRiversideGarbageCollection(const TCHAR* Stage) const;
    void RetireMeadowInstances(UWorld& World, ULevelStreaming& MeadowStream);
    TWeakObjectPtr<ULevelStreaming> RetiringMeadowStream;
    TArray<TWeakObjectPtr<ULevelStreaming>> RetiringMeadowChildren;
    // Value-only campaign snapshot. No actor, level, or stream crosses this boundary.
    UPROPERTY(Transient) TObjectPtr<UAelorOpeningSave> FreshPillarIntent;
    UPROPERTY(Transient) TObjectPtr<const UAelorOpeningSave> ManualLoadIntent;
    uint32 ManualSourceWorldId = 0;
    uint32 PillarSourceWorldId = 0;
    double FreshPillarSettledAt = 0.;
    bool bFreshPillarReveal = false;
    uint64 RiversideRetirementTravelId = 0;
    double MeadowRetirementStartedAt = 0.;
#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
    struct FRetiredMeadowLevel
    {
        FString Path;
        TWeakObjectPtr<ULevel> Observed;
        TStrongObjectPtr<ULevel> Held;
    };
    TArray<FRetiredMeadowLevel> MeadowLifetimeLevels;
    bool bMeadowLifetimeReleased = false;
    void RecordMeadowLevelLifetime(const TCHAR* Stage, const UWorld* World) const;
    void ReleaseMeadowLevelHold(const UWorld* World);
#endif
    ULevelStreamingDynamic* QueueHiddenLevel(UWorld& World, FName ChapterId);
    void PrefetchMeadow();
    void ClearPrefetch();
    void SetRiversideLookaheadMeshPolicy(bool bEnable);
#if WITH_EDITOR
    void SetTravelTickExemption(bool bEnable);
    bool bTravelTickExempt = false;
    bool bRiversideLookaheadMeshPolicy = false;
#endif
    void RecordTravelStage(const TCHAR* Stage, FName ChapterId, uint64 TravelId, double Began) const;
    void RecordPrefetchQueued(FName ChapterId);
    void QueueArrivalAssets(FName ChapterId, bool bNeedsSword, bool bNeedsReunion = false);
    void RaiseLoadingPriority(UWorld& World);
    void RestoreLoadingPriority(UWorld& World);
    void RaiseRiversideRegistrationBudget();
    void RestoreRiversideRegistrationBudget();
    TOptional<float> PreviousRegistrationExtraMs;
    float AppliedRegistrationExtraMs = 0.f;
    bool bRestoreLoadingPriority = false;
    bool bPreviousLoadingPriority = false;
    void Finish(bool bSuccess, const TCHAR* Diagnostic);
    void ResetForWorld(UWorld* World);
    APlayerStart* FindStart(ULevel* Level, FName Tag) const;

    UPROPERTY() TMap<FName, FHoHChapterEntry> Chapters;
    TWeakObjectPtr<UWorld> StreamWorld;
    TWeakObjectPtr<ULevelStreamingDynamic> ActiveStream;
    TWeakObjectPtr<ULevelStreamingDynamic> PendingStream;
    TArray<TWeakObjectPtr<ULevelStreaming>> RetiringFailedStreams;
    FTimerHandle TransitionTimer;
    FTimerHandle MeadowPrefetchTimer;
    FTimerHandle RiversidePrefetchTimer;
    TWeakObjectPtr<ULevelStreamingDynamic> PrefetchedStream;
    FName PrefetchedId;
    TSharedPtr<FStreamableHandle> PrefetchedArrivalAssets;
    TSharedPtr<FStreamableHandle> PendingLookaheadAssets;
    uint64 TravelSerial = 0;
    uint64 PrefetchTravelId = 0;
    uint64 PendingTravelId = 0;
    uint64 TravelAwaitingInput = 0;
    double AwaitingInputStartedAt = 0.;
    double PrefetchStartedAt = 0.;
    double TravelStartedAt = 0.;
    uint64 LastObservedEngineFrame = 0;
    double LastFrameAt = 0.;
    double LargestFrame = 0.;
    double PrefetchLargestFrame = 0.;
    bool bPrefetchReported = false;
    bool bPrefetchAssetsReported = false;
    bool bPendingPrefetchIncomplete = false;
    TArray<FSoftObjectPath> RequiredArrivalPaths;
    TSharedPtr<FStreamableHandle> PendingArrivalAssets;
    TSharedPtr<FStreamableHandle> ActiveArrivalAssets;
    FName ActiveId;
    FName PendingId;
    double RequestTime = 0.;
    double Deadline = 0.;
    double PrepareDeadline = 0;
    bool bReportedLoaded = false;
    bool bArrivalAssetsChecked = false;
    bool bDirectActive = false;
    bool bDirectPending = false;
};
