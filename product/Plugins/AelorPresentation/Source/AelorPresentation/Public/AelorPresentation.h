#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Subsystems/WorldSubsystem.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Engine/GameInstance.h"
#include "GameFramework/GameModeBase.h"
#include "AelorPresentation.generated.h"

class UWidgetComponent;
class UAudioComponent;
class SProgressBar;
class STextBlock;

UCLASS()
class AELORPRESENTATION_API AAelorEditorFrontendMode : public AGameModeBase
{
    GENERATED_BODY()
};

UCLASS()
class AELORPRESENTATION_API UAelorGameInstanceBase : public UGameInstance
{
    GENERATED_BODY()
public:
    UAelorGameInstanceBase();
    virtual AGameModeBase* CreateGameModeForURL(FURL InURL, UWorld* InWorld) override;
    UPROPERTY(EditDefaultsOnly, Category="Aelor|Loading") TSoftClassPtr<AGameModeBase> DeferredFrontendMode;
};

UCLASS()
class AELORPRESENTATION_API UAelorEnemyHealthWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetEnemy(AActor* InEnemy);
    void UpdateHealth(float Delta);
    UFUNCTION(BlueprintPure, Category="Aelor|Feedback") FVector2D GetHealthFractions() const { return FVector2D(Red, White); }
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
private:
    TWeakObjectPtr<AActor> Enemy;
    float Red = 1.f;
    float White = 1.f;
    float Hold = 0.f;
    bool bInitialized = false;
    TSharedPtr<SProgressBar> RedBar;
    TSharedPtr<SProgressBar> WhiteBar;
};

UCLASS()
class AELORPRESENTATION_API UAelorWorldPresentation : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Tick(float DeltaTime) override;
    virtual bool IsTickableWhenPaused() const override { return true; }
    virtual TStatId GetStatId() const override;
    virtual void Deinitialize() override;
    UFUNCTION(BlueprintPure, Category="Aelor|Loading") bool IsSceneReady() const { return bReady; }
    UFUNCTION(BlueprintPure, Category="Aelor|Audio") bool IsMusicPlaying() const;
    void DuckMusic(bool Duck);
    FString LoadingLabel() const;
    TArray<TWeakObjectPtr<AActor>> GetPortals() const { return Portals; }
    UFUNCTION(BlueprintPure, Category="Aelor|Travel") bool IsPortalReady() const;
    UFUNCTION(BlueprintPure, Category="Aelor|Loading") bool HasPresentationOverlays() const;
private:
    void EnsureOverlays();
    void RegisterActor(AActor* Actor);
    void UpdateEnemies(float DeltaTime);
    void CreatePortalSignal(AActor* Anchor);
    void UpdateMusic(float DeltaTime);
    TArray<TWeakObjectPtr<AActor>> Enemies;
    TArray<TWeakObjectPtr<AActor>> Portals;
    TMap<TWeakObjectPtr<AActor>, TWeakObjectPtr<UAelorEnemyHealthWidget>> HealthWidgets;
    TMap<TWeakObjectPtr<AActor>, TWeakObjectPtr<UWidgetComponent>> HealthComponents;
    TSharedPtr<SWidget> LoadingOverlay;
    TSharedPtr<SWidget> PortalOverlay;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> Music;
    FDelegateHandle SpawnHandle;
    double Started = 0.;
    double StableSince = 0.;
    double LastTick = 0.;
    double LastEnemyUpdate = 0.;
    double LastGrassUpdate = 0.;
    double GrassStableSince = 0.;
    int32 LastPending = -1;
    int32 PendingTextures = 0;
    int32 PendingAssets = 0;
    int32 PendingGrass = 0;
    double RenderingStarted = 0.;
    double CameraStableSince = 0.;
    FVector LastCameraLocation = FVector::ZeroVector;
    int32 ReadyFrames = 0;
    bool bRenderingWarmup = false;
    bool bGrassPriorityOwned = false;
    bool bReady = false;
    bool bHomePortalsHidden = false;
    bool bWasPaused = false;
    bool bPausedForLoading = false;
    bool bMusicLoadFailed = false;
};

UCLASS()
class AELORPRESENTATION_API UAelorPresentationLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintPure, Category="Aelor|Feedback") static FVector2D GetEnemyHealthFractions(AActor* Enemy);
    UFUNCTION(BlueprintCallable, Category="Aelor|Combat") static void PrepareEnemyAttack(AActor* Enemy);
};
