#include "Chapters/Ch02_Meadow.h"

#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
constexpr TCHAR PillarEffectPath[] = TEXT("/Game/Effects/Particles/Environmental/NS_WallPortal.NS_WallPortal");
constexpr TCHAR PillarBeamPath[] = TEXT("/Game/ParagonMinions/FX/Materials/Flares/M_PortalStone_PlasmaBeam.M_PortalStone_PlasmaBeam");
constexpr TCHAR ShaftMeshPath[] = TEXT("/Game/ParagonMinions/FX/Meshes/Beams/SM_Recall_PlasmaBeam.SM_Recall_PlasmaBeam");
constexpr float PillarHeight = 1450.f;
constexpr float PillarWidth = 305.f;
}

AAelorMeadowBeacon::AAelorMeadowBeacon()
{
    Kind = EOpeningLandmark::MeadowBeacon;
    Solid->SetCapsuleSize(46.f, 76.f);
    Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GlowingCore = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LanternFlame"));
    GlowingCore->SetupAttachment(Solid);
    GlowingCore->SetRelativeLocation(FVector(0, 0, 12));
    GlowingCore->SetRelativeScale3D(FVector(.15f, .15f, .22f));
    GlowingCore->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GlowingCore->SetVisibility(false);
    BeaconLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("RekindledLight"));
    BeaconLight->SetupAttachment(GlowingCore);
    BeaconLight->SetAbsolute(false, false, true);
    BeaconLight->SetLightColor(FLinearColor(1.f, .54f, .17f));
    BeaconLight->SetIntensity(2450.f);
    BeaconLight->SetAttenuationRadius(650.f);
    BeaconLight->SetCastShadows(false);
    BeaconLight->SetVisibility(false);
}

void AAelorMeadowBeacon::BeginPlay()
{
    Super::BeginPlay();
    if (auto* Mesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconLantern))
    {
        Prop->SetStaticMesh(Mesh);
        const auto Bounds = Mesh->GetBoundingBox();
        const double Scale = 146. / FMath::Max(1., Bounds.Max.Z - Bounds.Min.Z);
        Prop->SetRelativeScale3D(FVector(Scale));
        Prop->SetRelativeLocation(FVector(-Bounds.GetCenter().X * Scale,
            -Bounds.GetCenter().Y * Scale, -76. - Bounds.Min.Z * Scale));
    }
    GlowingCore->SetStaticMesh(AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconCore));
    GlowingCore->SetMaterial(0, AelorArrivalAssets::FindLoaded<UMaterialInterface>(AelorArrivalAssets::BeaconGlow));
    RekindleSound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::BeaconChime);
}

void AAelorMeadowBeacon::SetLit(bool bLit, bool bPresent)
{
    GlowingCore->SetVisibility(bLit && Kind != EOpeningLandmark::MeadowPillar);
    BeaconLight->SetVisibility(bLit);
    if (PillarEffect)
    {
        if (bLit)
        {
            PrimePillar();
            if (PillarEffect->GetAsset() && !PillarEffect->IsActive()) PillarEffect->Activate();
        }
        else PillarEffect->DeactivateImmediate();
        PillarShaft->SetVisibility(bLit && PillarShaft->GetStaticMesh() != nullptr);
    }
    if (bPresent && bLit && RekindleSound) UGameplayStatics::PlaySoundAtLocation(this, RekindleSound, GetActorLocation());
}

void AAelorMeadowBeacon::ConfigurePillar()
{
    Kind = EOpeningLandmark::MeadowPillar;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Prop->SetVisibility(false);
    GlowingCore->SetVisibility(false);
    BeaconLight->SetRelativeLocation(FVector(0, 0, 105));
    BeaconLight->SetIntensity(3800.f);
    BeaconLight->SetAttenuationRadius(1000.f);
    PillarEffect = NewObject<UNiagaraComponent>(this);
    PillarEffect->SetupAttachment(Solid);
    PillarEffect->SetAutoActivate(false);
    PillarEffect->SetRelativeLocation(FVector(0, 0, 30));
    PillarEffect->SetRelativeScale3D(FVector(.8, .8, .8));
    PillarEffect->SetSystemFixedBounds(FBox(FVector(-500, -500, -500), FVector(500, 500, 500)));
    PillarEffect->RegisterComponent();
    PillarShaft = NewObject<UStaticMeshComponent>(this);
    PillarShaft->SetupAttachment(Solid);
    PillarShaft->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PillarShaft->SetCanEverAffectNavigation(false);
    PillarShaft->SetCastShadow(false);
    PillarShaft->SetVisibility(false);
    PillarShaft->RegisterComponent();
}

void AAelorMeadowBeacon::PrimePillar()
{
    if (!PillarEffect || PillarAssets) return;
    TArray<FSoftObjectPath> Paths = {FSoftObjectPath(PillarEffectPath), FSoftObjectPath(PillarBeamPath),
        FSoftObjectPath(ShaftMeshPath)};
    PillarAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths),
        FStreamableDelegate::CreateWeakLambda(this, [this]
        {
            if (auto* Effect = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(PillarEffectPath))
            {
#if WITH_EDITOR
                if (Effect->NeedsRequestCompile()) Effect->RequestCompile(false);
#endif
                PillarEffect->SetAsset(Effect);
            }
            auto* Mesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(ShaftMeshPath);
            auto* Material = AelorArrivalAssets::FindLoaded<UMaterialInterface>(PillarBeamPath);
            if (Mesh && Material)
            {
                const FBox Bounds = Mesh->GetBoundingBox();
                const FVector Size = Bounds.GetSize().ComponentMax(FVector(1));
                const int32 LengthAxis = Size.GetMax() == Size.Z ? 2 : Size.GetMax() == Size.X ? 0 : 1;
                FVector Axis = FVector::ZeroVector;
                Axis[LengthAxis] = 1.;
                FVector Scale = FVector(PillarWidth) / Size;
                Scale[LengthAxis] = PillarHeight / Size[LengthAxis];
                const FQuat Upright = FQuat::FindBetweenNormals(Axis, FVector::UpVector);
                const FVector CenterOffset = Upright.RotateVector(Bounds.GetCenter() * Scale);
                PillarShaft->SetRelativeTransform(FTransform(Upright,
                    FVector(0, 0, PillarHeight * .5 - 65.) - CenterOffset, Scale));
                PillarShaft->SetStaticMesh(Mesh);
                PillarShaft->SetMaterial(0, Material);
            }
            if (!IsHidden() && BeaconLight->IsVisible()) SetLit(true, false);
        }));
}

void AAelorMeadowBeacon::FlashRouteLight()
{
    BeaconLight->SetVisibility(true);
    BeaconLight->SetIntensity(6200.f);
    GlowingCore->SetRelativeScale3D(FVector(.22, .22, .35));
    if (RekindleSound) UGameplayStatics::PlaySoundAtLocation(this, RekindleSound, GetActorLocation(), .85f);
    GetWorldTimerManager().SetTimer(RouteLightTimer, this, &AAelorMeadowBeacon::ResetRouteLight, .85f, false);
}

void AAelorMeadowBeacon::ResetRouteLight()
{
    GetWorldTimerManager().ClearTimer(RouteLightTimer);
    BeaconLight->SetIntensity(2450.f);
    GlowingCore->SetRelativeScale3D(FVector(.15, .15, .22));
    BeaconLight->SetVisibility(GlowingCore->IsVisible());
}

void AAelorMeadowBeacon::ConfigureReward()
{
    Kind = EOpeningLandmark::MeadowReward;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if (auto* Bottle = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::DraughtPickup))
    {
        Prop->SetStaticMesh(Bottle);
        const FBox Bounds = Bottle->GetBoundingBox();
        const double Scale = 43. / FMath::Max(1., Bounds.Max.Z - Bounds.Min.Z);
        Prop->SetRelativeScale3D(FVector(Scale));
        Prop->SetRelativeLocation(FVector(-Bounds.GetCenter().X * Scale,
            -Bounds.GetCenter().Y * Scale, -20. - Bounds.Min.Z * Scale));
    }
    else Prop->SetVisibility(false);
    GlowingCore->SetRelativeLocation(FVector(0, 0, 24));
    SetLit(true, false);
}

