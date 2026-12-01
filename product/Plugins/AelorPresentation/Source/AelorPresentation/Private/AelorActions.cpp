#include "AelorActions.h"
#include "AelorLegacyRuntime.h"
#include "AelorPresentation.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Engine/GameViewportClient.h"
#include "Animation/SkeletalMeshActor.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameModeBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/MorphTarget.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Font.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Kismet/GameplayStatics.h"
#include "CommonActivatableWidget.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "InputCoreTypes.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "Rendering/DrawElements.h"

DEFINE_LOG_CATEGORY_STATIC(LogAelorActions,Log,All);

namespace AelorAction
{
FSlateFontInfo UIFont(int32 Size,bool Heading=false)
{
 static TStrongObjectPtr<UFont> BodyFont,HeadingFont;
 TStrongObjectPtr<UFont>& Font=Heading?HeadingFont:BodyFont;
 if (!Font.IsValid()) Font.Reset(LoadObject<UFont>(nullptr,Heading?
  TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Shared/UI/Classical/Fonts/ClassicalDisplay_Font.ClassicalDisplay_Font"):
  TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Shared/UI/Classical/Fonts/SourceSerifRegular_Font.SourceSerifRegular_Font")));
 return Font.IsValid()?FSlateFontInfo(Font.Get(),Size):FCoreStyle::GetDefaultFontStyle("Regular",Size);
}
double Number(const UObject* O,const TCHAR* Name,double Default=0.)
{
 if (!IsValid(O)) return Default;
 if (const FNumericProperty* P=FindFProperty<FNumericProperty>(O->GetClass(),Name))
 {const void* V=P->ContainerPtrToValuePtr<void>(O);return P->IsFloatingPoint()?P->GetFloatingPointPropertyValue(V):P->GetSignedIntPropertyValue(V);}
 return Default;
}
bool Flag(const UObject* O,const TCHAR* Name)
{
 const FBoolProperty* P=IsValid(O)?FindFProperty<FBoolProperty>(O->GetClass(),Name):nullptr;
 return P && P->GetPropertyValue_InContainer(O);
}
void Set(UObject* O,const TCHAR* Name,double V)
{
 if (!IsValid(O)) return;
 if (FNumericProperty* P=FindFProperty<FNumericProperty>(O->GetClass(),Name))
 {void* D=P->ContainerPtrToValuePtr<void>(O);if (P->IsFloatingPoint()) P->SetFloatingPointPropertyValue(D,V);else P->SetIntPropertyValue(D,int64(V));}
}
void Message(UWorld* W,const FString& Text)
{
 UObject* M=W?W->GetAuthGameMode():nullptr;
 if (M) if (FStrProperty* P=FindFProperty<FStrProperty>(M->GetClass(),TEXT("RoadMessage"))) P->SetPropertyValue_InContainer(M,Text);
}
void Call(UObject* O,const TCHAR* Name)
{
 if (IsValid(O)) if (UFunction* F=O->FindFunction(Name)) {if (F->ParmsSize==0) O->ProcessEvent(F,nullptr);}
}
bool Learned(UWorld* W,FName Skill)
{
 const UObject* M=W?W->GetAuthGameMode():nullptr;
 const FArrayProperty* P=M?FindFProperty<FArrayProperty>(M->GetClass(),TEXT("LearnedActiveSkills")):nullptr;
 if (!P) return false;
 const FNameProperty* N=CastField<FNameProperty>(P->Inner);if (!N) return false;
 FScriptArrayHelper A(P,P->ContainerPtrToValuePtr<void>(M));
 for (int32 I=0;I<A.Num();++I) if (N->GetPropertyValue(A.GetRawPtr(I))==Skill) return true;
 return false;
}
UAelorActionSubsystem* Actions(const UObject* C)
{
 UWorld* W=GEngine?GEngine->GetWorldFromContextObject(C,EGetWorldErrorMode::ReturnNull):nullptr;
 return W?W->GetSubsystem<UAelorActionSubsystem>():nullptr;
}
FVector Direction(ACharacter* P,bool BackwardFallback=false)
{
 FVector D=P?P->GetPendingMovementInputVector():FVector::ForwardVector;
 if (P && D.SizeSquared2D()<1.e-4f && P->GetCharacterMovement()->GetCurrentAcceleration().SizeSquared2D()>1.e-4f) D=P->GetLastMovementInputVector();
 D.Z=0;
 if (!D.Normalize()) D=P?P->GetActorForwardVector()*(BackwardFallback?-1.f:1.f):FVector::ForwardVector;
 return D.GetSafeNormal2D();
}
void Impact(UWorld* W,FVector Point,float Scale)
{
 if (UNiagaraSystem* FX=LoadObject<UNiagaraSystem>(nullptr,TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/CombatFeedback/NS_ContactImpact.NS_ContactImpact")))
  UNiagaraFunctionLibrary::SpawnSystemAtLocation(W,FX,Point,FRotator::ZeroRotator,FVector(Scale),true,true,ENCPoolMethod::AutoRelease,true);
}
void GroundRing(UWorld* W,FVector Point)
{
 AActor* A=W->SpawnActor<AActor>();if (!A) return;
 UInstancedStaticMeshComponent* C=NewObject<UInstancedStaticMeshComponent>(A);A->SetRootComponent(C);A->AddInstanceComponent(C);
 C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetCastShadow(false);
 C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
 C->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Aelor/Chapters/CH02/Portal/M_LampNetwork46.M_LampNetwork46")));
 C->RegisterComponent();A->SetActorLocation(Point+FVector(0,0,4));
 for (int32 I=0;I<32;++I)
 {
  float X=2.f*PI*I/32.f,Y=2.f*PI*(I+1)/32.f;
  FVector P(FMath::Cos(X)*200,FMath::Sin(X)*200,0),Q(FMath::Cos(Y)*200,FMath::Sin(Y)*200,0);
  C->AddInstance(FTransform(FRotationMatrix::MakeFromZ(Q-P).ToQuat(),(P+Q)*.5,FVector(.07,.07,(Q-P).Size()/100.)));
 }
 A->SetLifeSpan(.45f);
}
struct FSlot {FName Skill;const TCHAR* Key;const TCHAR* Label;int32 Level;float Duration;int32 Icon;};
const FSlot Slots[]={
 {TEXT("Whirlwind"),TEXT("2"),TEXT("Whirl"),3,8,0},
 {TEXT("HeavyCleave"),TEXT("3"),TEXT("Cleave"),6,12,1},
 {TEXT("Flame1"),TEXT("4"),TEXT("Flame"),5,8,2},
 {TEXT("RushStrike20261105"),TEXT("5"),TEXT("Rush"),3,8,3},
 {TEXT("Skyfall20261105"),TEXT("6"),TEXT("Skyfall"),6,10,4},
 {TEXT("Roll"),TEXT("ALT"),TEXT("Roll"),0,.8f,5},
 {TEXT("Sprint"),TEXT("SHIFT"),TEXT("Sprint"),0,0,6},
 {TEXT("Dash"),TEXT("CTRL"),TEXT("Dash"),0,1.2f,7},
 {TEXT("Jump"),TEXT("SPACE"),TEXT("Jump"),0,0,8}
};
class SHotbar : public SLeafWidget
{
public:
 SLATE_BEGIN_ARGS(SHotbar):_First(0),_Count(5){}
  SLATE_ARGUMENT(int32,First)
  SLATE_ARGUMENT(int32,Count)
 SLATE_END_ARGS()
 void Construct(const FArguments& Args,UAelorActionSubsystem* InOwner)
 {
  First=Args._First;Count=Args._Count;Owner=InOwner;SetVisibility(EVisibility::HitTestInvisible);
  const TCHAR* Names[]={TEXT("Whirlwind"),TEXT("Cleave"),TEXT("Flame"),TEXT("Rush"),TEXT("Skyfall"),TEXT("Roll"),TEXT("Sprint"),TEXT("Dash"),TEXT("Jump")};
  IconBrushes.SetNum(UE_ARRAY_COUNT(Names));IconTextures.Reserve(UE_ARRAY_COUNT(Names));
  for (int32 I=0;I<UE_ARRAY_COUNT(Names);++I)
  {
   const FString Path=FString::Printf(TEXT("/Game/Aelor/UI/GeneratedActionIcons/T_%s.T_%s"),Names[I],Names[I]);
   const FString MaterialPath=FString::Printf(TEXT("/Game/Aelor/UI/Reference/MI_%s.MI_%s"),Names[I],Names[I]);
   UObject* Icon=LoadObject<UMaterialInterface>(nullptr,*MaterialPath);
   if (!Icon) Icon=LoadObject<UTexture2D>(nullptr,*Path);
   IconTextures.Emplace(Icon);
   IconBrushes[I].SetResourceObject(Icon);IconBrushes[I].ImageSize=FVector2D(256,256);
   if (!Icon) UE_LOG(LogAelorActions,Warning,TEXT("Missing action icon: %s"),*Path);
  }
 }
 virtual bool ComputeVolatility() const override {return true;}
 virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(Count*60,90);}
 virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& D,int32 L,const FWidgetStyle&,bool) const override
 {
  UAelorActionSubsystem* O=Owner.Get();if (!O || !O->GameplayVisible()) return L;
  const FLinearColor Gold(.8f,.64f,.30f),White(.95f,.91f,.8f);
  const FSlateBrush* Brush=FCoreStyle::Get().GetBrush("WhiteBrush");
  auto Box=[&](FVector2D P,FVector2D S,FLinearColor C,int32 Layer){FSlateDrawElement::MakeBox(D,Layer,G.ToPaintGeometry(S,FSlateLayoutTransform(P)),Brush,ESlateDrawEffect::None,C);};
  auto Text=[&](FVector2D P,FString T,int32 Size,FLinearColor C,int32 Layer){
   FSlateDrawElement::MakeText(D,Layer,G.ToPaintGeometry(FVector2D(200,24),FSlateLayoutTransform(P+FVector2D(1,1))),T,UIFont(Size),ESlateDrawEffect::None,FLinearColor::Black);
   FSlateDrawElement::MakeText(D,Layer+1,G.ToPaintGeometry(FVector2D(200,24),FSlateLayoutTransform(P)),T,UIFont(Size),ESlateDrawEffect::None,C);
  };
  for (int32 I=First;I<First+Count;++I)
  {
   const FSlot& S=Slots[I];FVector2D P((I-First)*60.,0),Center=P+FVector2D(28,34);
   bool Available=S.Level==0 || O->Learned(S.Skill);float CD=O->Cooldown(S.Skill);
   const bool SwordReady=I>=5 || AelorAction::Flag(O->GetWorld()->GetAuthGameMode(),TEXT("SwordEquipped")) ||
    (S.Skill==TEXT("Flame1") && AelorAction::Flag(O->GetWorld()->GetAuthGameMode(),TEXT("BowEquipped")));
   FLinearColor C=Available && SwordReady?Gold:FLinearColor(.33f,.31f,.28f);
   if (S.Skill==TEXT("Sprint") && O->Sprinting()) C=FLinearColor(.24f,.85f,.7f);
   // Transparent generated artwork is shared with the weapon-icon visual language.
   // A subtle duplicate silhouette maintains contrast against bright scenery.
   const FSlateBrush& IconBrush=IconBrushes[S.Icon];
   const FVector2D IconPos=P+FVector2D(4,12),IconSize(50,50);
   FSlateDrawElement::MakeBox(D,L+2,G.ToPaintGeometry(IconSize,FSlateLayoutTransform(IconPos+FVector2D(1.5,2))),&IconBrush,ESlateDrawEffect::None,FLinearColor(0,0,0,.75f));
   FLinearColor IconColor=Available && SwordReady?FLinearColor(.94f,.91f,.82f):FLinearColor(.38f,.38f,.38f);
   if (S.Skill==TEXT("Sprint") && O->Sprinting()) IconColor=FLinearColor(.38f,1.f,.8f);
   if (CD>0.f && S.Duration>0.f) IconColor*=FMath::Lerp(1.f,.45f,FMath::Clamp(CD/S.Duration,0.f,1.f));
   FSlateDrawElement::MakeBox(D,L+3,G.ToPaintGeometry(IconSize,FSlateLayoutTransform(IconPos)),&IconBrush,ESlateDrawEffect::None,IconColor);
   if (CD>0.f && S.Duration>0.f) Text(P+FVector2D(25,31),FString::FromInt(FMath::CeilToInt(CD)),15,White,L+5);
   const float KeyWidth=FCString::Strlen(S.Key)>4?45.f:FCString::Strlen(S.Key)>1?34.f:18.f;
   Box(P+FVector2D(52-KeyWidth,62),FVector2D(KeyWidth+6,22),FLinearColor(.025f,.025f,.025f,.65f),L+5);
   Text(P+FVector2D(54-KeyWidth,62),S.Key,16,White,L+6);
   if (!Available) Text(P+FVector2D(3,0),FString::Printf(TEXT("L%d"),S.Level),16,C,L+6);
  }
  if (First==0 && AelorAction::Flag(O->GetWorld()->GetAuthGameMode(),TEXT("BowEquipped")))
   Text(FVector2D(3,86),TEXT("[Q] Equip sword"),14,White,L+7);
  return L+9;
 }
private:int32 First=0,Count=5;TWeakObjectPtr<UAelorActionSubsystem> Owner;TArray<TStrongObjectPtr<UObject>> IconTextures;TArray<FSlateBrush> IconBrushes;
};
}


bool UAelorActionSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
 const UWorld* W=Cast<UWorld>(Outer);return IsAelorLegacyRuntimeEnabled() && !IsRunningCommandlet() && W && (W->WorldType==EWorldType::Game || W->WorldType==EWorldType::PIE);
}
TStatId UAelorActionSubsystem::GetStatId() const {RETURN_QUICK_DECLARE_CYCLE_STAT(UAelorActionSubsystem,STATGROUP_Tickables);}
void UAelorActionSubsystem::OnWorldBeginPlay(UWorld& W)
{
 Super::OnWorldBeginPlay(W);
 if (W.GetMapName().Contains(TEXT("Chapter")))
 {
  TArray<FSoftObjectPath> Assets;
  for (const TCHAR* Path:{
   TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Attack_A_Slow.Attack_A_Slow"),
   TEXT("/Game/Aelor/Animation/Unarmed/Clips/A_Als_Sprint_Acceleration.A_Als_Sprint_Acceleration"),
   TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/CombatFeedback/NS_ContactImpact.NS_ContactImpact"),
   TEXT("/Game/ParagonGrux/FX/Particles/Abilities/Primary/FX/P_MeleeTrails_Regular.P_MeleeTrails_Regular"),
   TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/M_BladeTrail205.M_BladeTrail205"),
   TEXT("/Game/Aelor/Chapters/CH02/Portal/M_LampNetwork46.M_LampNetwork46")}) Assets.Emplace(Path);
  for (const TCHAR* Name:{TEXT("Whirlwind"),TEXT("Cleave"),TEXT("Flame"),TEXT("Rush"),TEXT("Skyfall"),TEXT("Roll"),TEXT("Sprint"),TEXT("Dash"),TEXT("Jump")})
  {
   Assets.Emplace(FString::Printf(TEXT("/Game/Aelor/UI/GeneratedActionIcons/T_%s.T_%s"),Name,Name));
   Assets.Emplace(FString::Printf(TEXT("/Game/Aelor/UI/Reference/MI_%s.MI_%s"),Name,Name));
  }
  ActionData=UAssetManager::GetStreamableManager().RequestAsyncLoad(Assets);
 }
 SpawnHandle=W.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this,&UAelorActionSubsystem::Register));
 for (TActorIterator<AActor> It(&W);It;++It) Register(*It);
 // Echo's hair is a separate modular actor. It must follow the animated body.
 for (TActorIterator<ASkeletalMeshActor> It(&W);It;++It)
 {
  USkeletalMeshComponent* Hair=It->GetSkeletalMeshComponent();
  if (!Hair || !Hair->GetSkeletalMeshAsset() || !Hair->GetSkeletalMeshAsset()->GetName().Contains(TEXT("Echo_Hair"))) continue;
  for (FAelorNPCState& N:NPCs)
  {
   if (N.Actor.IsValid() && N.Mesh.IsValid() && N.Actor->ActorHasTag(TEXT("CH01Isha")) && FVector::DistSquared(It->GetActorLocation(),N.Actor->GetActorLocation())<10000.)
   {
    It->AttachToComponent(N.Mesh.Get(),FAttachmentTransformRules::SnapToTargetNotIncludingScale);
    Hair->SetLeaderPoseComponent(N.Mesh.Get(),true,false);N.Hair=*It;break;
   }
  }
 }
}
void UAelorActionSubsystem::Register(AActor* A)
{
 if (!IsValid(A)) return;
 if (A->ActorHasTag(TEXT("CH01Combatant")))
 {
  Enemies.AddUnique(A);
  if (ACharacter* C=Cast<ACharacter>(A))
  {
   C->bUseControllerRotationYaw=false;C->bUseControllerRotationPitch=false;C->bUseControllerRotationRoll=false;
   C->GetCharacterMovement()->bOrientRotationToMovement=false;
   C->GetCharacterMovement()->bUseControllerDesiredRotation=false;
  }
  if (A->GetClass()->GetName().Contains(TEXT("MeadowWyvern"))) AirStates.FindOrAdd(A);
  return;
 }
 if (!A->ActorHasTag(TEXT("CH01Isha")) && !A->ActorHasTag(TEXT("CH01Hess")) && !A->ActorHasTag(TEXT("CH01HomeOren")) && !A->ActorHasTag(TEXT("AelorNPC"))) return;
 USkeletalMeshComponent* M=A->FindComponentByClass<USkeletalMeshComponent>();if (!M) return;
 FAelorNPCState N;N.Actor=A;N.Mesh=M;N.HomeYaw=A->GetActorRotation().Yaw;N.BlinkAt=GetWorld()->GetTimeSeconds()+FMath::FRandRange(2.f,5.f);
 N.Idle=Cast<UAnimSequence>(M->AnimationData.AnimToPlay);
 if (N.Idle.IsValid()) NPCIdleAssets.AddUnique(N.Idle.Get());
 if (USkeletalMesh* Asset=M->GetSkeletalMeshAsset()) for (UMorphTarget* Morph:Asset->GetMorphTargets())
  if (Morph && Morph->GetName().Contains(TEXT("blink"),ESearchCase::IgnoreCase)) N.BlinkTargets.Add(Morph->GetFName());
 M->bPauseAnims=false;M->SetComponentTickEnabled(true);NPCs.Add(N);
}
bool UAelorActionSubsystem::GameplayVisible() const
{
 UWorld* W=GetWorld();const UObject* M=W?W->GetAuthGameMode():nullptr;
 const UAelorWorldPresentation* P=W?W->GetSubsystem<UAelorWorldPresentation>():nullptr;
 return P && P->IsSceneReady() && M && AelorAction::Flag(M,TEXT("RoadReady")) && AelorAction::Number(M,TEXT("PlayerHP"))>0. && !AelorAction::Flag(M,TEXT("MenuOpen")) && !AelorAction::Flag(M,TEXT("DialogueOpen"));
}
bool UAelorActionSubsystem::IsActionDataReady() const { return !ActionData || ActionData->HasLoadCompleted(); }
bool UAelorActionSubsystem::SkillMenuActive() const
{
 if (!AelorAction::Flag(GetWorld()->GetAuthGameMode(),TEXT("MenuOpen"))) return false;
 for (TObjectIterator<UCommonActivatableWidget> It;It;++It)
  if (It->GetWorld()==GetWorld() && It->GetClass()->GetName()==TEXT("UI_RoadSkills_C") && It->IsActivated()) return true;
 return false;
}
void UAelorActionSubsystem::Learn(FName Skill)
{
 if (!SkillMenuActive()) return;
 AelorAction::Call(GetWorld()->GetAuthGameMode(),Skill==TEXT("RushStrike20261105")?TEXT("LearnRushStrike20261105"):TEXT("LearnSkyfall20261105"));
 for (TObjectIterator<UCommonActivatableWidget> It;It;++It)
  if (It->GetWorld()==GetWorld() && It->GetClass()->GetName()==TEXT("UI_RoadSkills_C") && It->IsActivated()) AelorAction::Call(*It,TEXT("PaintRoadSkills"));
}
bool UAelorActionSubsystem::Learned(FName Skill) const {return AelorAction::Learned(GetWorld(),Skill);}
float UAelorActionSubsystem::Cooldown(FName Skill) const
{
 UObject* M=GetWorld()->GetAuthGameMode();
 if (Skill==TEXT("Whirlwind")) return AelorAction::Number(M,TEXT("WhirlwindCooldown"));
 if (Skill==TEXT("HeavyCleave")) return AelorAction::Number(M,TEXT("HeavyCleaveCooldown"));
 if (Skill==TEXT("Flame1")) return AelorAction::Number(M,TEXT("FlameCooldown207"));
 if (Skill==TEXT("Roll")) return int32(AelorAction::Number(M,TEXT("ActionState")))==3?AelorAction::Number(M,TEXT("ActionRemaining")):0.f;
 return Cooldowns.FindRef(Skill);
}
void UAelorActionSubsystem::EnsureHUD()
{
 if (!IsActionDataReady()) return;
 UGameViewportClient* V=GetWorld()->GetGameViewport();if (!V || !V->GetGameLayerManager().IsValid()) return;
 if (!Overlay)
 {
  TWeakObjectPtr<UAelorActionSubsystem> Weak(this);
  auto Button=[Weak](FName ID,const TCHAR* Title,int32 Level)->TSharedRef<SWidget>
  {
   return SNew(SButton).ContentPadding(10)
    .IsEnabled_Lambda([Weak,ID,Level](){return Weak.IsValid() && !Weak->Learned(ID) && AelorAction::Number(Weak->GetWorld()->GetAuthGameMode(),TEXT("Level"))>=Level && AelorAction::Number(Weak->GetWorld()->GetAuthGameMode(),TEXT("SkillPoints"))>=1.;})
    .OnClicked_Lambda([Weak,ID](){if (Weak.IsValid()) Weak->Learn(ID);return FReply::Handled();})
    [SNew(STextBlock).Font(AelorAction::UIFont(14)).AutoWrapText(true).WrapTextAt(236)
     .Text_Lambda([Weak,ID,Title,Level](){return FText::FromString(FString::Printf(TEXT("%s\nLevel %d / 1 point%s"),Title,Level,Weak.IsValid() && Weak->Learned(ID)?TEXT("  Learned"):TEXT("")));})];
  };
  Overlay=SNew(SOverlay)
   +SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0,0,24,204)
   [SNew(SBox).WidthOverride(300).HeightOverride(96)[SNew(AelorAction::SHotbar,this).First(0).Count(5)]]
   +SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(18)
   [SNew(SBox).WidthOverride(300)
    .Visibility_Lambda([Weak](){return Weak.IsValid() && Weak->SkillMenuActive()?EVisibility::Visible:EVisibility::Collapsed;})
    [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.055f,.038f,.018f,.98f)).Padding(12)
     [SNew(SVerticalBox)
      +SVerticalBox::Slot().AutoHeight().Padding(4)[SNew(STextBlock).Text(FText::FromString(TEXT("New combat skills"))).Font(AelorAction::UIFont(17,true)).ColorAndOpacity(FLinearColor(.9f,.75f,.4f))]
      +SVerticalBox::Slot().AutoHeight().Padding(3)[Button(TEXT("RushStrike20261105"),TEXT("[5] Rush strike"),3)]
      +SVerticalBox::Slot().AutoHeight().Padding(3)[Button(TEXT("Skyfall20261105"),TEXT("[6] Skyfall"),6)]
      +SVerticalBox::Slot().AutoHeight().Padding(4)[SNew(STextBlock).Text(FText::FromString(TEXT("Rush closes distance with a sword strike.\nJump, then use Skyfall to strike the ground."))).WrapTextAt(220).Font(AelorAction::UIFont(12))]
     ]
    ]
   ];
  Overlay->SetVisibility(EVisibility::SelfHitTestInvisible);
 }
 if (!Overlay->GetParentWidget().IsValid()) V->AddGameLayerWidget(Overlay.ToSharedRef(),19990);
}
bool UAelorActionSubsystem::HasActionHUD() const {return Overlay && Overlay->GetParentWidget().IsValid();}
void UAelorActionSubsystem::UpdateNPCs(float Delta)
{
 ACharacter* Player=UGameplayStatics::GetPlayerCharacter(this,0);if (!Player) return;
 UObject* Mode=GetWorld()->GetAuthGameMode();
 bool Cinematic=false;
 if (const APlayerController* PC=GetWorld()->GetFirstPlayerController()) Cinematic=PC->GetViewTarget() && PC->GetViewTarget()!=Player;
 for (const TCHAR* Name:{TEXT("OpeningActive"),TEXT("HandoffActive62"),TEXT("WingViewActive"),TEXT("CaptainViewActive"),TEXT("GuardianViewActive"),TEXT("HomeViewActive")}) Cinematic|=AelorAction::Flag(Mode,Name);
 const float Now=GetWorld()->GetTimeSeconds();
 for (FAelorNPCState& N:NPCs)
 {
  AActor* A=N.Actor.Get();USkeletalMeshComponent* M=N.Mesh.Get();if (!A || !M) continue;
  if (N.Hair.IsValid()) N.Hair->SetActorHiddenInGame(A->IsHidden());
  if (A->IsHidden() || Cinematic) continue;
  const float Distance=FVector::Dist2D(A->GetActorLocation(),Player->GetActorLocation());
  M->VisibilityBasedAnimTickOption=Distance<1400.f?EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones:EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
  if (Distance>1400.f) continue;
  M->bPauseAnims=false;M->SetComponentTickEnabled(true);
  if (UAnimSingleNodeInstance* Instance=M->GetSingleNodeInstance())
  {
   if (!Instance->IsPlaying() && N.Idle.IsValid()) M->PlayAnimation(N.Idle.Get(),true);
  }
  float Wanted=N.HomeYaw;
  if (Distance<950.f)
  {
   const FVector Direction=Player->GetActorLocation()-A->GetActorLocation();
   Wanted=Direction.Rotation().Yaw-(Cast<ASkeletalMeshActor>(A)?90.f:0.f);
  }
  float Yaw=FMath::FixedTurn(A->GetActorRotation().Yaw,Wanted,80.f*Delta);
  if (FMath::Abs(FMath::FindDeltaAngleDegrees(A->GetActorRotation().Yaw,Yaw))>.05f) A->SetActorRotation(FRotator(0,Yaw,0));
  float Blink=0.f;
  if (Now>=N.BlinkAt && N.BlinkTime<0.f) N.BlinkTime=Now;
  if (N.BlinkTime>=0.f)
  {
   float T=(Now-N.BlinkTime)/.18f;Blink=1.f-FMath::Abs(2.f*FMath::Clamp(T,0.f,1.f)-1.f);
   if (T>=1.f) {N.BlinkTime=-1.f;N.BlinkAt=Now+FMath::FRandRange(2.5f,5.5f);}
  }
  for (FName Name:N.BlinkTargets) M->SetMorphTarget(Name,Blink);
 }
}
void UAelorActionSubsystem::UpdateAir(float Delta)
{
 ACharacter* P=UGameplayStatics::GetPlayerCharacter(this,0);if (!P || !GameplayVisible()) return;
 for (auto& Pair:AirStates)
 {
  ACharacter* A=Cast<ACharacter>(Pair.Key.Get());if (!A || A->IsHidden() || AelorAction::Number(A,TEXT("Current HP"))<=0.) continue;
  int32 Move=AelorAction::Number(A,TEXT("AirMove"));FAelorAirState& S=Pair.Value;
  if (Move!=S.LastMove) {S.LastMove=Move;S.InMove=0.f;} else S.InMove+=Delta;
  float Distance=FVector::Dist2D(A->GetActorLocation(),P->GetActorLocation());
  if (Move==1 && Distance<2300.f && S.InMove>6.f) {AelorAction::Call(A,TEXT("AirLand"));S.InMove=0.f;}
  if (Move==3)
  {
   UCharacterMovementComponent* C=A->GetCharacterMovement();C->GravityScale=1.f;C->SetComponentTickEnabled(true);
   if (C->MovementMode==MOVE_Flying || C->MovementMode==MOVE_None) C->SetMovementMode(MOVE_Falling);
   if (C->IsFalling() && S.InMove>2.f) C->Velocity.Z=FMath::Min(C->Velocity.Z,-650.f);
  }
 }
}

bool UAelorActionSubsystem::CanAct(bool SwordRequired) const
{
 UWorld* W=GetWorld();UObject* M=W?W->GetAuthGameMode():nullptr;
 return GameplayVisible() && !UGameplayStatics::IsGamePaused(W) && AelorAction::Number(M,TEXT("ActionState"))==0. && (!SwordRequired || AelorAction::Flag(M,TEXT("SwordEquipped")));
}
void UAelorActionSubsystem::RestoreDashPhysics()
{
 if (ACharacter* P=DashCharacter.Get())
 {
  UCharacterMovementComponent* M=P->GetCharacterMovement();M->BrakingFrictionFactor=SavedFriction;M->BrakingDecelerationWalking=SavedBraking;
 }
 DashCharacter.Reset();DashRemaining=0.f;
}
bool UAelorActionSubsystem::CastSkill(FName Skill)
{
 ACharacter* P=UGameplayStatics::GetPlayerCharacter(this,0);UObject* M=GetWorld()->GetAuthGameMode();
 const bool Dash=Skill==TEXT("Dash");
 if (!P || !CanAct(false)) return false;
 if (!Dash && !AelorAction::Flag(M,TEXT("SwordEquipped"))) {AelorAction::Message(GetWorld(),TEXT("Equip your sword [Q] to use sword skills."));return false;}
 if (!Dash && !Learned(Skill)) {AelorAction::Message(GetWorld(),TEXT("[K] Learn this skill first. [5] Rush strike / [6] Skyfall."));return false;}
 if (Cooldown(Skill)>0.f) {AelorAction::Message(GetWorld(),TEXT("That action is cooling down."));return false;}
 UCharacterMovementComponent* Move=P->GetCharacterMovement();
 auto Play=[P](UAnimSequence* Clip,float Duration)
 {
  USkeletalMeshComponent* Mesh=P->GetMesh();
  if (Clip && Mesh && Mesh->GetSkeletalMeshAsset() && Clip->GetSkeleton()==Mesh->GetSkeletalMeshAsset()->GetSkeleton())
  {Mesh->PlayAnimation(Clip,false);Mesh->SetPlayRate(Clip->GetPlayLength()/FMath::Max(Duration,.1f));}
 };
 if (Skill==TEXT("Skyfall20261105"))
 {
  if (!Move->IsFalling()) {AelorAction::Message(GetWorld(),TEXT("Skyfall: jump [SPACE], then press [6]."));return false;}
  AelorAction::Set(M,TEXT("ActionState"),13);AelorAction::Set(M,TEXT("ActionRemaining"),1.5);
  if (FBoolProperty* B=FindFProperty<FBoolProperty>(M->GetClass(),TEXT("AttackHit"))) B->SetPropertyValue_InContainer(M,true);
  bSkyfall=true;SkyfallTime=0.f;Cooldowns.Add(Skill,10.f);
  if (!SkyfallClip) SkyfallClip=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Attack_A_Slow.Attack_A_Slow"));
  Play(SkyfallClip,.7f);P->LaunchCharacter(FVector(Move->Velocity.X*.3,Move->Velocity.Y*.3,-1050.),true,true);
  AelorAction::Message(GetWorld(),TEXT("Skyfall! Ground impact damages nearby enemies."));return true;
 }
 FVector D=AelorAction::Direction(P);
 if (Skill==TEXT("RushStrike20261105"))
 {
  if (Move->IsFalling()) {AelorAction::Message(GetWorld(),TEXT("Rush strike needs solid ground. Use [6] in the air."));return false;}
  AelorAction::Call(M,TEXT("RoadAttack"));
  if (AelorAction::Number(M,TEXT("ActionState"))!=1.) return false;
  const float OriginalDuration=AelorAction::Number(M,TEXT("ActionRemaining"),.65);
  RushTimeScale=.5f/FMath::Max(OriginalDuration,.1f);
  AelorAction::Set(M,TEXT("ActionRemaining"),.5);
  if (UAnimSingleNodeInstance* Anim=P->GetMesh()->GetSingleNodeInstance()) P->GetMesh()->SetPlayRate(Anim->GetPlayRate()/RushTimeScale);
  RushDamageRemaining=.55f;Cooldowns.Add(Skill,8.f);DashRemaining=.20f;
  UpdateSkillFX(P,1);
  AelorAction::Message(GetWorld(),TEXT("Rush strike! Armored attack / 8s cooldown."));
 }
 else if (Dash)
 {
  AelorAction::Set(M,TEXT("ActionState"),3);AelorAction::Set(M,TEXT("ActionRemaining"),.45);
  P->SetActorRotation(FRotator(0.f,D.Rotation().Yaw,0.f));
  AelorAction::Set(M,TEXT("ComboWindow"),0.);AelorAction::Set(M,TEXT("ComboIndex"),0.);
  if (!DashClip) DashClip=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Aelor/Animation/Unarmed/Clips/A_Als_Sprint_Acceleration.A_Als_Sprint_Acceleration"));
  Play(DashClip,.45f);Cooldowns.Add(Skill,1.2f);DashRemaining=.20f;
 }
 else return false;
 DashCharacter=P;SavedFriction=Move->BrakingFrictionFactor;SavedBraking=Move->BrakingDecelerationWalking;
 Move->BrakingFrictionFactor=0.f;Move->BrakingDecelerationWalking=0.f;
 P->LaunchCharacter(D*(Dash?950.f:900.f)+FVector(0,0,Move->IsFalling()?0.f:80.f),true,false);
 return true;
}
void UAelorActionSubsystem::GroundImpact()
{
 ACharacter* P=UGameplayStatics::GetPlayerCharacter(this,0);if (!P) return;
 const FVector Center=P->GetActorLocation();TSet<AActor*> Hit;
 TArray<FOverlapResult> Results;FCollisionObjectQueryParams Objects;Objects.AddObjectTypesToQuery(ECC_Pawn);
 FCollisionQueryParams Params(SCENE_QUERY_STAT(AelorSkyfall),false,P);
 GetWorld()->OverlapMultiByObjectType(Results,Center,FQuat::Identity,Objects,FCollisionShape::MakeSphere(230.f),Params);
 UE_LOG(LogAelorActions,Verbose,TEXT("Skyfall contact: %d overlaps at %s"),Results.Num(),*Center.ToString());
 for (const FOverlapResult& R:Results)
 {
  AActor* A=R.GetActor();if (!IsValid(A) || Hit.Contains(A) || !A->ActorHasTag(TEXT("CH01Combatant")) || A->IsHidden() || AelorAction::Number(A,TEXT("Current HP"))<=0. || FMath::Abs(A->GetActorLocation().Z-Center.Z)>180.f) continue;
  FHitResult Wall;FCollisionObjectQueryParams StaticObjects;StaticObjects.AddObjectTypesToQuery(ECC_WorldStatic);StaticObjects.AddObjectTypesToQuery(ECC_WorldDynamic);
  if (GetWorld()->LineTraceSingleByObjectType(Wall,Center+FVector(0,0,20),A->GetActorLocation()+FVector(0,0,20),StaticObjects,Params)) continue;
  UE_LOG(LogAelorActions,Verbose,TEXT("Skyfall hit %s HP=%.1f"),*A->GetName(),AelorAction::Number(A,TEXT("Current HP")));
  Hit.Add(A);UGameplayStatics::ApplyDamage(A,40.f,P->GetController(),P,nullptr);AelorAction::Impact(GetWorld(),A->GetActorLocation()+FVector(0,0,25),.5f);
 }
 const FVector Foot=Center-FVector(0,0,P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
 AelorAction::Impact(GetWorld(),Foot+FVector(0,0,10),1.4f);AelorAction::GroundRing(GetWorld(),Foot);
 AelorAction::Set(GetWorld()->GetAuthGameMode(),TEXT("ActionRemaining"),.25);
}
void UAelorActionSubsystem::UpdatePlayer(float Delta)
{
 ACharacter* P=UGameplayStatics::GetPlayerCharacter(this,0);APlayerController* PC=GetWorld()->GetFirstPlayerController();if (!P || !PC) return;
 UObject* Mode=GetWorld()->GetAuthGameMode();UCharacterMovementComponent* Move=P->GetCharacterMovement();
 for (auto& Pair:Cooldowns) Pair.Value=FMath::Max(0.f,Pair.Value-Delta);
 RushDamageRemaining=FMath::Max(0.f,RushDamageRemaining-Delta);
 if (AelorAction::Number(Mode,TEXT("ActionState"))!=1.) RushDamageRemaining=0.f;
 UpdateSkillFX(P,int32(AelorAction::Number(Mode,TEXT("ActionState"))));
 if (DashRemaining>0.f)
 {
  DashRemaining-=Delta;
  const int32 State=AelorAction::Number(Mode,TEXT("ActionState"));
  if (DashRemaining<=0.f || (State!=1 && State!=3))
  {
   RestoreDashPhysics();Move->Velocity.X*=.25f;Move->Velocity.Y*=.25f;
  }
 }
 if (bSkyfall)
 {
  SkyfallTime+=Delta;
  if (AelorAction::Number(Mode,TEXT("PlayerHP"))<=0. || AelorAction::Number(Mode,TEXT("ActionState"))!=13.) {UE_LOG(LogAelorActions,Verbose,TEXT("Skyfall interrupted after %.3f: state=%.0f grounded=%d"),SkyfallTime,AelorAction::Number(Mode,TEXT("ActionState")),Move->IsMovingOnGround());bSkyfall=false;}
  else if (Move->IsMovingOnGround() && SkyfallTime>.04f) {bSkyfall=false;GroundImpact();}
  else if (SkyfallTime>2.5f) bSkyfall=false;
 }
 const bool WantsSprint=CanAct(false) && PC->IsInputKeyDown(EKeys::LeftShift) && !Move->IsFalling() && P->GetVelocity().SizeSquared2D()>25.;
 if (WantsSprint)
 {
  if (!bSprinting) {BaseWalkSpeed=FMath::Max(380.f,Move->MaxWalkSpeed);BaseAnimRate=P->GetMesh()->GlobalAnimRateScale;}
  bSprinting=true;Move->MaxWalkSpeed=650.f;P->GetMesh()->GlobalAnimRateScale=BaseAnimRate;
 }
 else if (bSprinting)
 {
  bSprinting=false;if (AelorAction::Number(Mode,TEXT("ActionState"))==0.) Move->MaxWalkSpeed=BaseWalkSpeed;
  P->GetMesh()->GlobalAnimRateScale=BaseAnimRate;
 }
 if (PC->WasInputKeyJustPressed(EKeys::LeftControl)) CastSkill(TEXT("Dash"));
 if (PC->WasInputKeyJustPressed(EKeys::Five)) CastSkill(TEXT("RushStrike20261105"));
 if (PC->WasInputKeyJustPressed(EKeys::Six)) CastSkill(TEXT("Skyfall20261105"));
}
void UAelorActionSubsystem::Tick(float Delta)
{
 const UAelorWorldPresentation* P=GetWorld()->GetSubsystem<UAelorWorldPresentation>();
 if (!P || !P->IsSceneReady()) return;
 EnsureHUD();
 if (UGameplayStatics::IsGamePaused(this)) return;
 UpdateNPCs(Delta);UpdateAir(Delta);UpdatePlayer(Delta);
}
void UAelorActionSubsystem::Deinitialize()
{
 ClearSkillFX();RestoreDashPhysics();
 if (GetWorld()) GetWorld()->RemoveOnActorSpawnedHandler(SpawnHandle);
 if (Overlay) if (UGameViewportClient* V=GetWorld()?GetWorld()->GetGameViewport():nullptr) V->RemoveGameLayerWidget(Overlay.ToSharedRef());
 Overlay.Reset();Enemies.Reset();NPCs.Reset();AirStates.Reset();NPCIdleAssets.Reset();FacingYaw.Reset();
 Super::Deinitialize();
}
FRotator UAelorActionLibrary::StableEnemyFacing(AActor* Actor,FRotator Desired)
{
 if (!Actor) return Desired;
 if (UAelorActionSubsystem* Subsystem=AelorAction::Actions(Actor)) return Subsystem->LimitFacing(Actor,Desired);
 const float Delta=Actor->GetWorld()?Actor->GetWorld()->GetDeltaSeconds():.016f;
 return FRotator(0,FMath::FixedTurn(Actor->GetActorRotation().Yaw,Desired.Yaw,270.f*Delta),0);
}
float UAelorActionLibrary::DodgeEvadeThreshold(ACharacter* Player)
{
 const UAelorActionSubsystem* A=Player?Player->GetWorld()->GetSubsystem<UAelorActionSubsystem>():nullptr;
 return A && A->Cooldown(TEXT("Dash"))>.75f?.38f:.43f;
}
void UAelorActionLibrary::PrepareDodgeFacing(ACharacter* Player)
{
 if (Player) {const FVector D=AelorAction::Direction(Player,true);Player->SetActorRotation(FRotator(0.f,D.Rotation().Yaw,0.f));}
}
FVector UAelorActionLibrary::DirectionalDodgeVelocity(ACharacter* Player,float Speed) {return AelorAction::Direction(Player,true)*Speed;}
void UAelorActionLibrary::PrepareMeleeMovement(ACharacter* Player)
{
 if (!Player) return;UCharacterMovementComponent* M=Player->GetCharacterMovement();
 if (!M->IsFalling()) M->StopMovementImmediately();
}
float UAelorActionLibrary::MeleeWalkSpeed(ACharacter* Player) {return Player && Player->GetCharacterMovement()->IsFalling()?380.f:0.f;}
float UAelorActionLibrary::MeleeDamage(ACharacter* Player,float BaseDamage)
{
 const UAelorActionSubsystem* A=Player?Player->GetWorld()->GetSubsystem<UAelorActionSubsystem>():nullptr;
 return A && A->RushDamageActive()?BaseDamage*1.6f:BaseDamage;
}

void UAelorActionSubsystem::ClearSkillFX()
{
 if (RushTrail) {RushTrail->EndTrails();RushTrail->DeactivateSystem();RushTrail->DestroyComponent();RushTrail=nullptr;}
 if (SkillWind) {SkillWind->DestroyComponent();SkillWind=nullptr;}
 SkillFXState=0;
}
void UAelorActionSubsystem::UpdateSkillFX(ACharacter* P,int32 State)
{
 const bool Alive=AelorAction::Number(GetWorld()->GetAuthGameMode(),TEXT("PlayerHP"))>0.;
 const int32 Wanted=Alive && (State==10 || (State==1 && RushDamageActive()))?State:0;
 if (Wanted!=SkillFXState) {
  ClearSkillFX();SkillFXState=Wanted;
  if (Wanted==1) {
   UParticleSystem* Template=LoadObject<UParticleSystem>(nullptr,TEXT("/Game/ParagonGrux/FX/Particles/Abilities/Primary/FX/P_MeleeTrails_Regular.P_MeleeTrails_Regular"));
   if (Template) {
    RushTrail=UGameplayStatics::SpawnEmitterAttached(Template,P->GetMesh(),NAME_None,FVector::ZeroVector,FRotator::ZeroRotator,EAttachLocation::KeepRelativeOffset,false);
    if (RushTrail) {RushTrail->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/M_BladeTrail205.M_BladeTrail205")));RushTrail->BeginTrails(TEXT("sword_bottom"),TEXT("sword_top"),ETrailWidthMode_FromCentre,1.25f);}
   }
  }
  if (Wanted) {
   SkillWind=NewObject<UInstancedStaticMeshComponent>(P);P->AddInstanceComponent(SkillWind);SkillWind->SetCollisionEnabled(ECollisionEnabled::NoCollision);SkillWind->SetCastShadow(false);
   SkillWind->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
   SkillWind->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Aelor/Chapters/CH02/Portal/M_LampNetwork46.M_LampNetwork46")));
   SkillWind->RegisterComponent();for (int32 I=0;I<36;++I) SkillWind->AddInstance(FTransform::Identity);
  }
 }
 if (!SkillWind || !Wanted) return;
 const FVector Origin=P->GetActorLocation();const float T=GetWorld()->GetTimeSeconds();
 for (int32 I=0;I<36;++I) {
  FVector A,B;
  if (Wanted==10) {
   const float Angle=T*21.f+(I/12)*2.f*PI/3.f+(I%12)*.09f;
   const float Radius=130.f+(I%12)*2.f;
   A=Origin+FVector(FMath::Cos(Angle)*Radius,FMath::Sin(Angle)*Radius,-35.f+(I/12)*22.f);
   B=Origin+FVector(FMath::Cos(Angle+.085f)*Radius,FMath::Sin(Angle+.085f)*Radius,-35.f+(I/12)*22.f);
  } else {
   const FVector F=P->GetActorForwardVector(),R=P->GetActorRightVector();const float Back=20.f+(I%12)*8.f;
   A=Origin-F*Back+R*((I/12-1)*32.f)+FVector(0,0,-25.f+(I/12)*20.f);
   B=A-F*7.f;
  }
  const float Width=Wanted==10?.028f:.022f;
  SkillWind->UpdateInstanceTransform(I,FTransform(FRotationMatrix::MakeFromZ(B-A).ToQuat(),(A+B)*.5,FVector(Width,Width,(B-A).Size()/100.f)),true,false,true);
 }
 SkillWind->MarkRenderStateDirty();
}
bool UAelorActionLibrary::IsSkillArmored(ACharacter* Player)
{
 if (!Player || AelorAction::Number(Player->GetWorld()->GetAuthGameMode(),TEXT("PlayerHP"))<=0.) return false;
 const int32 State=AelorAction::Number(Player->GetWorld()->GetAuthGameMode(),TEXT("ActionState"));
 const UAelorActionSubsystem* A=Player->GetWorld()->GetSubsystem<UAelorActionSubsystem>();
 return State==10 || (State==1 && A && A->RushDamageActive());
}
float UAelorActionLibrary::MeleeContactTime(ACharacter* Player,float BaseTime)
{
 const UAelorActionSubsystem* A=Player?Player->GetWorld()->GetSubsystem<UAelorActionSubsystem>():nullptr;
 return BaseTime*(A?A->RushContactScale():1.f);
}

bool UAelorActionLibrary::CastRushStrike(UObject* Context) {UAelorActionSubsystem* A=AelorAction::Actions(Context);return A && A->CastSkill(TEXT("RushStrike20261105"));}
bool UAelorActionLibrary::CastSkyfall(UObject* Context) {UAelorActionSubsystem* A=AelorAction::Actions(Context);return A && A->CastSkill(TEXT("Skyfall20261105"));}

FVector UAelorActionLibrary::PatrolDestination(AActor* Actor,FVector Home)
{
 if (!Actor || !Actor->GetWorld()) return Home;
 const uint32 Seed=GetTypeHash(Actor->GetFName())%19;
 const int32 Phase=FMath::FloorToInt((Actor->GetWorld()->GetTimeSeconds()+Seed)/9.f)%4;
 const FVector Points[]={FVector::ZeroVector,FVector(210,40,0),FVector::ZeroVector,FVector(-60,-210,0)};
 return Home+Points[Phase];
}

bool UAelorActionLibrary::SafeDirectApproach(AActor* EnemyActor,FVector Destination)
{
 ACharacter* Enemy=Cast<ACharacter>(EnemyActor);
 if (!Enemy || !Enemy->GetWorld()) return false;
 UWorld* W=Enemy->GetWorld();UCharacterMovementComponent* Move=Enemy->GetCharacterMovement();
 const FVector Here=Enemy->GetActorLocation();FVector Direction=Destination-Here;Direction.Z=0;
 if (Direction.SizeSquared()<10000.f || !Direction.Normalize() || !Move->IsMovingOnGround()) return false;
 FCollisionQueryParams Params(SCENE_QUERY_STAT(AelorDirectApproach),false,Enemy);
 FCollisionObjectQueryParams Objects;Objects.AddObjectTypesToQuery(ECC_WorldStatic);Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
 FHitResult Wall;
 // An absent navigation tile must never turn into movement through a wall.
 if (W->LineTraceSingleByObjectType(Wall,Here+FVector(0,0,40),Destination+FVector(0,0,40),Objects,Params)) return false;
 // A clear centre line does not guarantee that the character fits through a
 // doorway or around a corner. Check the actual capsule over the next step.
 const UCapsuleComponent* Capsule=Enemy->GetCapsuleComponent();
 if (!Capsule) return false;
 const float Step=FMath::Min(110.f,FVector::Dist2D(Here,Destination));
 if (W->SweepSingleByChannel(Wall,Here,Here+Direction*Step,FQuat::Identity,
     Capsule->GetCollisionObjectType(),FCollisionShape::MakeCapsule(
     Capsule->GetScaledCapsuleRadius(),Capsule->GetScaledCapsuleHalfHeight()),
     Params,FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()))) return false;
 const FVector Ahead=Here+Direction*110.f;const float Half=Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
 FHitResult Floor;
 if (!W->LineTraceSingleByObjectType(Floor,Ahead+FVector(0,0,100),Ahead-FVector(0,0,Half+Move->MaxStepHeight+80),Objects,Params)) return false;
 const float FloorChange=Floor.ImpactPoint.Z-(Here.Z-Half);
 if (Floor.ImpactNormal.Z<Move->GetWalkableFloorZ() || FloorChange>Move->MaxStepHeight || FloorChange<-(Move->MaxStepHeight+30.f)) return false;
 Enemy->SetActorRotation(StableEnemyFacing(Enemy,Direction.Rotation()));Enemy->AddMovementInput(Direction,1.f,true);
 return true;
}

FRotator UAelorActionSubsystem::LimitFacing(AActor* Actor,FRotator Desired)
{
 if (!Actor) return Desired;
 if (FacingFrame!=GFrameCounter) {FacingFrame=GFrameCounter;FacingYaw.Reset();}
 const float Start=FacingYaw.FindOrAdd(Actor,Actor->GetActorRotation().Yaw);
 // Commit the facing once a melee attack reaches its contact window. Turning
 // after the visible wind-up would let an enemy track a successful dodge.
 float TurnSpeed=270.f;
 if (int32(AelorAction::Number(Actor,TEXT("ActionState")))==1)
 {
  const float Rate=FMath::Max(.01f,float(AelorAction::Number(Actor,TEXT("AttackRate"))));
  const float Contact=float(AelorAction::Number(Actor,TEXT("HitWindowStart")))/Rate;
  TurnSpeed=AelorAction::Number(Actor,TEXT("ActionTime"))<=Contact?0.f:120.f;
 }
 return FRotator(0,FMath::FixedTurn(Start,Desired.Yaw,TurnSpeed*GetWorld()->GetDeltaSeconds()),0);
}

bool UAelorActionLibrary::IsCombatThreat(AActor* EnemyActor,AActor* PlayerActor,float Range)
{
 if (IsValid(EnemyActor) && FindFProperty<FBoolProperty>(EnemyActor->GetClass(),TEXT("BossStarted")) && !AelorAction::Flag(EnemyActor,TEXT("BossStarted"))) return false;
 return IsValid(EnemyActor) && IsValid(PlayerActor) && EnemyActor!=PlayerActor && !EnemyActor->IsHidden() && EnemyActor->GetActorEnableCollision() && AelorAction::Number(EnemyActor,TEXT("Current HP"))>0. && FVector::DistSquared(EnemyActor->GetActorLocation(),PlayerActor->GetActorLocation())<=FMath::Square(Range);
}
