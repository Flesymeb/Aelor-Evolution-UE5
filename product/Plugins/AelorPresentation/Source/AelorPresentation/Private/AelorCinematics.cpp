#include "AelorCinematics.h"
#include "AelorLegacyRuntime.h"
#include "AelorPresentation.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "MediaSoundComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/UnrealType.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

namespace AelorMovie
{
double Number(UObject* O,FName Name)
{
    if (!O) return 0.;
    if (FNumericProperty* P=FindFProperty<FNumericProperty>(O->GetClass(),Name))
    { const void* V=P->ContainerPtrToValuePtr<void>(O);return P->IsFloatingPoint()?P->GetFloatingPointPropertyValue(V):P->GetSignedIntPropertyValue(V); }
    if (FBoolProperty* P=FindFProperty<FBoolProperty>(O->GetClass(),Name)) return P->GetPropertyValue_InContainer(O)?1.:0.;
    return 0.;
}
class SFilm : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SFilm){} SLATE_END_ARGS()
    void Construct(const FArguments&,UAelorCinematicSubsystem* InOwner,UMaterialInterface* InMaterial)
    {
        Owner=InOwner;Brush.SetResourceObject(InMaterial);Brush.ImageSize=FVector2D(1280,720);
        ChildSlot[SNew(SBorder).Padding(0).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor::Black)
          [SNew(SOverlay)
            +SOverlay::Slot()[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SBox).WidthOverride(1280).HeightOverride(720)[SNew(SImage).Image(&Brush)]]]
            +SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(28)[SNew(STextBlock).Text(FText::FromString(TEXT("[E] Skip"))).ColorAndOpacity(FLinearColor(.9f,.86f,.75f))]
          ]];
    }
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& Event) override
    {
        if (Event.GetKey()==EKeys::E || Event.GetKey()==EKeys::Escape)
        { if (Owner.IsValid()) Owner->Finish();return FReply::Handled(); }
        return FReply::Handled();
    }
private:
    FSlateBrush Brush;
    TWeakObjectPtr<UAelorCinematicSubsystem> Owner;
};
}
bool UAelorCinematicSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    const UWorld* W=Cast<UWorld>(Outer);return IsAelorLegacyRuntimeEnabled() && !IsRunningCommandlet() && W && (W->WorldType==EWorldType::Game || W->WorldType==EWorldType::PIE);
}
TStatId UAelorCinematicSubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UAelorCinematicSubsystem,STATGROUP_Tickables); }
void UAelorCinematicSubsystem::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    for (TActorIterator<AActor> It(&World);It;++It)
        if (It->ActorHasTag(TEXT("CH03StoryDirector")) || It->ActorHasTag(TEXT("CH01HomeDirector"))) StoryDirectors.Add(*It);
}
bool UAelorCinematicSubsystem::Begin(FName Id,UObject* Owner,FName Completion)
{
    if (Seen.Contains(Id) || Player || !Owner || !Owner->FindFunction(Completion)) return false;
    const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()/TEXT("Movies/Reference")/(Id.ToString()+TEXT(".mp4")));
    if (!IFileManager::Get().FileExists(*File)) return false;
    UMaterialInterface* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Aelor/UI/Reference/M_CinematicVideo.M_CinematicVideo"));
    UGameViewportClient* V=GetWorld()->GetGameViewport();if (!Base || !V) return false;
    Player=NewObject<UMediaPlayer>(this);Player->PlayOnOpen=true;
    Player->OnEndReached.AddDynamic(this,&UAelorCinematicSubsystem::MediaEnded);
    Player->OnMediaOpenFailed.AddDynamic(this,&UAelorCinematicSubsystem::MediaFailed);
    Texture=NewObject<UMediaTexture>(this);Texture->NewStyleOutput=true;Texture->SetMediaPlayer(Player);Texture->UpdateResource();
    Material=UMaterialInstanceDynamic::Create(Base,this);Material->SetTextureParameterValue(TEXT("Video"),Texture);
    Sound=NewObject<UMediaSoundComponent>(GetWorld());Sound->bIsUISound=true;
    Sound->PrimaryComponentTick.bTickEvenWhenPaused=true;Sound->SetMediaPlayer(Player);Sound->RegisterComponentWithWorld(GetWorld());Sound->Start();
    CompletionOwner=Owner;CompletionFunction=Completion;BeganAt=FPlatformTime::Seconds();bStartedPlaying=false;
    Overlay=SNew(AelorMovie::SFilm,this,Material);V->AddViewportWidgetContent(Overlay.ToSharedRef(),30000);
    bOwnedPause=!UGameplayStatics::IsGamePaused(this) && UGameplayStatics::SetGamePaused(this,true);
    FSlateApplication::Get().SetKeyboardFocus(Overlay,EFocusCause::SetDirectly);
    Seen.Add(Id);
    if (auto* Presentation=GetWorld()->GetSubsystem<UAelorWorldPresentation>()) Presentation->DuckMusic(true);
    if (!Player->OpenFile(File)) {Finish();return false;}
    UE_LOG(LogTemp,Display,TEXT("Aelor movie started: %s"),*Id.ToString());return true;
}
void UAelorCinematicSubsystem::Tick(float)
{
    if (Player)
    {
        bStartedPlaying|=Player->IsPlaying();
        const double Elapsed=FPlatformTime::Seconds()-BeganAt;
        if ((!bStartedPlaying && Elapsed>10.) || Elapsed>25.) Finish();
        return;
    }
    const UAelorWorldPresentation* Presentation=GetWorld()->GetSubsystem<UAelorWorldPresentation>();
    if (!Presentation || !Presentation->IsSceneReady() || UGameplayStatics::IsGamePaused(this)) return;
    UObject* Mode=GetWorld()->GetAuthGameMode();
    if (AelorMovie::Number(Mode,TEXT("PassageStage"))==1 && Begin(TEXT("network"),Mode,TEXT("FinishLampNetwork"))) return;
    struct FTrigger {const TCHAR* Field;const TCHAR* File;const TCHAR* Finish;};
    const FTrigger Triggers[]={
        {TEXT("OpeningActive"),TEXT("intro"),TEXT("FinishVillageOpening")},
        {TEXT("HandoffActive62"),TEXT("handoff"),TEXT("FinishLampHandoff62")},
        {TEXT("MeadowIntroRemaining"),TEXT("meadow"),TEXT("FinishMeadowIntro")},
        {TEXT("RiverIntroRemaining"),TEXT("river"),TEXT("FinishRiverView")}
    };
    for (const FTrigger& T:Triggers) if (AelorMovie::Number(Mode,T.Field)>0. && Begin(T.File,Mode,T.Finish)) return;
    for (const auto& Weak:StoryDirectors)
    {
        AActor* Director=Weak.Get();if (!Director) continue;
        const int32 Stage=int32(AelorMovie::Number(Director,TEXT("StoryStage")));
        if (Stage==1 && Begin(TEXT("rescue"),Director,TEXT("FinishRescue"))) return;
        if (Stage==3 && Begin(TEXT("homecoming"),Director,TEXT("FinishHome"))) return;
    }
}
void UAelorCinematicSubsystem::MediaEnded() { Finish(); }
void UAelorCinematicSubsystem::MediaFailed(FString) { UE_LOG(LogTemp,Warning,TEXT("Aelor movie unavailable; restoring ordinary gameplay"));Finish(); }
void UAelorCinematicSubsystem::Finish(bool InvokeCompletion)
{
    if (!Player) return;
    UObject* Owner=CompletionOwner.Get();const FName Completion=CompletionFunction;CompletionOwner.Reset();CompletionFunction=NAME_None;
    Player->OnEndReached.RemoveAll(this);Player->OnMediaOpenFailed.RemoveAll(this);Player->Close();
    if (Sound) {Sound->Stop();Sound->DestroyComponent();Sound=nullptr;}
    if (Overlay && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Overlay.ToSharedRef());
    Overlay.Reset();Player=nullptr;Texture=nullptr;Material=nullptr;
    if (auto* Presentation=GetWorld()->GetSubsystem<UAelorWorldPresentation>()) Presentation->DuckMusic(false);
    if (bOwnedPause) UGameplayStatics::SetGamePaused(this,false);bOwnedPause=false;
    if (InvokeCompletion && IsValid(Owner)) if (UFunction* Function=Owner->FindFunction(Completion)) Owner->ProcessEvent(Function,nullptr);
    if (InvokeCompletion && FSlateApplication::IsInitialized()) FSlateApplication::Get().SetAllUserFocusToGameViewport();
}
void UAelorCinematicSubsystem::Deinitialize() {Finish(false);Seen.Reset();Super::Deinitialize();}
