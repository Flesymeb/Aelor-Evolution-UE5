#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ChapterDirectorSubsystem.generated.h"

class ULevelStreamingDynamic;
class APlayerStart;
class AAelorOpeningController;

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
    bool StreamToChapter(UObject* Context, FName ChapterId);
    bool BootDirect(AAelorOpeningController& Controller);
    FName GetActiveChapterId() const { return ActiveId; }
    bool IsPending() const { return !PendingId.IsNone(); }

private:
    void PollTransition();
    void Finish(bool bSuccess, const TCHAR* Diagnostic);
    void ResetForWorld(UWorld* World);
    APlayerStart* FindStart(ULevel* Level, FName Tag) const;

    UPROPERTY() TMap<FName, FHoHChapterEntry> Chapters;
    TWeakObjectPtr<UWorld> StreamWorld;
    TWeakObjectPtr<ULevelStreamingDynamic> ActiveStream;
    TWeakObjectPtr<ULevelStreamingDynamic> PendingStream;
    FTimerHandle TransitionTimer;
    FName ActiveId;
    FName PendingId;
    double RequestTime = 0.;
    double Deadline = 0.;
    double PrepareDeadline = 0;
    bool bReportedLoaded = false;
    bool bDirectActive = false;
    bool bDirectPending = false;
};
