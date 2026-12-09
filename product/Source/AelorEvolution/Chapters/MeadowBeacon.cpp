#include "Chapters/Ch02_Meadow.h"

#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
constexpr TCHAR PillarEffectPath[] = TEXT("/Game/Effects/Particles/Environmental/NS_WallPortal.NS_WallPortal");
constexpr TCHAR PillarMeshPath[] = TEXT("/Game/ParagonMinions/FX/Meshes/Beams/SM_Recall_PlasmaBeam.SM_Recall_PlasmaBeam");
constexpr TCHAR PillarLightPath[] = TEXT("/Game/Evolution/FX/M_MeadowPillarLight.M_MeadowPillarLight");
constexpr double PillarHeight = 2200.;
constexpr double PillarWidth = 360.;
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
    if (auto* Flame = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::MeadowLanternFlame))
    {
        GlowingCore->SetStaticMesh(Flame);
        const FBox Bounds = Flame->GetBoundingBox();
        const double Scale = 38. / FMath::Max(1., Bounds.GetSize().Z);
        FlameRestScale = FVector(Scale);
        GlowingCore->SetRelativeLocation(FVector(-Bounds.GetCenter().X * Scale,
            -Bounds.GetCenter().Y * Scale, 4. - Bounds.Min.Z * Scale));
        GlowingCore->SetRelativeScale3D(FlameRestScale);
    }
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
}

void AAelorMeadowBeacon::PrimePillar()
{
    if (!PillarEffect || PillarAssets) return;
    TArray<FSoftObjectPath> Paths = {FSoftObjectPath(PillarEffectPath), FSoftObjectPath(PillarMeshPath),
        FSoftObjectPath(PillarLightPath)};
    PillarAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths),
        FStreamableDelegate::CreateWeakLambda(this, [this]
        {
            if (auto* Effect = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(PillarEffectPath))
            {
#if WITH_EDITOR
                if (Effect->NeedsRequestCompile()) Effect->RequestCompile(false);
#endif
                PillarEffect->SetAsset(Effect);
                // The additive shafts form the column. Keep the donor's sparks and
                // suppress its planar wall and tunnel emitters on this component.
                const FName Sparkle(TEXT("Sparkle"));
                for (const FNiagaraEmitterHandle& Emitter : Effect->GetEmitterHandles())
                    if (Emitter.GetName() != Sparkle)
                        PillarEffect->SetEmitterEnable(Emitter.GetName(), false);
            }
            auto* Mesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(PillarMeshPath);
            auto* Material = AelorArrivalAssets::FindLoaded<UMaterialInterface>(PillarLightPath);
            if (Mesh && Material)
            {
                const FBox Bounds = Mesh->GetBoundingBox();
                const FVector Size = Bounds.GetSize().ComponentMax(FVector(1));
                const int32 AxisIndex = Size.GetMax() == Size.Z ? 2 : Size.GetMax() == Size.X ? 0 : 1;
                FVector Axis = FVector::ZeroVector;
                Axis[AxisIndex] = 1.;
                FVector Scale = FVector(PillarWidth) / Size;
                Scale[AxisIndex] = PillarHeight / Size[AxisIndex];
                const FQuat Upright = FQuat::FindBetweenNormals(Axis, FVector::UpVector);
                for (const double Angle : {0., 2. * UE_PI / 3., 4. * UE_PI / 3.})
                {
                    const FQuat Rotation = FQuat(FVector::UpVector, Angle) * Upright;
                    const FVector Offset = Rotation.RotateVector(Bounds.GetCenter() * Scale);
                    auto* Shaft = NewObject<UStaticMeshComponent>(this);
                    AddInstanceComponent(Shaft);
                    Shaft->SetupAttachment(Solid);
                    Shaft->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    Shaft->SetCanEverAffectNavigation(false);
                    Shaft->SetCastShadow(false);
                    Shaft->SetRelativeTransform(FTransform(Rotation,
                        FVector(0, 0, PillarHeight * .5 - 65.) - Offset, Scale));
                    Shaft->SetStaticMesh(Mesh);
                    Shaft->SetMaterial(0, Material);
                    Shaft->RegisterComponent();
                }
            }
            if (!IsHidden() && BeaconLight->IsVisible()) SetLit(true, false);
        }));
}

void AAelorMeadowBeacon::FlashRouteLight()
{
    BeaconLight->SetVisibility(true);
    BeaconLight->SetIntensity(6200.f);
    GlowingCore->SetRelativeScale3D(FlameRestScale * FVector(1.65, 1.65, 2.15));
    if (RekindleSound) UGameplayStatics::PlaySoundAtLocation(this, RekindleSound, GetActorLocation(), .85f);
    GetWorldTimerManager().SetTimer(RouteLightTimer, this, &AAelorMeadowBeacon::ResetRouteLight, .85f, false);
}

void AAelorMeadowBeacon::ResetRouteLight()
{
    GetWorldTimerManager().ClearTimer(RouteLightTimer);
    BeaconLight->SetIntensity(2450.f);
    GlowingCore->SetRelativeScale3D(FlameRestScale);
    BeaconLight->SetVisibility(GlowingCore->IsVisible());
}

void AAelorMeadowBeacon::ConfigureReward(FName ItemId)
{
    Kind = EOpeningLandmark::MeadowReward;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    UStaticMesh* Pickup = nullptr;
    if (ItemId == FAelorInventory::RuinsWard)
        Pickup = LoadObject<UStaticMesh>(nullptr,
            TEXT("/Game/Environment/Meshes/WarSpoils/SM_Cave_WarSpoils_Shield.SM_Cave_WarSpoils_Shield"));
    else if (ItemId.IsNone() || ItemId == FAelorInventory::HealingDraught)
        Pickup = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::DraughtPickup);
    else if (const auto* Item = FAelorInventory::Find(ItemId); Item && Item->BowMeshPath)
    {
        const FString MeshPath(Item->BowMeshPath);
        const auto ShowBow = [this, MeshPath]()
        {
            auto* Mesh = AelorArrivalAssets::FindLoaded<USkeletalMesh>(*MeshPath);
            if (!Mesh) return;
            auto* Display = NewObject<USkeletalMeshComponent>(this);
            AddInstanceComponent(Display);
            Display->SetupAttachment(Solid);
            Display->SetSkeletalMesh(Mesh);
            Display->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Display->SetCanEverAffectNavigation(false);
            const FBoxSphereBounds Bounds = Mesh->GetBounds();
            const double Scale = 52. / FMath::Max(1., 2. * Bounds.BoxExtent.GetMax());
            Display->SetRelativeScale3D(FVector(Scale));
            Display->SetRelativeLocation(FVector(0, 0, 9.) - Bounds.Origin * Scale);
            Display->RegisterComponent();
        };
        if (AelorArrivalAssets::FindLoaded<USkeletalMesh>(*MeshPath)) ShowBow();
        else UAssetManager::GetStreamableManager().RequestAsyncLoad(FSoftObjectPath(MeshPath),
            FStreamableDelegate::CreateWeakLambda(this, ShowBow));
    }
    if (Pickup)
    {
        Prop->SetStaticMesh(Pickup);
        const FBox Bounds = Pickup->GetBoundingBox();
        const double Scale = 43. / FMath::Max(1., Bounds.Max.Z - Bounds.Min.Z);
        Prop->SetRelativeScale3D(FVector(Scale));
        Prop->SetRelativeLocation(FVector(-Bounds.GetCenter().X * Scale,
            -Bounds.GetCenter().Y * Scale, -20. - Bounds.Min.Z * Scale));
    }
    else Prop->SetVisibility(false);
    GlowingCore->SetRelativeLocation(FVector(0, 0, 24));
    SetLit(true, false);
}

