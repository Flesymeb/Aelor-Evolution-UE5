#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AelorCinematics.generated.h"
class UMediaPlayer;
class UMediaTexture;
class UMediaSoundComponent;
class UMaterialInstanceDynamic;
class SWidget;

// Local, pre-generated media only. No AI service or API key ships with the game.
UCLASS()
class AELORPRESENTATION_API UAelorCinematicSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void OnWorldBeginPlay(UWorld& World) override;
    virtual void Tick(float DeltaTime) override;
    virtual bool IsTickableWhenPaused() const override { return true; }
    virtual TStatId GetStatId() const override;
    virtual void Deinitialize() override;
    void Finish(bool InvokeCompletion=true);
    UFUNCTION(BlueprintPure,Category="Aelor|Cinematics") bool IsMovieActive() const { return Player!=nullptr; }
private:
    bool Begin(FName Id,UObject* Owner,FName Completion);
    UFUNCTION() void MediaEnded();
    UFUNCTION() void MediaFailed(FString FailedUrl);
    UPROPERTY(Transient) TObjectPtr<UMediaPlayer> Player;
    UPROPERTY(Transient) TObjectPtr<UMediaTexture> Texture;
    UPROPERTY(Transient) TObjectPtr<UMediaSoundComponent> Sound;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Material;
    TWeakObjectPtr<UObject> CompletionOwner;
    FName CompletionFunction;
    TSet<FName> Seen;
    TArray<TWeakObjectPtr<AActor>> StoryDirectors;
    TSharedPtr<SWidget> Overlay;
    double BeganAt=0.;
    bool bOwnedPause=false;
    bool bStartedPlaying=false;
};
