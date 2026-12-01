#include "AelorPresentation.h"
#include "AelorLegacyRuntime.h"
#include "AelorActions.h"
#include "Modules/ModuleManager.h"
#include "MoviePlayer.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "WorldPartition/WorldPartitionSubsystem.h"
#include "Engine/SkeletalMesh.h"
#include "LandscapeSubsystem.h"
#include "LandscapeProxy.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "GameFramework/WorldSettings.h"
#include "EngineUtils.h"
#include "Components/WidgetComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/AudioComponent.h"
#include "Animation/AnimSequence.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "UObject/UnrealType.h"
#include "ContentStreaming.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "Rendering/DrawElements.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "ShaderCompiler.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogAelorPresentation, Log, All);

UAelorGameInstanceBase::UAelorGameInstanceBase()
{
    DeferredFrontendMode=FSoftObjectPath(TEXT("/Game/CommonUI/Foundation/Blueprint/BP_FrontEndGameMode.BP_FrontEndGameMode_C"));
}
AGameModeBase* UAelorGameInstanceBase::CreateGameModeForURL(FURL URL,UWorld* World)
{
    // The editor can open the title map without recursively loading gameplay
    // characters. Actual play still uses the unchanged CommonUI game mode.
    if (World && World->GetMapName().Contains(TEXT("L_Frontend")))
        if (UClass* Mode=DeferredFrontendMode.LoadSynchronous()) World->GetWorldSettings()->DefaultGameMode=Mode;
    return Super::CreateGameModeForURL(URL,World);
}

namespace Aelor
{
double Number(const UObject* Object, const TCHAR* Name, double Fallback = 0.)
{
    if (!IsValid(Object)) return Fallback;
    if (const FNumericProperty* P = FindFProperty<FNumericProperty>(Object->GetClass(), Name))
    {
        const void* Value = P->ContainerPtrToValuePtr<void>(Object);
        return P->IsFloatingPoint() ? P->GetFloatingPointPropertyValue(Value) : P->GetSignedIntPropertyValue(Value);
    }
    return Fallback;
}
bool Flag(const UObject* Object, const TCHAR* Name)
{
    const FBoolProperty* P = IsValid(Object) ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr;
    return P && P->GetPropertyValue_InContainer(Object);
}
bool ContainsId(const UObject* Object, int32 Id)
{
    const FArrayProperty* P = IsValid(Object) ? FindFProperty<FArrayProperty>(Object->GetClass(), TEXT("RouteSavedDefeated")) : nullptr;
    if (!P) return false;
    const FIntProperty* Inner = CastField<FIntProperty>(P->Inner);
    if (!Inner) return false;
    FScriptArrayHelper Array(P, P->ContainerPtrToValuePtr<void>(Object));
    for (int32 I = 0; I < Array.Num(); ++I) if (Inner->GetPropertyValue(Array.GetRawPtr(I)) == Id) return true;
    return false;
}
TSharedRef<SWidget> LoadingWidget(TAttribute<FText> Label)
{
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(.012f,.017f,.023f,1.f))
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        [ SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(12)
            [SNew(STextBlock).Text(FText::FromString(TEXT("AELOR'S ADVENTURE"))).Font(FCoreStyle::GetDefaultFontStyle("Bold",28)).ColorAndOpacity(FLinearColor(.91f,.79f,.52f))]
            +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(18)
            [SNew(SThrobber).NumPieces(5)]
            +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(12)
            [SNew(STextBlock).Text(Label).Font(FCoreStyle::GetDefaultFontStyle("Regular",18)).ColorAndOpacity(FLinearColor(.85f,.85f,.82f))]
        ];
}

class SPortalGuidance : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SPortalGuidance) {} SLATE_END_ARGS()
    void Construct(const FArguments&, UAelorWorldPresentation* InOwner) { Owner = InOwner; SetVisibility(EVisibility::HitTestInvisible); }
    virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Draw,int32 Layer,const FWidgetStyle& Style,bool Enabled) const override
    {
        UAelorWorldPresentation* P = Owner.Get();
        if (!P || !P->IsSceneReady()) return Layer;
        if (Aelor::ContainsId(P->GetWorld()->GetAuthGameMode(),202)) return Layer;
        UWorld* W = P->GetWorld();
        APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
        if (!PC || !PC->GetPawn()) return Layer;
        if (UGameplayStatics::IsGamePaused(W) || Aelor::Flag(W->GetAuthGameMode(),TEXT("MenuOpen")) || Aelor::Flag(W->GetAuthGameMode(),TEXT("DialogueOpen"))) return Layer;
        const bool Ready = P->IsPortalReady();
        for (const auto& Weak : P->GetPortals())
        {
            AActor* Anchor=Weak.Get(); if (!Anchor) continue;
            const float Distance = FVector::Dist(PC->GetPawn()->GetActorLocation(),Anchor->GetActorLocation());
            if (!Ready && Distance>2400.f) continue;
            FVector2D Point;
            const bool Visible = PC->ProjectWorldLocationToScreen(Anchor->GetActorLocation()+FVector(0,0,270),Point,true);
            FVector2D Size=Geometry.GetLocalSize();
            int32 VX=0,VY=0; PC->GetViewportSize(VX,VY);
            if (VX>0 && VY>0) Point*=FVector2D(Size.X/VX,Size.Y/VY);
            if (!Visible)
            {
                const FRotator View=PC->PlayerCameraManager?PC->PlayerCameraManager->GetCameraRotation():PC->GetControlRotation();
                const FVector Origin=PC->PlayerCameraManager?PC->PlayerCameraManager->GetCameraLocation():PC->GetPawn()->GetActorLocation();
                const FVector Direction=(Anchor->GetActorLocation()-Origin).GetSafeNormal();
                FVector2D Bearing(FVector::DotProduct(FRotationMatrix(View).GetUnitAxis(EAxis::Y),Direction),-FVector::DotProduct(FRotationMatrix(View).GetUnitAxis(EAxis::Z),Direction));
                if (!Bearing.Normalize()) Bearing=FVector2D(0,1);
                const double Extent=FMath::Min((Size.X*.5-150.)/FMath::Max(FMath::Abs(Bearing.X),.001),(Size.Y*.5-100.)/FMath::Max(FMath::Abs(Bearing.Y),.001));
                Point=Size*.5+Bearing*FMath::Max(0.,Extent);
            }
            Point.X=FMath::Clamp(Point.X,150.,FMath::Max(151.,Size.X-150.));
            Point.Y=FMath::Clamp(Point.Y,74.,FMath::Max(75.,Size.Y-390.));
            if (Point.X<330. || Point.X>Size.X-440.) Point.Y=FMath::Max(Point.Y,330.);
            const FLinearColor Color=Ready?FLinearColor(.15f,.85f,1.f):FLinearColor(.8f,.7f,.48f);
            TArray<FVector2D> Diamond={Point+FVector2D(0,-12),Point+FVector2D(10,0),Point+FVector2D(0,12),Point+FVector2D(-10,0),Point+FVector2D(0,-12)};
            FSlateDrawElement::MakeLines(Draw,Layer+1,Geometry.ToPaintGeometry(),Diamond,ESlateDrawEffect::None,Color,true,2.f);
            FString Name=W->GetMapName().Contains(TEXT("Chapter01"))?TEXT("MEADOW GATE"):TEXT("RIVER GATE");
            const float InteractDistance=W->GetMapName().Contains(TEXT("Chapter01"))?300.f:400.f;
            FString Caption=FString::Printf(TEXT("%s  %dm%s"),*Name,FMath::RoundToInt(Distance/100.f),Ready?(Distance<InteractDistance?TEXT("  [E] Travel"):TEXT("  >")):TEXT("  (sealed)"));
            FSlateDrawElement::MakeText(Draw,Layer+2,Geometry.ToPaintGeometry(FVector2D(360,30),FSlateLayoutTransform(Point+FVector2D(-125,18))),Caption,FCoreStyle::GetDefaultFontStyle("Bold",16),ESlateDrawEffect::None,Color);
        }
        return Layer+2;
    }
private:TWeakObjectPtr<UAelorWorldPresentation> Owner;
};
}

void UAelorEnemyHealthWidget::SetEnemy(AActor* InEnemy) { Enemy=InEnemy; bInitialized=false; UpdateHealth(0); }
void UAelorEnemyHealthWidget::UpdateHealth(float Delta)
{
    AActor* A=Enemy.Get(); if (!A) return;
    const float Maximum=FMath::Max(1.,Aelor::Number(A,TEXT("InitialHP"),Aelor::Number(A,TEXT("Max HP"),100.)));
    const float Next=FMath::Clamp(float(Aelor::Number(A,TEXT("Current HP"),Maximum))/Maximum,0.f,1.f);
    if (!bInitialized) { Red=White=Next; bInitialized=true; }
    if (Next<Red-.0001f) Hold=.3f;
    if (Next>Red) White=Next;
    Red=Next;
    Hold=FMath::Max(0.f,Hold-Delta);
    if (Hold<=0.f) White=FMath::FInterpConstantTo(White,Red,Delta,.55f);
    White=FMath::Max(White,Red);
    if (RedBar) RedBar->SetPercent(TOptional<float>(Red));
    if (WhiteBar) WhiteBar->SetPercent(TOptional<float>(White));
}
TSharedRef<SWidget> UAelorEnemyHealthWidget::RebuildWidget()
{
    static const FProgressBarStyle BarStyle=[](){FProgressBarStyle S;S.SetBackgroundImage(FSlateNoResource());S.SetFillImage(*FCoreStyle::Get().GetBrush("WhiteBrush"));return S;}();
    return SNew(SBox).WidthOverride(180).HeightOverride(16)
        [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.03f,.025f,.025f,.94f)).Padding(2)
            [SNew(SOverlay)
                +SOverlay::Slot()[SAssignNew(WhiteBar,SProgressBar).Style(&BarStyle).Percent(TOptional<float>(White)).FillColorAndOpacity(FLinearColor(.95f,.95f,.91f)).BorderPadding(FVector2D::ZeroVector)]
                +SOverlay::Slot()[SAssignNew(RedBar,SProgressBar).Style(&BarStyle).Percent(TOptional<float>(Red)).FillColorAndOpacity(FLinearColor(.75f,.035f,.025f)).BorderPadding(FVector2D::ZeroVector)]
            ]
        ];
}
void UAelorEnemyHealthWidget::ReleaseSlateResources(bool bChildren) { Super::ReleaseSlateResources(bChildren); RedBar.Reset(); WhiteBar.Reset(); }

bool UAelorWorldPresentation::ShouldCreateSubsystem(UObject* Outer) const
{
    UWorld* W=Cast<UWorld>(Outer);
    return IsAelorLegacyRuntimeEnabled() && !IsRunningCommandlet() && W && (W->WorldType==EWorldType::Game || W->WorldType==EWorldType::PIE);
}
TStatId UAelorWorldPresentation::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UAelorWorldPresentation,STATGROUP_Tickables); }
void UAelorWorldPresentation::OnWorldBeginPlay(UWorld& W)
{
    Super::OnWorldBeginPlay(W);
    Started=LastTick=StableSince=FPlatformTime::Seconds();
    bWasPaused=UGameplayStatics::IsGamePaused(&W);
    EnsureOverlays();
    SpawnHandle=W.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this,&UAelorWorldPresentation::RegisterActor));
    for (TActorIterator<AActor> It(&W);It;++It) RegisterActor(*It);
    UpdateMusic(0.f);
}
void UAelorWorldPresentation::EnsureOverlays()
{
    UGameViewportClient* V=GetWorld()?GetWorld()->GetGameViewport():nullptr;
    if (!V || !V->GetGameViewportWidget().IsValid() || !V->GetGameLayerManager().IsValid()) return;
    if (!bReady)
    {
        if (!LoadingOverlay) LoadingOverlay=Aelor::LoadingWidget(TAttribute<FText>::CreateLambda([Weak=TWeakObjectPtr<UAelorWorldPresentation>(this)](){return FText::FromString(Weak.IsValid()?Weak->LoadingLabel():TEXT("Preparing scene..."));}));
        if (!LoadingOverlay->GetParentWidget().IsValid()) V->AddGameLayerWidget(LoadingOverlay.ToSharedRef(),19992);
    }
    if (!PortalOverlay) PortalOverlay=SNew(Aelor::SPortalGuidance,this);
    // The existing menu/HUD rebuild calls RemoveAllWidgets during travel.
    // A retained Slate pointer can survive that removal; reattach it as needed.
    if (!PortalOverlay->GetParentWidget().IsValid()) V->AddGameLayerWidget(PortalOverlay.ToSharedRef(),19991);
}
bool UAelorWorldPresentation::HasPresentationOverlays() const { return PortalOverlay && PortalOverlay->GetParentWidget().IsValid(); }
FString UAelorWorldPresentation::LoadingLabel() const
{
    if (PendingAssets>0 || PendingGrass>0) return TEXT("Preparing the scene...");
    if (PendingTextures>0) return TEXT("Preparing the view...");
    return TEXT("Entering the lamp road...");
}
void UAelorWorldPresentation::RegisterActor(AActor* A)
{
    if (!IsValid(A)) return;
    if (A->GetClass()->GetName().Contains(TEXT("EnemyHealthBarPresenter20261102"))) A->SetActorTickEnabled(false);
    if (A->ActorHasTag(TEXT("CH01Combatant"))) Enemies.AddUnique(A);
    if (A->ActorHasTag(TEXT("CH01ChapterPortal")) || A->ActorHasTag(TEXT("CH02LightPillar")))
    { if (!Portals.Contains(A)) {Portals.Add(A); CreatePortalSignal(A);} }
}
void UAelorWorldPresentation::CreatePortalSignal(AActor* Anchor)
{
    AActor* Signal=GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),Anchor->GetActorLocation(),FRotator::ZeroRotator);
    if (!Signal) return;
    UInstancedStaticMeshComponent* Ring=NewObject<UInstancedStaticMeshComponent>(Signal);
    Signal->SetRootComponent(Ring);Signal->AddInstanceComponent(Ring);
    Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);Ring->SetCastShadow(false);
    Ring->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
    if (UMaterialInterface* Mat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Aelor/Chapters/CH02/Portal/M_LampNetwork46.M_LampNetwork46"))) Ring->SetMaterial(0,Mat);
    Ring->RegisterComponent();
    Signal->SetActorLocation(Anchor->GetActorLocation());
    for (int32 I=0;I<28;++I)
    {
        const float A=2.f*PI*I/28.f,B=2.f*PI*(I+1)/28.f;
        FVector P(0,FMath::Cos(A)*120.f,150.f+FMath::Sin(A)*150.f);
        FVector Q(0,FMath::Cos(B)*120.f,150.f+FMath::Sin(B)*150.f);
        Ring->AddInstance(FTransform(FRotationMatrix::MakeFromZ(Q-P).ToQuat(),(P+Q)*.5,FVector(.10f,.10f,(Q-P).Size()/100.f)));
    }
    Ring->AddInstance(FTransform(FQuat::Identity,FVector(0,0,1500),FVector(.20f,.20f,30.f)));
    Signal->Tags.Add(TEXT("AelorPortalSignal20261105"));
}
bool UAelorWorldPresentation::IsPortalReady() const
{
    const AGameModeBase* M=GetWorld()?GetWorld()->GetAuthGameMode():nullptr;
    if (!M) return false;
    if (GetWorld()->GetMapName().Contains(TEXT("Chapter02"))) return (int32(Aelor::Number(M,TEXT("MeadowSavedLit")))&99)==99;
    if (!Aelor::Flag(M,TEXT("RescueAccepted")) || !Aelor::Flag(M,TEXT("RoadGuardDefeated")) || !Aelor::Flag(M,TEXT("SwordAcquired")) || !Aelor::Flag(M,TEXT("BowAcquired"))) return false;
    if (!Aelor::Flag(M,TEXT("OutpostSavedDefeated02"))) return false;
    for (int32 I:{1,5,20}) if (!Aelor::ContainsId(M,I)) return false;
    return true;
}
void UAelorWorldPresentation::UpdateEnemies(float Delta)
{
    APlayerController* PC=GetWorld()->GetFirstPlayerController();
    if (!PC || !PC->GetPawn()) return;
    for (auto& Weak:Enemies)
    {
        AActor* A=Weak.Get();if (!A) continue;
        USkeletalMeshComponent* Mesh=A->FindComponentByClass<USkeletalMeshComponent>();
        if (!Mesh || !Mesh->GetSkeletalMeshAsset()) continue;
        const float Distance=FVector::Dist(A->GetActorLocation(),PC->GetPawn()->GetActorLocation());
        const int32 DesiredLOD=FMath::Min(Distance>10000.f?3:(Distance>4000.f?2:1),Mesh->GetSkeletalMeshAsset()->GetLODNum());
        if (Mesh->GetForcedLOD()!=DesiredLOD) Mesh->SetForcedLOD(DesiredLOD);
        if (!FMath::IsNearlyEqual(Mesh->BoundsScale,1.3f)) Mesh->SetBoundsScale(1.3f);
        Mesh->bComponentUseFixedSkelBounds=false;Mesh->bUseAttachParentBound=false;
        Mesh->VisibilityBasedAnimTickOption=Distance<4500.f?EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones:EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
        TArray<USceneComponent*> Children;Mesh->GetChildrenComponents(true,Children);
        for (USceneComponent* Child:Children) if (USkeletalMeshComponent* Follower=Cast<USkeletalMeshComponent>(Child))
        {
            const int32 FollowerLOD=Follower->GetSkeletalMeshAsset()?FMath::Min(DesiredLOD,Follower->GetSkeletalMeshAsset()->GetLODNum()):1;
            if (Follower->GetForcedLOD()!=FollowerLOD) Follower->SetForcedLOD(FollowerLOD);
            if (!FMath::IsNearlyEqual(Follower->BoundsScale,1.3f)) Follower->SetBoundsScale(1.3f);
        }
        UWidgetComponent* Comp=HealthComponents.FindRef(A).Get();
        UAelorEnemyHealthWidget* Widget=HealthWidgets.FindRef(A).Get();
        if (!Widget)
        {
            Comp=A->FindComponentByClass<UWidgetComponent>();
            if (!Comp) {Comp=NewObject<UWidgetComponent>(A);A->AddInstanceComponent(Comp);Comp->SetupAttachment(A->GetRootComponent());Comp->RegisterComponent();}
            Widget=CreateWidget<UAelorEnemyHealthWidget>(PC,UAelorEnemyHealthWidget::StaticClass());
            Widget->SetEnemy(A);Comp->SetWidgetSpace(EWidgetSpace::Screen);Comp->SetDrawSize(FVector2D(184,20));
            Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);Comp->SetWidget(Widget);
            HealthComponents.Add(A,Comp);HealthWidgets.Add(A,Widget);
        }
        Widget->UpdateHealth(Delta);
        // Animation culling bounds include weapons and grow during a swing.
        // The authored body bounds give a stable head height for the bar.
        const FBoxSphereBounds Body=Mesh->GetSkeletalMeshAsset()->GetBounds();
        FVector Head=Mesh->GetComponentTransform().TransformPosition(Body.Origin+FVector(0,0,Body.BoxExtent.Z));
        for (FName Socket:{FName(TEXT("head")),FName(TEXT("CENTAUR_-Head")),FName(TEXT("MOUNTAIN_DRAGON_-Head"))})
            if (Mesh->DoesSocketExist(Socket)) {Head=Mesh->GetSocketLocation(Socket);break;}
        // A visual can fly above, or move relative to, its collision root.
        // World-space anchoring follows it without a ground-character height cap.
        Head.Z=FMath::Max(Head.Z,Mesh->GetComponentTransform().TransformPosition(Body.Origin+FVector(0,0,Body.BoxExtent.Z)).Z);
        Comp->SetWorldLocation(Head+FVector(0,0,28.f));
        const float BarScale=FMath::Clamp(1600.f/FMath::Max(Distance,1.f),.45f,1.f);
        Widget->SetRenderScale(FVector2D(BarScale,BarScale));
        const bool Show=!A->IsHidden() && Aelor::Number(A,TEXT("Current HP"))>0. && Distance<3500.f;
        Comp->SetHiddenInGame(!Show);Comp->SetVisibility(Show);
    }
}
void UAelorWorldPresentation::UpdateMusic(float Delta)
{
    const FString Map=GetWorld()->GetMapName();
    if (!Map.Contains(TEXT("Chapter"))) return;
    if (!Music && !bMusicLoadFailed)
    {
        USoundBase* Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/CommonUI/Audio/Sound_MainMenuMusic.Sound_MainMenuMusic"));
        if (!Sound) { bMusicLoadFailed=true; UE_LOG(LogAelorPresentation,Warning,TEXT("Chapter music asset unavailable; inspect Cook inclusion and audio settings.")); return; }
        Music=UGameplayStatics::CreateSound2D(this,Sound,.35f,1.f,0.f,nullptr,false,false);
        if (!Music) return;
        Music->SoundClassOverride=LoadObject<USoundClass>(nullptr,TEXT("/Game/CommonUI/Settings/Sound/Music.Music"));
        Music->FadeIn(2.f,.35f);
    }
    else if (Music && !Music->IsPlaying() && !UGameplayStatics::IsGamePaused(this)) Music->FadeIn(1.f,.35f);
}
bool UAelorWorldPresentation::IsMusicPlaying() const { return Music && Music->IsPlaying(); }
void UAelorWorldPresentation::DuckMusic(bool Duck) { if (Music) Music->AdjustVolume(.3f,Duck?.06f:.35f); }
void UAelorWorldPresentation::Tick(float Delta)
{
    EnsureOverlays();
    if (!bHomePortalsHidden && Aelor::ContainsId(GetWorld()->GetAuthGameMode(),202))
    {
        bHomePortalsHidden=true;
        for (TActorIterator<AActor> It(GetWorld());It;++It)
            if (It->ActorHasTag(TEXT("AelorPortalSignal20261105"))) It->SetActorHiddenInGame(true);
    }
    const double Now=FPlatformTime::Seconds();
    const float RealDelta=FMath::Min(float(Now-LastTick),.2f); LastTick=Now;
    if (!bReady)
    {
        if (!bRenderingWarmup && !bWasPaused && !UGameplayStatics::IsGamePaused(this)) bPausedForLoading=UGameplayStatics::SetGamePaused(this,true);
        PendingTextures=IStreamingManager::Get().GetNumWantingResources();PendingAssets=0;
        if (const UAelorActionSubsystem* Actions=GetWorld()->GetSubsystem<UAelorActionSubsystem>())
            if (!Actions->IsActionDataReady()) ++PendingAssets;
        if (UWorldPartitionSubsystem* Partition=GetWorld()->GetSubsystem<UWorldPartitionSubsystem>())
            if (!Partition->IsAllStreamingCompleted()) ++PendingAssets;
#if WITH_EDITOR
        PendingAssets+=FAssetCompilingManager::Get().GetNumRemainingAssets();
        if (GShaderCompilingManager) PendingAssets+=GShaderCompilingManager->GetNumRemainingJobs();
#endif
        if (PendingTextures!=LastPending) {LastPending=PendingTextures;StableSince=Now;}
        // World pause holds combat and story timers. Explicitly drive grass
        // preparation so it can finish under the cover instead of popping in
        // as soon as the world is unpaused.
        bool HasLandscape=false;PendingGrass=0;
        ULandscapeSubsystem* Landscape=GetWorld()->GetSubsystem<ULandscapeSubsystem>();
        // Request grass preparation once for the arrival view. Reissuing the
        // same regeneration request at 20 Hz adds work to the loading path.
        if (Landscape && LastGrassUpdate==0.)
        {
            if (!Landscape->IsGrassCreationPrioritized()) {Landscape->PrioritizeGrassCreation(true);bGrassPriorityOwned=true;}
            TArray<FVector> Views;
            if (APlayerController* PC=GetWorld()->GetFirstPlayerController())
            {
                if (PC->GetPawn()) Views.Add(PC->GetPawn()->GetActorLocation());
                if (PC->PlayerCameraManager) Views.Add(PC->PlayerCameraManager->GetCameraLocation());
            }
            if (!Views.IsEmpty()) Landscape->RegenerateGrass(false,false,TOptional<TArrayView<FVector>>(MakeArrayView(Views)));
            LastGrassUpdate=Now;
        }
        for (TActorIterator<ALandscapeProxy> It(GetWorld());It;++It)
        {
            HasLandscape=true;PendingGrass+=It->AsyncFoliageTasks.Num();
            for (const auto& Foliage:It->FoliageComponents) if (Foliage && Foliage->IsAsyncBuilding()) ++PendingGrass;
        }
        if (PendingGrass>0) GrassStableSince=0.;
        else if (GrassStableSince<=0.) GrassStableSince=Now;
        const bool GrassReady=!HasLandscape || (Now-Started>1.2 && Now-GrassStableSince>.45);
        const bool TexturesReady=PendingTextures==0 || (Now-Started>3. && Now-StableSince>1.2);
        if (Now-Started>.9 && PendingAssets==0 && TexturesReady && GrassReady)
        {
            // Give the restored pawn's spring arm and camera a few normal ticks
            // behind the cover before exposing the first playable frame.
            if (!bRenderingWarmup)
            {
                bRenderingWarmup=true;RenderingStarted=Now;CameraStableSince=Now;
                if (APlayerController* PC=GetWorld()->GetFirstPlayerController()) if (PC->PlayerCameraManager) LastCameraLocation=PC->PlayerCameraManager->GetCameraLocation();
                if (bPausedForLoading && !bWasPaused && !Aelor::Flag(GetWorld()->GetAuthGameMode(),TEXT("MenuOpen"))) UGameplayStatics::SetGamePaused(this,false);
                return;
            }
            ++ReadyFrames;
            if (APlayerController* PC=GetWorld()->GetFirstPlayerController()) if (PC->PlayerCameraManager)
            {
                const FVector Camera=PC->PlayerCameraManager->GetCameraLocation();
                if (FVector::DistSquared(Camera,LastCameraLocation)>9.f) CameraStableSince=Now;
                LastCameraLocation=Camera;
            }
            if (ReadyFrames<8 || Now-RenderingStarted<.35 || (Now-CameraStableSince<.15 && Now-RenderingStarted<1.5)) return;
            bReady=true;
            if (Landscape && bGrassPriorityOwned) {Landscape->PrioritizeGrassCreation(false);bGrassPriorityOwned=false;}
            if (LoadingOverlay) if (UGameViewportClient* V=GetWorld()->GetGameViewport()) V->RemoveGameLayerWidget(LoadingOverlay.ToSharedRef());
            LoadingOverlay.Reset();
            if (bPausedForLoading && !bWasPaused && !Aelor::Flag(GetWorld()->GetAuthGameMode(),TEXT("MenuOpen"))) UGameplayStatics::SetGamePaused(this,false);
            UE_LOG(LogAelorPresentation,Display,TEXT("Scene ready: %s in %.2fs; texture requests=%d"),*GetWorld()->GetMapName(),Now-Started,PendingTextures);
        }
        return;
    }
    UpdateEnemies(RealDelta);UpdateMusic(RealDelta);
}
void UAelorWorldPresentation::Deinitialize()
{
    if (GetWorld())
    {
        GetWorld()->RemoveOnActorSpawnedHandler(SpawnHandle);
        if (bGrassPriorityOwned) if (ULandscapeSubsystem* Landscape=GetWorld()->GetSubsystem<ULandscapeSubsystem>()) Landscape->PrioritizeGrassCreation(false);
    }
    if (UGameViewportClient* V=GetWorld()?GetWorld()->GetGameViewport():nullptr)
    {
        if (LoadingOverlay) V->RemoveGameLayerWidget(LoadingOverlay.ToSharedRef());
        if (PortalOverlay) V->RemoveGameLayerWidget(PortalOverlay.ToSharedRef());
    }
    if (Music) {Music->Stop();Music->DestroyComponent();Music=nullptr;}
    LoadingOverlay.Reset();PortalOverlay.Reset();HealthWidgets.Reset();HealthComponents.Reset();Enemies.Reset();Portals.Reset();
    Super::Deinitialize();
}
FVector2D UAelorPresentationLibrary::GetEnemyHealthFractions(AActor* Enemy)
{
    UWidgetComponent* C=IsValid(Enemy)?Enemy->FindComponentByClass<UWidgetComponent>():nullptr;
    UAelorEnemyHealthWidget* W=C?Cast<UAelorEnemyHealthWidget>(C->GetUserWidgetObject()):nullptr;
    return W?W->GetHealthFractions():FVector2D(-1,-1);
}
void UAelorPresentationLibrary::PrepareEnemyAttack(AActor* Enemy)
{
    if (!IsValid(Enemy)) return;
    auto Clip=[Enemy](const TCHAR* Name)->UAnimSequence*
    {
        FObjectPropertyBase* P=FindFProperty<FObjectPropertyBase>(Enemy->GetClass(),Name);
        return P?Cast<UAnimSequence>(P->GetObjectPropertyValue_InContainer(Enemy)):nullptr;
    };
    UAnimSequence* Primary=Clip(TEXT("PrimaryAttackClip20261105"));
    UAnimSequence* Alternate=Clip(TEXT("AlternateAttackClip20261105"));
    UAnimSequence* Chosen=Alternate && FMath::FRand()<.45f?Alternate:Primary;
    if (!Chosen) Chosen=Clip(TEXT("AttackClip"));
    const USkeletalMeshComponent* EnemyMesh=Enemy->FindComponentByClass<USkeletalMeshComponent>();
    const USkeletalMesh* EnemyAsset=EnemyMesh?EnemyMesh->GetSkeletalMeshAsset():nullptr;
    // Keep cached alternate attacks compatible after an appearance change.
    if (Chosen && EnemyAsset && Chosen->GetSkeleton()!=EnemyAsset->GetSkeleton()) Chosen=Clip(TEXT("AttackClip"));
    if (Chosen && EnemyAsset && Chosen->GetSkeleton()!=EnemyAsset->GetSkeleton()) return;
    if (!Chosen) return;
    if (FObjectPropertyBase* P=FindFProperty<FObjectPropertyBase>(Enemy->GetClass(),TEXT("AttackClip"))) P->SetObjectPropertyValue_InContainer(Enemy,Chosen);
    auto Set=[Enemy](const TCHAR* Name,double Value)
    {
        if (FNumericProperty* P=FindFProperty<FNumericProperty>(Enemy->GetClass(),Name))
            P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(Enemy),Value);
    };
    const float Duration=Chosen->GetPlayLength();
    Set(TEXT("AttackDuration"),Duration);Set(TEXT("HitWindowStart"),Duration*.68f);Set(TEXT("HitWindowEnd"),Duration*.30f);
}

class FAelorPresentationModule : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        if (!IsAelorLegacyRuntimeEnabled() || IsRunningCommandlet()) return;
        Before=FCoreUObjectDelegates::PreLoadMap.AddRaw(this,&FAelorPresentationModule::BeginLoad);
        After=FCoreUObjectDelegates::PostLoadMapWithWorld.AddRaw(this,&FAelorPresentationModule::EndLoad);
    }
    virtual void ShutdownModule() override
    {
        FCoreUObjectDelegates::PreLoadMap.Remove(Before);FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(After);
    }
    void BeginLoad(const FString&)
    {
        if (!IsMoviePlayerEnabled() || !FSlateApplication::IsInitialized()) return;
        FLoadingScreenAttributes Screen;
        Screen.bAutoCompleteWhenLoadingCompletes=false;Screen.bWaitForManualStop=true;Screen.bAllowEngineTick=true;Screen.MinimumLoadingScreenDisplayTime=.35f;
        Screen.WidgetLoadingScreen=Aelor::LoadingWidget(FText::FromString(TEXT("Following the lamp road...")));
        GetMoviePlayer()->SetupLoadingScreen(Screen);
    }
    void EndLoad(UWorld*) {if (IsMoviePlayerEnabled()) GetMoviePlayer()->StopMovie();}
private:FDelegateHandle Before,After;
};
IMPLEMENT_MODULE(FAelorPresentationModule,AelorPresentation)
