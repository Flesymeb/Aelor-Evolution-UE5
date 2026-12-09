#include "Core/ChapterDirectorSubsystem.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/AssetManager.h"
#if WITH_EDITOR
#include "Application/ThrottleManager.h"
#include "AssetCompilingManager.h"
#endif
#include "Engine/StreamableManager.h"
#include "Chapters/Ch01_Village.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "AI/NavigationSystemBase.h"
#include "AI/NavigationSystemConfig.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Kismet/GameplayStatics.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "LevelInstance/LevelInstanceLevelStreaming.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

const FName UChapterDirectorSubsystem::VillageId(TEXT("Ch01_Village"));
const FName UChapterDirectorSubsystem::MeadowId(TEXT("Ch02_Meadow"));
const FName UChapterDirectorSubsystem::RiversideId(TEXT("Ch03_Riverside"));

namespace
{
TArray<FSoftObjectPath> RiversideRequiredArrivalPaths()
{
    TArray<FSoftObjectPath> Paths;
    for (const TCHAR* Path : AelorArrivalAssets::Hero) Paths.Emplace(Path);
    Paths.Emplace(AelorArrivalAssets::PatrolSword);
    Paths.Emplace(AelorArrivalAssets::DraughtPickup);
    Paths.Emplace(AelorArrivalAssets::RiversideCoreSeal);
    return Paths;
}

TArray<FSoftObjectPath> RiversideArrivalPaths(bool bIncludeHero, bool bPIE)
{
    TArray<FSoftObjectPath> Paths;
    if (bIncludeHero) Paths = RiversideRequiredArrivalPaths();
    else
    {
        // Preserve the packaged hidden prefetch set. The full arrival request
        // still follows on promotion, as on the packaged fresh-world path.
        Paths.Emplace(AelorArrivalAssets::DraughtPickup);
        Paths.Emplace(AelorArrivalAssets::RiversideCoreSeal);
    }
    Paths.Emplace(AelorArrivalAssets::RiversideSealBacking);
    for (const TCHAR* Path : AelorArrivalAssets::RiversideArrivalCast) Paths.AddUnique(FSoftObjectPath(Path));
    Paths.Emplace(AelorArrivalAssets::RiversideExplorationScore);
    // The seal's masonry is required even if the optional particles fail to load.
    Paths.Emplace(AelorArrivalAssets::RiversideCorruption);
    // Keep stock packaged warm-up behavior. PIE loads the boss score with the arena instead.
    if (!bPIE) Paths.Emplace(AelorArrivalAssets::RiversideBossScore);
    return Paths;
}

#if WITH_EDITOR
// Mode 1 preserves Unreal's synchronous safety wait for navigation and collision
// meshes. Only the wait for decorative meshes is omitted during the lookahead.
TAutoConsoleVariable<bool> RiversidePIEAsyncDecoration(TEXT("HoH.RiversidePIE.AsyncDecoration"), true,
    TEXT("Allow decorative static mesh jobs to finish asynchronously during hidden Riverside PIE lookahead."));
IConsoleVariable* RiversidePIEMeshWaitMode()
{
    return IConsoleManager::Get().FindConsoleVariable(TEXT("Editor.AsyncStaticMeshPlayInEditorMode"));
}
#endif
}

static FAutoConsoleCommandWithWorldAndArgs AelorLoadChapter(
    TEXT("HoH.LoadChapter"), TEXT("HoH.LoadChapter <ChapterId> [stream]"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (!World || !World->IsGameWorld() || !World->GetGameInstance() || Args.IsEmpty()) return;
        if (Args.Num() > 1 && !Args[1].Equals(TEXT("stream"), ESearchCase::IgnoreCase)) return;
        if (auto* Director = World->GetGameInstance()->GetSubsystem<UChapterDirectorSubsystem>())
            Director->StreamToChapter(World, FName(*Args[0]), true);
    }));

void UChapterDirectorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    FHoHChapterEntry Entry;
    Entry.ChapterWorld = TSoftObjectPtr<UWorld>(FSoftObjectPath(
        TEXT("/Game/Chapters/Ch01_Village/L_Ch01_Village.L_Ch01_Village")));
    Entry.StartTag = VillageId;
    Chapters.Add(VillageId, Entry);
    Entry.ChapterWorld = TSoftObjectPtr<UWorld>(FSoftObjectPath(
        TEXT("/Game/Chapters/Ch02_Meadow/L_Ch02_Meadow.L_Ch02_Meadow")));
    Entry.StartTag = MeadowId;
    Chapters.Add(MeadowId, Entry);
    Entry.ChapterWorld = TSoftObjectPtr<UWorld>(FSoftObjectPath(
        TEXT("/Game/Chapters/Ch03_Riverside/L_Ch03_Riverside.L_Ch03_Riverside")));
    Entry.StartTag = RiversideId;
    Chapters.Add(RiversideId, Entry);
    FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddUObject(this,
        &UChapterDirectorSubsystem::RecordRiversideGarbageCollection, static_cast<const TCHAR*>(TEXT("gc_begin")));
    FCoreUObjectDelegates::GarbageCollectComplete.AddUObject(this,
        &UChapterDirectorSubsystem::RecordRiversideGarbageCollection, static_cast<const TCHAR*>(TEXT("gc_complete")));
}

void UChapterDirectorSubsystem::Deinitialize()
{
    FCoreUObjectDelegates::GetPreGarbageCollectDelegate().RemoveAll(this);
    FCoreUObjectDelegates::GarbageCollectComplete.RemoveAll(this);
    ResetForWorld(nullptr);
    Super::Deinitialize();
}

void UChapterDirectorSubsystem::ResetForWorld(UWorld* World)
{
    if (StreamWorld.Get() == World && World) return;
    if (UWorld* Old = StreamWorld.Get())
    {
        RestoreLoadingPriority(*Old);
        Old->GetTimerManager().ClearTimer(TransitionTimer);
        Old->GetTimerManager().ClearTimer(MeadowPrefetchTimer);
        Old->GetTimerManager().ClearTimer(RiversidePrefetchTimer);
    }
    bRestoreLoadingPriority = false;
    RestoreRiversideRegistrationBudget();
    ClearPrefetch();
    if (auto* Stream = PendingStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    if (auto* Stream = ActiveStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    ActiveStream.Reset();
    PendingStream.Reset();
    RetiringFailedStreams.Reset();
    RetiringMeadowStream.Reset();
    RetiringMeadowChildren.Reset();
    RiversideRetirementTravelId = 0;
    MeadowRetirementStartedAt = 0.;
#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
    MeadowLifetimeLevels.Reset();
    bMeadowLifetimeReleased = false;
#endif
    if (PendingArrivalAssets) PendingArrivalAssets->CancelHandle();
    RequiredArrivalPaths.Reset();
    PendingArrivalAssets.Reset();
    PendingLookaheadAssets.Reset();
    ActiveArrivalAssets.Reset();
    PendingId = ActiveId = NAME_None;
    TravelAwaitingInput = 0;
    bDirectActive = bDirectPending = false;
    RequestTime = PrepareDeadline = 0.;
    bReportedLoaded = false;
    LastFrameAt = LargestFrame = 0.;
    LastObservedEngineFrame = 0;
    StreamWorld = World;
}

APlayerStart* UChapterDirectorSubsystem::FindStart(ULevel* Level, FName Tag) const
{
    APlayerStart* Found = nullptr;
    if (Level)
        for (AActor* Actor : Level->Actors)
            if (auto* Start = Cast<APlayerStart>(Actor); IsValid(Start) && Start->PlayerStartTag == Tag)
            {
                if (Found) return nullptr;
                Found = Start;
            }
    return Found;
}

bool UChapterDirectorSubsystem::BootDirect(AAelorOpeningController& Controller)
{
    UWorld* World = Controller.GetWorld();
    for (const auto& [Id, Entry] : Chapters)
    {
        const FString Map = FPackageName::GetShortName(Entry.ChapterWorld.GetLongPackageName());
        if (!UGameplayStatics::GetCurrentLevelName(World, true).Equals(Map)) continue;
        ResetForWorld(World);
        PendingId = Id;
        bDirectPending = true;
        PrepareDeadline = 0.;
        RequestTime = TravelStartedAt = FPlatformTime::Seconds();
        PendingTravelId = ++TravelSerial;
        LargestFrame = 0.;
        RecordTravelStage(TEXT("direct_entry"), Id, PendingTravelId, TravelStartedAt);
        Deadline = RequestTime + 300.;
        Controller.BeginArrival(Id, RequestTime, true);
        QueueArrivalAssets(Id, false);
        World->GetTimerManager().SetTimer(TransitionTimer, this,
            &UChapterDirectorSubsystem::PollTransition, .08f, true);
        return true;
    }
    return false;
}

ULevelStreamingDynamic* UChapterDirectorSubsystem::QueueHiddenLevel(UWorld& World, FName ChapterId)
{
    const auto* Entry = Chapters.Find(ChapterId);
    if (!Entry) return nullptr;
    ULevelStreamingDynamic::FLoadLevelInstanceParams Params(
        &World, Entry->ChapterWorld.GetLongPackageName(), FTransform::Identity);
    Params.bInitiallyVisible = false;
    bool bQueued = false;
    auto* Stream = ULevelStreamingDynamic::LoadLevelInstance(Params, bQueued);
    return bQueued ? Stream : nullptr;
}

#if WITH_EDITOR
void UChapterDirectorSubsystem::SetTravelTickExemption(bool bEnable)
{
    if (bEnable == bTravelTickExempt) return;

    // UE's asset compiler requests Slate responsive mode while work is queued.
    // In PIE that skips gameplay world ticks, even when the editor still renders.
    FSlateThrottleManager::Get().DisableThrottle(bEnable);
    bTravelTickExempt = bEnable;
    UE_LOG(LogTemp, Display, TEXT("Aelor: PIE chapter streaming tick exemption=%d"), bEnable);
}
#endif

void UChapterDirectorSubsystem::SetRiversideLookaheadMeshPolicy(bool bEnable)
{
#if WITH_EDITOR
    IConsoleVariable* Mode = RiversidePIEMeshWaitMode();
    if (bEnable)
    {
        if (!bRiversideLookaheadMeshPolicy && Mode && Mode->GetInt() == 0 &&
            RiversidePIEAsyncDecoration.GetValueOnGameThread())
        {
            Mode->SetWithCurrentPriority(1);
            bRiversideLookaheadMeshPolicy = Mode->GetInt() == 1;
            if (bRiversideLookaheadMeshPolicy)
                UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside PIE static mesh wait mode 1 (collision/navigation)"));
        }
    }
    else if (bRiversideLookaheadMeshPolicy)
    {
        if (Mode && Mode->GetInt() == 1) Mode->SetWithCurrentPriority(0);
        bRiversideLookaheadMeshPolicy = false;
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside PIE static mesh wait mode restored"));
    }
#endif
}

void UChapterDirectorSubsystem::ClearPrefetch()
{
    SetRiversideLookaheadMeshPolicy(false);
#if WITH_EDITOR
    SetTravelTickExemption(false);
#endif
    if (auto* Stream = PrefetchedStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    PrefetchedStream.Reset();
    PrefetchedId = NAME_None;
    PrefetchedArrivalAssets.Reset();
    PrefetchTravelId = 0;
    bPrefetchReported = false;
}

void UChapterDirectorSubsystem::RecordTravelStage(const TCHAR* Stage, FName ChapterId,
    uint64 TravelId, double Began) const
{
    const double Now = FPlatformTime::Seconds();
    TRACE_BOOKMARK(TEXT("AelorTravel %s %s %llu"), *ChapterId.ToString(), Stage,
        static_cast<unsigned long long>(TravelId));
    const ULevelStreamingDynamic* Stream = TravelId == PrefetchTravelId && PrefetchedStream.IsValid()
        ? PrefetchedStream.Get() : TravelId == PendingTravelId && PendingStream.IsValid()
        ? PendingStream.Get() : TravelId == PendingTravelId && ChapterId == ActiveId ? ActiveStream.Get() : nullptr;
    UE_LOG(LogTemp, Display, TEXT("AelorTravel id=%llu chapter=%s stage=%s now=%.6f total_ms=%.1f stream=%s"),
        static_cast<unsigned long long>(TravelId), *ChapterId.ToString(), Stage, Now, (Now - Began) * 1000.,
        Stream ? *Stream->GetWorldAssetPackageName() : TEXT("direct_or_retired"));
}

void UChapterDirectorSubsystem::RecordPrefetchQueued(FName ChapterId)
{
    PrefetchTravelId = ++TravelSerial;
    PrefetchStartedAt = FPlatformTime::Seconds();
    bPrefetchReported = false;
    bPrefetchAssetsReported = false;
    PrefetchLargestFrame = 0.;
    RecordTravelStage(TEXT("prefetch_queued"), ChapterId, PrefetchTravelId, PrefetchStartedAt);
}

void UChapterDirectorSubsystem::RecordRiversideGarbageCollection(const TCHAR* Stage) const
{
    if (ActiveId != RiversideId || !RiversideRetirementTravelId) return;
    double EvidenceWindowSeconds = 150.;
#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
    if (!MeadowLifetimeLevels.IsEmpty()) EvidenceWindowSeconds = 250.;
#endif
    if (FPlatformTime::Seconds() - MeadowRetirementStartedAt > EvidenceWindowSeconds) return;
    const ULevelStreaming* Stream = RetiringMeadowStream.Get();
    const UWorld* World = StreamWorld.Get();
    int32 ListedChildren = 0, LoadedChildren = 0, VisibleChildren = 0;
    for (const TWeakObjectPtr<ULevelStreaming>& Entry : RetiringMeadowChildren)
    {
        if (ULevelStreaming* Child = Entry.Get())
        {
            ListedChildren += World && World->GetStreamingLevels().Contains(Child);
            LoadedChildren += Child->GetLoadedLevel() != nullptr;
            VisibleChildren += Child->IsLevelVisible();
        }
    }
    UE_LOG(LogTemp, Display,
        TEXT("AelorTravel id=%llu chapter=Ch03_Riverside stage=%s now=%.6f meadow_registered=%d meadow_loaded=%d meadow_listed=%d child_streams=%d child_listed=%d child_loaded=%d child_visible=%d"),
        static_cast<unsigned long long>(RiversideRetirementTravelId), Stage, FPlatformTime::Seconds(),
        Stream && Stream->IsLevelVisible(), Stream && Stream->GetLoadedLevel(),
        World && Stream && World->GetStreamingLevels().Contains(RetiringMeadowStream.Get()),
        RetiringMeadowChildren.Num(), ListedChildren, LoadedChildren, VisibleChildren);
#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
    RecordMeadowLevelLifetime(Stage, World);
#endif
}

#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
void UChapterDirectorSubsystem::RecordMeadowLevelLifetime(const TCHAR* Stage, const UWorld* World) const
{
    if (MeadowLifetimeLevels.IsEmpty()) return;
    const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
    UE_LOG(LogTemp, Display, TEXT("AelorMeadowLifetime id=%llu stage=%s now=%.6f levels=%d released=%d physical_mib=%llu available_mib=%llu"),
        static_cast<unsigned long long>(RiversideRetirementTravelId), Stage, FPlatformTime::Seconds(),
        MeadowLifetimeLevels.Num(), bMeadowLifetimeReleased,
        static_cast<unsigned long long>(Memory.UsedPhysical / (1024 * 1024)),
        static_cast<unsigned long long>(Memory.AvailablePhysical / (1024 * 1024)));
    for (const FRetiredMeadowLevel& Entry : MeadowLifetimeLevels)
    {
        ULevel* Level = Entry.Observed.Get();
        UE_LOG(LogTemp, Display, TEXT("AelorMeadowLifetime stage=%s level=%s object=%p alive=%d held=%d registered=%d visible=%d"),
            Stage, *Entry.Path, static_cast<const void*>(Level), Level != nullptr, Entry.Held.Get() != nullptr,
            World && Level && World->GetLevels().Contains(Level), Level && Level->bIsVisible);
    }
}

void UChapterDirectorSubsystem::ReleaseMeadowLevelHold(const UWorld* World)
{
    for (FRetiredMeadowLevel& Entry : MeadowLifetimeLevels)
        Entry.Held.Reset();
    bMeadowLifetimeReleased = true;
    RecordMeadowLevelLifetime(TEXT("released"), World);
}
#endif

void UChapterDirectorSubsystem::ObserveTravelFrame(bool bGameplayInputAvailable)
{
    if (TravelAwaitingInput && bGameplayInputAvailable)
    {
        RecordTravelStage(TEXT("input_unlocked"), ActiveId, TravelAwaitingInput, AwaitingInputStartedAt);
        TravelAwaitingInput = 0;
    }
    const double Now = FPlatformTime::Seconds();
#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
    if (!MeadowLifetimeLevels.IsEmpty() && !bMeadowLifetimeReleased && Now - MeadowRetirementStartedAt >= 135.)
        ReleaseMeadowLevelHold(StreamWorld.Get());
#endif
    if (LastFrameAt > 0.)
    {
        const double Gap = Now - LastFrameAt;
        if (IsPending()) LargestFrame = FMath::Max(LargestFrame, Gap);
        if (const UWorld* World = StreamWorld.Get(); ActiveId == MeadowId && World &&
            World->GetTimerManager().TimerExists(RiversidePrefetchTimer) && Gap >= .10)
        {
            UE_LOG(LogTemp, Display, TEXT("AelorTravel chapter=Ch02_Meadow stage=prelookahead_frame now=%.6f gap_ms=%.1f engine_frames=%llu"),
                Now, Gap * 1000., static_cast<unsigned long long>(GFrameCounter - LastObservedEngineFrame));
        }
        if (const auto* Stream = PrefetchedStream.Get(); Stream &&
            Now - FMath::Max(LastFrameAt, PrefetchStartedAt) > PrefetchLargestFrame)
        {
            PrefetchLargestFrame = Now - FMath::Max(LastFrameAt, PrefetchStartedAt);
            if ((PrefetchedId == RiversideId || ActiveId == RiversideId) && PrefetchLargestFrame >= .10)
            {
#if WITH_EDITOR
                const int32 Compiling = FAssetCompilingManager::Get().GetNumRemainingAssets();
#else
                const int32 Compiling = 0;
#endif
                const uint64 EngineFrameDelta = GFrameCounter - LastObservedEngineFrame;
                TRACE_BOOKMARK(TEXT("Aelor chapter prefetch gap %.1f ms, %llu engine frames"),
                    PrefetchLargestFrame * 1000., static_cast<unsigned long long>(EngineFrameDelta));
                UE_LOG(LogTemp, Display,
                    TEXT("AelorTravel id=%llu stage=prefetch_peak now=%.6f gap_ms=%.1f level_loaded=%d cast_loaded=%d assets_compiling=%d engine_frames=%llu"),
                    static_cast<unsigned long long>(PrefetchTravelId), Now, PrefetchLargestFrame * 1000.,
                    Stream->GetLoadedLevel() != nullptr,
                    !PrefetchedArrivalAssets || PrefetchedArrivalAssets->HasLoadCompleted(), Compiling,
                    static_cast<unsigned long long>(EngineFrameDelta));
            }
        }
    }
    LastFrameAt = Now;
    LastObservedEngineFrame = GFrameCounter;
    if (const auto* Stream = PrefetchedStream.Get();
        Stream && !bPrefetchReported && Stream->GetLoadedLevel())
    {
        bPrefetchReported = true;
        RecordTravelStage(TEXT("prefetch_done"), PrefetchedId, PrefetchTravelId, PrefetchStartedAt);
    }
    if (!bPrefetchAssetsReported &&
        PrefetchedArrivalAssets && PrefetchedArrivalAssets->HasLoadCompleted())
    {
        bPrefetchAssetsReported = true;
        RecordTravelStage(TEXT("prefetch_assets_done"), PrefetchedId, PrefetchTravelId, PrefetchStartedAt);
    }
#if WITH_EDITOR
    if (bTravelTickExempt && !IsPending() && (!PrefetchedStream.IsValid() ||
        (bPrefetchReported && (!PrefetchedArrivalAssets || bPrefetchAssetsReported) &&
            FAssetCompilingManager::Get().GetNumRemainingAssets() == 0)))
    {
        SetTravelTickExemption(false);
        SetRiversideLookaheadMeshPolicy(false);
    }
#endif
}

void UChapterDirectorSubsystem::PrefetchFrontend(UWorld* World, FName ChapterId)
{
    if (!World || World->GetGameInstance() != GetGameInstance()) return;
    ResetForWorld(World);
    if (IsPending() || !ActiveId.IsNone() || PrefetchedStream.IsValid()) return;
    PrefetchedStream = QueueHiddenLevel(*World, ChapterId);
    if (!PrefetchedStream.IsValid()) return;
    PrefetchedId = ChapterId;
    RecordPrefetchQueued(ChapterId);
    TArray<FSoftObjectPath> HeroPaths;
    for (const TCHAR* Path : AelorArrivalAssets::Hero) HeroPaths.Emplace(Path);
    PrefetchedArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(HeroPaths));
    UE_LOG(LogTemp, Display, TEXT("Aelor: frontend prefetch queued (hidden) id=%s"), *ChapterId.ToString());
    CSV_EVENT_GLOBAL(TEXT("AelorFrontendPrefetchQueued %s"), *ChapterId.ToString());
}

void UChapterDirectorSubsystem::ScheduleMeadowPrefetch(UWorld* World)
{
    if (World && World == StreamWorld.Get() && ActiveId == VillageId && !bDirectActive)
        World->GetTimerManager().SetTimer(MeadowPrefetchTimer, this,
            &UChapterDirectorSubsystem::PrefetchMeadow, 4.f, false);
}

void UChapterDirectorSubsystem::PrefetchMeadow()
{
    auto* World = StreamWorld.Get();
    if (!World || IsPending() || ActiveId != VillageId || PrefetchedStream.IsValid()) return;
    // There is only one lookahead slot, and it never registers the level or spawns encounters.
    PrefetchedStream = QueueHiddenLevel(*World, MeadowId);
    if (!PrefetchedStream.IsValid()) return;
    PrefetchedId = MeadowId;
    RecordPrefetchQueued(MeadowId);
    PrefetchedStream->SetPriority(-5);
    // Prime the largest first-encounter rig while the player still controls Village.
    TArray<FSoftObjectPath> ScoutMeshPath = { FSoftObjectPath(AelorArrivalAssets::SparrowMesh) };
    PrefetchedArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(
        MoveTemp(ScoutMeshPath), FStreamableDelegate(), -5);
    UE_LOG(LogTemp, Display, TEXT("Aelor: next-chapter Meadow map and archer rig prefetch queued (hidden)"));
    CSV_EVENT_GLOBAL(TEXT("AelorMeadowPrefetchQueued"));
}

void UChapterDirectorSubsystem::ScheduleRiversidePrefetch()
{
    auto* World = StreamWorld.Get();
    if (!World || ActiveId != MeadowId || bDirectActive || PrefetchedStream.IsValid() ||
        World->GetTimerManager().TimerExists(RiversidePrefetchTimer)) return;

    // Give the incoming Meadow view its own first-render window. In PIE that
    // rendering can stall on cold D3D12 PSOs even with no assets compiling.
    World->GetTimerManager().SetTimer(RiversidePrefetchTimer, this,
        &UChapterDirectorSubsystem::PrefetchRiverside, 3.f, false);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside lookahead scheduled after Meadow render warmup"));
}

void UChapterDirectorSubsystem::PrefetchRiverside()
{
    auto* World = StreamWorld.Get();
    if (!World || IsPending() || ActiveId != MeadowId || bDirectActive || PrefetchedStream.IsValid()) return;
    World->GetTimerManager().ClearTimer(RiversidePrefetchTimer);
    PrefetchedStream = QueueHiddenLevel(*World, RiversideId);
    if (!PrefetchedStream.IsValid()) return;
    PrefetchedId = RiversideId;
#if WITH_EDITOR
    if (World->WorldType == EWorldType::PIE)
    {
        SetTravelTickExemption(true);
        SetRiversideLookaheadMeshPolicy(true);
    }
#endif
    RecordPrefetchQueued(RiversideId);
    PrefetchedStream->SetPriority(-5);
    PrefetchedArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(
        RiversideArrivalPaths(World->WorldType == EWorldType::PIE, World->WorldType == EWorldType::PIE), FStreamableDelegate(), -5);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside map prefetch queued (hidden)"));
    CSV_EVENT_GLOBAL(TEXT("AelorRiversidePrefetchQueued"));
}

void UChapterDirectorSubsystem::PrefetchVillageHomecoming()
{
    UWorld* World = StreamWorld.Get();
    if (!World || IsPending() || ActiveId != RiversideId || bDirectActive || PrefetchedStream.IsValid()) return;

    PrefetchedStream = QueueHiddenLevel(*World, VillageId);
    if (!PrefetchedStream.IsValid()) return;
    PrefetchedId = VillageId;
    PrefetchedStream->SetPriority(-5);
#if WITH_EDITOR
    if (World->WorldType == EWorldType::PIE) SetTravelTickExemption(true);
#endif
    RecordPrefetchQueued(VillageId);
    TArray<FSoftObjectPath> Paths;
    for (const TCHAR* Path : AelorArrivalAssets::VillageReunion) Paths.Emplace(Path);
    for (const TCHAR* Path : AelorArrivalAssets::VillageCivilians) Paths.Emplace(Path);
    PrefetchedArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(
        MoveTemp(Paths), FStreamableDelegate(), -5);
}

bool UChapterDirectorSubsystem::QueueFreshPillarWorld(UWorld& World, UAelorOpeningSave& Intent, double SettledAt, bool bReveal)
{
    const FName Shell(TEXT("/Game/Maps/L_Frontend"));
    if (FreshPillarIntent || StreamWorld.Get() != &World || ActiveId != MeadowId || IsPending() ||
        !FPackageName::DoesPackageExist(Shell.ToString())) return false;

    FreshPillarIntent = &Intent;
    FreshPillarSettledAt = SettledAt;
    bFreshPillarReveal = bReveal;
    PillarSourceWorldId = World.GetUniqueID();
    UE_LOG(LogTemp, Display, TEXT("Aelor: fresh Pillar world departing world=%u package=%s xp=%d lamps=%d"),
        PillarSourceWorldId, *World.GetOutermost()->GetName(), Intent.Progress.XP, Intent.LitBeaconIds.Num());
    return true;
}

const UAelorOpeningSave* UChapterDirectorSubsystem::TakeFreshPillarWorld(
    UWorld& World, double& SettledAt, bool& bReveal)
{
    if (!FreshPillarIntent || !World.URL.HasOption(TEXT("AelorPillarFreshWorld")) ||
        StreamWorld.Get() == &World) return nullptr;
    // Retire the old world's weak runtime state before queuing anything in the new shell.
    ResetForWorld(&World);
    UE_LOG(LogTemp, Display, TEXT("Aelor: fresh Pillar world arrived old_world=%u new_world=%u package=%s"),
        PillarSourceWorldId, World.GetUniqueID(), *World.GetOutermost()->GetName());
    SettledAt = FreshPillarSettledAt;
    bReveal = bFreshPillarReveal;
    const UAelorOpeningSave* Intent = FreshPillarIntent.Get();
    FreshPillarIntent = nullptr;
    return Intent;
}

void UChapterDirectorSubsystem::NotePillarInteraction()
{
    if (PrefetchedId != RiversideId) return;
    ObserveTravelFrame();
    RecordTravelStage(TEXT("pillar_interact"), RiversideId, PrefetchTravelId, PrefetchStartedAt);
    UE_LOG(LogTemp, Display, TEXT("AelorTravel Riverside prekey_prefetch_peak_ms=%.1f"), PrefetchLargestFrame * 1000.);
#if WITH_EDITOR
    if (const UWorld* World = StreamWorld.Get(); World && World->WorldType == EWorldType::PIE)
    {
        if (auto* Stream = PrefetchedStream.Get())
            Stream->SetPriority(20); // Reorder the hidden stream without showing the level through CG06.
    }
#endif
}

void UChapterDirectorSubsystem::NoteTravelMovement() const
{
    RecordTravelStage(TEXT("first_movement"), ActiveId, PendingTravelId, TravelStartedAt);
}

bool UChapterDirectorSubsystem::StreamToChapter(UObject* Context, FName ChapterId, bool bDiagnostic)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorChapterQueueRequest);
    UWorld* World = GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull);
    if (!World || World->GetGameInstance() != GetGameInstance()) return false;
    ResetForWorld(World);
    const FHoHChapterEntry* Entry = Chapters.Find(ChapterId);
    auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController());
    if (!Entry || !Controller)
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: rejected unknown chapter %s"), *ChapterId.ToString());
        return false;
    }
    if (ActiveId == ChapterId || PendingId == ChapterId)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: repeat chapter request ignored id=%s"), *ChapterId.ToString());
        return true;
    }
    if (IsPending() || !Controller->CanBeginArrival()) return false;
    // A map opened directly is the persistent level and cannot be retired as a sublevel.
    if (bDirectActive)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: cross-chapter diagnostics require the frontend streaming shell"));
        return false;
    }
    if (!FPackageName::DoesPackageExist(Entry->ChapterWorld.GetLongPackageName()))
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: chapter package not available id=%s"), *ChapterId.ToString());
        return false;
    }
    const double QueuedAt = FPlatformTime::Seconds();
    CSV_EVENT_GLOBAL(TEXT("AelorChapterRequest %s"), *ChapterId.ToString());

    World->GetTimerManager().ClearTimer(MeadowPrefetchTimer);
    World->GetTimerManager().ClearTimer(RiversidePrefetchTimer);
    ULevelStreamingDynamic* Stream = PrefetchedId == ChapterId ? PrefetchedStream.Get() : nullptr;
    if (Stream && Stream->GetLevelStreamingState() != ELevelStreamingState::FailedToLoad)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter prefetch promoted id=%s stream=%s package_already_loaded=%d"),
            *ChapterId.ToString(), *Stream->GetWorldAssetPackageName(), Stream->GetLoadedLevel() != nullptr);
        ObserveTravelFrame();
        if (ChapterId == RiversideId)
            UE_LOG(LogTemp, Display, TEXT("AelorTravel Riverside pretrigger_peak_gap_ms=%.1f system_used_physical_mib=%llu"),
                PrefetchLargestFrame * 1000., static_cast<unsigned long long>(FPlatformMemory::GetStats().UsedPhysical / (1024 * 1024)));
        LargestFrame = 0.;
        PendingTravelId = PrefetchTravelId;
        TravelStartedAt = PrefetchStartedAt;
        bPendingPrefetchIncomplete = !bPrefetchReported;
        PendingLookaheadAssets = MoveTemp(PrefetchedArrivalAssets);
        PrefetchedStream.Reset();
        PrefetchedId = NAME_None;
    }
    else
    {
        ClearPrefetch();
        PendingTravelId = ++TravelSerial;
        TravelStartedAt = QueuedAt;
        LargestFrame = 0.;
        bPendingPrefetchIncomplete = false;
        Stream = QueueHiddenLevel(*World, ChapterId);
    }
    if (!Stream) return false;
    PendingId = ChapterId;
    PendingStream = Stream;
#if WITH_EDITOR
    if (World->WorldType == EWorldType::PIE && (ChapterId == RiversideId ||
        (ChapterId == VillageId && ActiveId == RiversideId)))
        SetTravelTickExemption(true);
#endif
    Stream->SetPriority(20);
    RaiseLoadingPriority(*World);
    RequestTime = QueuedAt;
    RecordTravelStage(TEXT("player_trigger"), ChapterId, PendingTravelId, TravelStartedAt);
    Deadline = RequestTime + 300.;
    PrepareDeadline = 0.;
    bReportedLoaded = false;
    UE_LOG(LogTemp, Display, TEXT("Aelor: chapter request id=%s"), *ChapterId.ToString());
    Controller->BeginArrival(ChapterId, RequestTime, bDiagnostic);
    QueueArrivalAssets(ChapterId, Controller->NeedsSwordForVillageArrival(), Controller->NeedsVillageReunionAssets());
    World->GetTimerManager().SetTimer(TransitionTimer, this,
        &UChapterDirectorSubsystem::PollTransition, .05f, true);
    if (ChapterId == RiversideId && ActiveId == MeadowId && Stream->GetLoadedLevel()) PollTransition();
    return true;
}

void UChapterDirectorSubsystem::QueueArrivalAssets(FName ChapterId, bool bNeedsSword, bool bNeedsReunion)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorChapterQueueArrivalAssets);
    bArrivalAssetsChecked = false;
    RequiredArrivalPaths.Reset();
    if (ChapterId == RiversideId)
    {
        RequiredArrivalPaths = RiversideRequiredArrivalPaths();
        // A promoted lookahead already owns exactly this dependency set.
        const UWorld* World = StreamWorld.Get();
        if (World && World->WorldType == EWorldType::PIE &&
            PendingLookaheadAssets && !PendingLookaheadAssets->WasCanceled())
        {
            PendingArrivalAssets = MoveTemp(PendingLookaheadAssets);
            RecordTravelStage(TEXT("arrival_handle_reused"), ChapterId, PendingTravelId, TravelStartedAt);
        }
        else
            PendingArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(RiversideArrivalPaths(true, World && World->WorldType == EWorldType::PIE));
        CSV_EVENT_GLOBAL(TEXT("AelorChapterAssetsQueued %s"), *ChapterId.ToString());
        return;
    }
    if (ChapterId == MeadowId)
        for (const TCHAR* Path : AelorArrivalAssets::Meadow) RequiredArrivalPaths.Emplace(Path);
    else
    {
        for (const TCHAR* Path : AelorArrivalAssets::Hero) RequiredArrivalPaths.Emplace(Path);
        if (bNeedsSword)
            RequiredArrivalPaths.Emplace(AelorArrivalAssets::PatrolSword);
        if (ChapterId == VillageId && !bNeedsReunion)
            RequiredArrivalPaths.Emplace(AelorArrivalAssets::FirstSwordDraw);
        if (ChapterId == VillageId && bNeedsReunion)
            for (const TCHAR* Path : AelorArrivalAssets::VillageReunion) RequiredArrivalPaths.Emplace(Path);
    }
    // Only the requested destination and equipment are required at handback.
    TArray<FSoftObjectPath> ArrivalPaths = RequiredArrivalPaths;
    if (ChapterId == MeadowId)
        if (const UWorld* World = StreamWorld.Get(); World && World->WorldType == EWorldType::PIE)
            if (const auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController());
                Controller && Controller->NeedsRidgeSwordForMeadowArrival())
            {
                // Let the earned weapon build in parallel with Meadow registration, not
                // when the reconstructed pawn first renders after input unlock.
                ArrivalPaths.Emplace(AelorArrivalAssets::RidgeSword);
                RecordTravelStage(TEXT("ridgewarden_mesh_queued"), ChapterId, PendingTravelId, TravelStartedAt);
            }
    if (ChapterId == VillageId)
        for (const TCHAR* Path : AelorArrivalAssets::VillageCivilians) ArrivalPaths.Emplace(Path);
    if (ChapterId == VillageId && !bNeedsReunion)
        for (const TCHAR* Path : {AelorArrivalAssets::VillageRaidAmbience, AelorArrivalAssets::OrenMesh, AelorArrivalAssets::OrenBound,
            AelorArrivalAssets::OrenWalk, AelorArrivalAssets::GuardJog,
            AelorArrivalAssets::OrenIdle, AelorArrivalAssets::GuardMesh, AelorArrivalAssets::GuardIdle,
            AelorArrivalAssets::GuardTell,
            AelorArrivalAssets::GuardAttack, AelorArrivalAssets::IshaReach, AelorArrivalAssets::IshaIdle,
            AelorArrivalAssets::BeaconLantern, AelorArrivalAssets::LampRekindle,
            AelorArrivalAssets::QuartermasterMesh, AelorArrivalAssets::QuartermasterIdle,
            AelorArrivalAssets::QuartermasterGreeting, AelorArrivalAssets::SparrowMesh, AelorArrivalAssets::SparrowIdle})
            ArrivalPaths.AddUnique(FSoftObjectPath(Path));
    PendingArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(ArrivalPaths));
    CSV_EVENT_GLOBAL(TEXT("AelorChapterAssetsQueued %s"), *ChapterId.ToString());
    if (ChapterId == MeadowId) CSV_EVENT_GLOBAL(TEXT("AelorMeadowAssetsQueued"));
}

void UChapterDirectorSubsystem::PollTransition()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorChapterPollTransition);
    auto* Stream = PendingStream.Get();
    auto* World = StreamWorld.Get();
    if (!World) return;
    if (!bDirectPending && (!Stream || Stream->GetLevelStreamingState() == ELevelStreamingState::FailedToLoad ||
        FPlatformTime::Seconds() >= Deadline))
    {
        Finish(false, TEXT("level did not become visible"));
        return;
    }
    if (!bDirectPending && !bReportedLoaded && Stream->GetLoadedLevel())
    {
        bReportedLoaded = true;
        if (bPendingPrefetchIncomplete)
            RecordTravelStage(TEXT("prefetch_done"), PendingId, PendingTravelId, TravelStartedAt);
        RecordTravelStage(TEXT("level_loaded"), PendingId, PendingTravelId, TravelStartedAt);
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter package loaded id=%s ms=%.1f"),
            *PendingId.ToString(), (FPlatformTime::Seconds() - RequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterPackageLoaded %s"), *PendingId.ToString());
    }
    if (!bArrivalAssetsChecked && (!PendingArrivalAssets || PendingArrivalAssets->HasLoadCompleted()))
    {
        for (const FSoftObjectPath& Path : RequiredArrivalPaths)
            if (!Path.ResolveObject())
            {
                UE_LOG(LogTemp, Warning, TEXT("Aelor: arrival dependency missing id=%s asset=%s"), *PendingId.ToString(), *Path.ToString());
                Finish(false, TEXT("arrival asset missing"));
                return;
            }
        bArrivalAssetsChecked = true;
        RecordTravelStage(TEXT("arrival_assets_ready"), PendingId, PendingTravelId, TravelStartedAt);
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter arrival assets ready id=%s ms=%.1f"),
            *PendingId.ToString(), (FPlatformTime::Seconds() - RequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterAssetsReady %s"), *PendingId.ToString());
        if (PendingId == MeadowId) CSV_EVENT_GLOBAL(TEXT("AelorMeadowAssetsReady"));
    }
    if (!RetiringFailedStreams.IsEmpty())
    {
        RetiringFailedStreams.RemoveAll([](const TWeakObjectPtr<ULevelStreaming>& Entry)
        {
            const ULevelStreaming* Retiring = Entry.Get();
            return !Retiring || !Retiring->GetLoadedLevel();
        });
        if (!RetiringFailedStreams.IsEmpty()) return;
        RecordTravelStage(TEXT("failed_stream_retired"), PendingId, PendingTravelId, TravelStartedAt);
    }
    if (!bDirectPending && !Stream->IsLevelVisible())
    {
        // A streamed actor's BeginPlay can run during AddToWorld. Install critical
        // presentation before starting registration, not merely before possession.
        if (bArrivalAssetsChecked && Stream->GetLoadedLevel() && !Stream->ShouldBeVisible())
        {
            if (PendingId == VillageId)
            {
                const auto* Nav = World->GetNavigationSystem();
                const auto* Settings = World->GetWorldSettings();
                const auto* Config = Settings ? Settings->GetNavigationSystemConfig() : nullptr;
                UE_LOG(LogTemp, Display, TEXT("Aelor: Village registration nav_live=%s nav_config=%s"),
                    Nav ? *Nav->GetClass()->GetPathName() : TEXT("none"),
                    Config ? *Config->NavigationSystemClass.ToString() : TEXT("none"));
            }
            // Title Continue waits on the same Riverside component registration as the Pillar.
            if (PendingId == RiversideId)
            {
                // Use the engine's complete visual-mesh wait again before the first reveal.
                SetRiversideLookaheadMeshPolicy(false);
                RaiseRiversideRegistrationBudget();
            }
            Stream->SetShouldBeVisible(true);
            RecordTravelStage(TEXT("registration_requested"), PendingId, PendingTravelId, TravelStartedAt);
            UE_LOG(LogTemp, Display, TEXT("Aelor: chapter registration requested id=%s ms=%.1f"),
                *PendingId.ToString(), (FPlatformTime::Seconds() - RequestTime) * 1000.);
            CSV_EVENT_GLOBAL(TEXT("AelorChapterRegistrationRequested %s"), *PendingId.ToString());
        }
        return;
    }
    auto* Level = bDirectPending ? World->PersistentLevel.Get() : Stream->GetLoadedLevel();
    const auto* Entry = Chapters.Find(PendingId);
    auto* Start = Entry ? FindStart(Level, Entry->StartTag) : nullptr;
    auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController());
    if (!Start || !Controller)
    {
        Finish(false, TEXT("chapter start or controller missing"));
        return;
    }
    if (PrepareDeadline == 0.)
    {
        const double Now = FPlatformTime::Seconds();
        PrepareDeadline = -1.;
        RecordTravelStage(TEXT("level_shown"), PendingId, PendingTravelId, TravelStartedAt);
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter visible id=%s ms=%.1f"),
            *PendingId.ToString(), (Now - RequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterVisible %s"), *PendingId.ToString());
    }
    if (!bArrivalAssetsChecked)
    {
        if (FPlatformTime::Seconds() < Deadline) return;
        Finish(false, TEXT("arrival assets did not finish loading"));
        return;
    }
    if (PrepareDeadline < 0.) PrepareDeadline = FPlatformTime::Seconds() + 20.;
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorPrepareChapter);
    using Result = AAelorOpeningController::EArrivalResult;
    const Result State = Controller->PrepareChapter(PendingId, Level, *Start);
    if (State == Result::Waiting && FPlatformTime::Seconds() < PrepareDeadline) return;
    Finish(State == Result::Ready, State == Result::Ready ? TEXT("safe arrival") :
        State == Result::Waiting ? TEXT("navigation did not become ready") : TEXT("unsafe spawn or missing route actors"));

}

void UChapterDirectorSubsystem::RaiseLoadingPriority(UWorld& World)
{
    if (AWorldSettings* Settings = World.GetWorldSettings())
    {
        bRestoreLoadingPriority = true;
        bPreviousLoadingPriority = Settings->bHighPriorityLoadingLocal;
        Settings->bHighPriorityLoadingLocal = true;
    }
}

namespace
{
constexpr float RiversideRegistrationExtraMs = 25.f;
#if WITH_EDITOR
TAutoConsoleVariable<int32> RiversidePIERegistrationExtra(
    TEXT("HoH.RiversidePIE.RegistrationExtraMs"), 25,
    TEXT("PIE Riverside registration experiment. Select 25 (control) or 40 (trial)."));
#endif
IConsoleVariable* PriorityRegistrationBudget()
{
    return IConsoleManager::Get().FindConsoleVariable(TEXT("s.PriorityLevelStreamingActorsUpdateExtraTime"));
}
}

void UChapterDirectorSubsystem::RaiseRiversideRegistrationBudget()
{
    float RequestedMs = RiversideRegistrationExtraMs;
#if WITH_EDITOR
    if (const UWorld* World = StreamWorld.Get(); World && World->WorldType == EWorldType::PIE &&
        RiversidePIERegistrationExtra.GetValueOnGameThread() == 40)
        RequestedMs = 40.f;
#endif
    if (IConsoleVariable* Budget = PriorityRegistrationBudget())
    {
        const float BeforeMs = Budget->GetFloat();
        if (!PreviousRegistrationExtraMs.IsSet() && BeforeMs < RequestedMs)
        {
            PreviousRegistrationExtraMs = BeforeMs;
            Budget->SetWithCurrentPriority(RequestedMs);
            AppliedRegistrationExtraMs = Budget->GetFloat();
        }
        const auto Read = [](const TCHAR* Name)
        {
            const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
            return Var ? Var->GetFloat() : -1.f;
        };
        const UWorld* World = StreamWorld.Get();
        const AWorldSettings* Settings = World ? World->GetWorldSettings() : nullptr;
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside registration priority extra %.1f ms requested=%.1f prior=%.1f base=%.1f adaptive=%.0f high_local=%d"),
            Budget->GetFloat(), RequestedMs, BeforeMs, Read(TEXT("s.LevelStreamingActorsUpdateTimeLimit")),
            Read(TEXT("s.AdaptiveAddToWorld.Enabled")), Settings && Settings->bHighPriorityLoadingLocal);
    }
}

void UChapterDirectorSubsystem::RestoreRiversideRegistrationBudget()
{
    if (!PreviousRegistrationExtraMs.IsSet()) return;
    if (IConsoleVariable* Budget = PriorityRegistrationBudget())
    {
        const bool bStillOwned = Budget->GetFloat() == AppliedRegistrationExtraMs;
        if (bStillOwned) Budget->SetWithCurrentPriority(PreviousRegistrationExtraMs.GetValue());
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside registration scope ended owned=%d effective=%.1f original=%.1f"),
            bStillOwned, Budget->GetFloat(), PreviousRegistrationExtraMs.GetValue());
    }
    PreviousRegistrationExtraMs.Reset();
}

void UChapterDirectorSubsystem::RestoreLoadingPriority(UWorld& World)
{
    RestoreRiversideRegistrationBudget();
    if (!bRestoreLoadingPriority) return;
    if (AWorldSettings* Settings = World.GetWorldSettings())
        Settings->bHighPriorityLoadingLocal = bPreviousLoadingPriority;
    bRestoreLoadingPriority = false;
}

void UChapterDirectorSubsystem::RetireMeadowInstances(UWorld& World, ULevelStreaming& MeadowStream)
{
    RetiringMeadowChildren.Reset();
    TArray<ILevelInstanceInterface*> Instances;
    TArray<ULevel*> Levels;
    TSet<ULevelStreaming*> Visited;
    Visited.Add(&MeadowStream);
    if (ULevel* MeadowLevel = MeadowStream.GetLoadedLevel())
        Levels.Add(MeadowLevel);
    for (int32 Index = 0; Index < Levels.Num(); ++Index)
    {
        for (AActor* Actor : Levels[Index]->Actors)
        {
            if (!IsValid(Actor)) continue;
            auto* Instance = Cast<ILevelInstanceInterface>(Actor);
            ULevelStreaming* Child = Instance ? Instance->GetLevelStreaming() : nullptr;
            if (!Child || Visited.Contains(Child)) continue;
            Visited.Add(Child);
            Instances.Add(Instance);
            RetiringMeadowChildren.Add(Child);
            UE_LOG(LogTemp, Display,
                TEXT("AelorTravel id=%llu stage=meadow_child_found now=%.6f stream=%s listed=%d loaded=%d visible=%d"),
                static_cast<unsigned long long>(RiversideRetirementTravelId), FPlatformTime::Seconds(),
                *Child->GetWorldAssetPackageName(), World.GetStreamingLevels().Contains(Child),
                Child->GetLoadedLevel() != nullptr, Child->IsLevelVisible());
            if (ULevel* LoadedLevel = Child->GetLoadedLevel())
                Levels.Add(LoadedLevel);
        }
    }
#if UE_BUILD_DEVELOPMENT && PLATFORM_WINDOWS && !WITH_EDITOR
    if (FParse::Param(FCommandLine::Get(), TEXT("AelorTrackMeadowLevels")) ||
        FParse::Param(FCommandLine::Get(), TEXT("AelorHoldMeadowLevels")))
    {
        const bool bHoldLevels = FParse::Param(FCommandLine::Get(), TEXT("AelorHoldMeadowLevels"));
        MeadowLifetimeLevels.Reset();
        bMeadowLifetimeReleased = !bHoldLevels;
        for (ULevel* Level : Levels)
        {
            FRetiredMeadowLevel& Entry = MeadowLifetimeLevels.AddDefaulted_GetRef();
            Entry.Path = Level->GetPathName();
            Entry.Observed = Level;
            if (bHoldLevels)
                Entry.Held.Reset(Level);
        }
        RecordMeadowLevelLifetime(TEXT("captured"), &World);
    }
#endif
    const bool bParentOnly = FParse::Param(FCommandLine::Get(), TEXT("AelorMeadowParentOnly"));
    UE_LOG(LogTemp, Display, TEXT("AelorTravel id=%llu stage=meadow_child_retire now=%.6f streams=%d parent_only=%d"),
        static_cast<unsigned long long>(RiversideRetirementTravelId), FPlatformTime::Seconds(),
        Instances.Num(), bParentOnly);
    if (!bParentOnly)
    {
        // Request nested instances deepest-first while the owning actors still exist.
        for (int32 Index = Instances.Num() - 1; Index >= 0; --Index)
            Instances[Index]->UnloadLevelInstance();
    }
}

void UChapterDirectorSubsystem::Finish(bool bSuccess, const TCHAR* Diagnostic)
{
    auto* World = StreamWorld.Get();
    if (!World) return;
    World->GetTimerManager().ClearTimer(TransitionTimer);
    SetRiversideLookaheadMeshPolicy(false);
#if WITH_EDITOR
    SetTravelTickExemption(false);
#endif
    RestoreLoadingPriority(*World);
    const FName TransitionId = PendingId;
    const double StartTime = RequestTime;
    UE_LOG(LogTemp, Display, TEXT("Aelor: chapter %s %s"), *TransitionId.ToString(), Diagnostic);
    const bool bWasDirect = bDirectPending;
    bDirectPending = false;
    if (bSuccess)
    {
        if (auto* Previous = ActiveStream.Get())
        {
            if (ActiveId == MeadowId && TransitionId == RiversideId)
            {
                RetiringMeadowStream = Previous;
                RiversideRetirementTravelId = PendingTravelId;
                MeadowRetirementStartedAt = FPlatformTime::Seconds();
                UE_LOG(LogTemp, Display, TEXT("AelorTravel id=%llu chapter=Ch03_Riverside stage=meadow_retire now=%.6f stream=%s"),
                    static_cast<unsigned long long>(RiversideRetirementTravelId), MeadowRetirementStartedAt,
                    *Previous->GetWorldAssetPackageName());
                RetireMeadowInstances(*World, *Previous);
            }
            Previous->SetShouldBeVisible(false);
            Previous->SetShouldBeLoaded(false);
            Previous->SetIsRequestingUnloadAndRemoval(true);
        }
        bDirectActive = bWasDirect;
        ActiveStream = PendingStream;
        ActiveId = PendingId;
        ActiveArrivalAssets = MoveTemp(PendingArrivalAssets);
    }
    else
    {
        if (auto* Failed = PendingStream.Get())
        {
            if (ULevel* FailedLevel = Failed->GetLoadedLevel())
            {
                // Authored level instances register their own streams in the same world.
                // Retire them with the failed destination before registering another copy.
                for (AActor* Actor : FailedLevel->Actors)
                    if (auto* Instance = Cast<ILevelInstanceInterface>(Actor); IsValid(Actor) && Instance)
                    {
                        ULevelStreaming* ChildStream = Instance->GetLevelStreaming();
                        if (!ChildStream) continue;
                        RetiringFailedStreams.Add(ChildStream);
                        Instance->UnloadLevelInstance();
                    }
                RetiringFailedStreams.Add(Failed);
                UE_LOG(LogTemp, Display, TEXT("Aelor: failed destination retiring stream=%s streams=%d actors=%d nav=%s assets=%d"),
                    *Failed->GetWorldAssetPackageName(), RetiringFailedStreams.Num(), FailedLevel->Actors.Num(),
                    *GetNameSafe(World->GetNavigationSystem()), RequiredArrivalPaths.Num());
            }
            Failed->SetShouldBeVisible(false);
            Failed->SetShouldBeLoaded(false);
            Failed->SetIsRequestingUnloadAndRemoval(true);
        }
        if (PendingArrivalAssets) PendingArrivalAssets->CancelHandle();
    }
    RequiredArrivalPaths.Reset();
    PendingArrivalAssets.Reset();
    PendingStream.Reset();
    PendingId = NAME_None;
    if (auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController()))
    {
        if (bSuccess)
        {
            RecordTravelStage(TEXT("collision_ready"), TransitionId, PendingTravelId, TravelStartedAt);
            Controller->CompleteArrival(bWasDirect);
            if (Controller->IsPlaying())
                RecordTravelStage(TEXT("input_unlocked"), TransitionId, PendingTravelId, TravelStartedAt);
            else
            {
                TravelAwaitingInput = PendingTravelId;
                AwaitingInputStartedAt = TravelStartedAt;
            }
        }
        else
        {
            Controller->ShowArrivalFailure();
            RecordTravelStage(TEXT("failed"), TransitionId, PendingTravelId, TravelStartedAt);
        }
        if (LastFrameAt > 0.) LargestFrame = FMath::Max(LargestFrame, FPlatformTime::Seconds() - LastFrameAt);
        UE_LOG(LogTemp, Display, TEXT("AelorTravel id=%llu peak_frame_gap_ms=%.1f"),
            static_cast<unsigned long long>(PendingTravelId), LargestFrame * 1000.);
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter settled id=%s ready=%d control_ms=%.1f direct=%d"),
            *TransitionId.ToString(), bSuccess, (FPlatformTime::Seconds() - StartTime) * 1000., bWasDirect);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterSettled %s %d"), *TransitionId.ToString(), bSuccess);
    }
    PendingLookaheadAssets.Reset();
}
