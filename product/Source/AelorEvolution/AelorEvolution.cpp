#include "AelorEvolution.h"

#include "AI/NavigationSystemConfig.h"
#include "Core/AelorNavigationSystem.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Modules/ModuleManager.h"

namespace
{
class FAelorEvolutionModule : public FDefaultGameModuleImpl
{
public:
    virtual void StartupModule() override
    {
        NavigationSetup = FWorldDelegates::OnPreWorldInitialization.AddStatic(&ConfigureNavigation);
    }

    virtual void ShutdownModule() override
    {
        FWorldDelegates::OnPreWorldInitialization.Remove(NavigationSetup);
    }

private:
    static void ConfigureNavigation(UWorld* World, const UWorld::InitializationValues)
    {
        if (!World->IsGameWorld() || World->GetNavigationSystem()) return;
        auto* Settings = World->GetWorldSettings();
        auto* Config = Settings ? Settings->GetNavigationSystemConfig() : nullptr;
        if (!Config || Config->NavigationSystemClass != FSoftClassPath(UNavigationSystemV1::StaticClass())) return;

        // Existing maps can serialize the stock class over the project default.
        // Preserve the map's agent configuration before UE creates its system.
        auto* Override = DuplicateObject<UNavigationSystemConfig>(Config, Settings);
        Override->NavigationSystemClass = FSoftClassPath(UAelorNavigationSystem::StaticClass());
        Settings->SetNavigationSystemConfigOverride(Override);
        UE_LOG(LogTemp, Display, TEXT("Aelor: game world navigation override installed world=%s"), *World->GetName());
    }

    FDelegateHandle NavigationSetup;
};
}

IMPLEMENT_PRIMARY_GAME_MODULE(FAelorEvolutionModule, AelorEvolution, "AelorEvolution");
