#include "Core/AelorControls.h"

#include "Misc/ConfigCacheIni.h"

#define LOCTEXT_NAMESPACE "AelorControls"

namespace
{
constexpr TCHAR Section[] = TEXT("Aelor.Controls");
}

TConstArrayView<AelorControls::FBinding> AelorControls::Definitions()
{
    static const FBinding Bindings[] = {
        {TEXT("MoveForward"), LOCTEXT("Forward", "Move forward"), EKeys::W},
        {TEXT("MoveBack"), LOCTEXT("Back", "Move backward"), EKeys::S},
        {TEXT("MoveLeft"), LOCTEXT("Left", "Move left"), EKeys::A},
        {TEXT("MoveRight"), LOCTEXT("Right", "Move right"), EKeys::D},
        {TEXT("Jump"), LOCTEXT("Jump", "Jump"), EKeys::SpaceBar},
        {TEXT("Dodge"), LOCTEXT("Dodge", "Dodge"), EKeys::LeftAlt},
        {TEXT("Interact"), LOCTEXT("Interact", "Interact"), EKeys::E},
        {TEXT("OldLamp"), LOCTEXT("OldLamp", "Reveal with Old Lamp"), EKeys::F},
        {TEXT("Attack"), LOCTEXT("Attack", "Sword attack / draw bow"), EKeys::LeftMouseButton},
        {TEXT("GuardAim"), LOCTEXT("GuardAim", "Guard / aim bow"), EKeys::RightMouseButton},
        {TEXT("Weapon"), LOCTEXT("Weapon", "Switch weapon"), EKeys::Two},
        {TEXT("Pierce"), LOCTEXT("Pierce", "Precision Pierce"), EKeys::Q},
        {TEXT("QuickItem"), LOCTEXT("QuickItem", "Use quick item"), EKeys::Four},
        {TEXT("Inventory"), LOCTEXT("Inventory", "Pack"), EKeys::I, false},
        {TEXT("Skills"), LOCTEXT("Skills", "Skills"), EKeys::K, false},
        {TEXT("Pause"), LOCTEXT("Pause", "Pause"), EKeys::P, false}
    };
    return MakeArrayView(Bindings);
}

bool AelorControls::IsBindableKey(const FBinding& Binding, const FKey& Key)
{
    if (!Key.IsValid() || !Key.IsBindableInBlueprints() || Key.IsAnalog() || Key.IsGamepadKey() ||
        Key.IsTouch() || Key.IsGesture() || (Key.IsMouseButton() && !Binding.bAllowsMouse))
        return false;
    return Key != EKeys::Escape && Key != EKeys::Enter && Key != EKeys::Tab &&
        Key != EKeys::Up && Key != EKeys::Down && Key != EKeys::Left && Key != EKeys::Right;
}

TArray<FKey> AelorControls::Defaults()
{
    TArray<FKey> Keys;
    for (const FBinding& Binding : Definitions()) Keys.Add(Binding.DefaultKey);
    return Keys;
}

TArray<FKey> AelorControls::Load()
{
    TArray<FKey> Keys;
    for (const FBinding& Binding : Definitions())
    {
        FString Saved;
        GConfig->GetString(Section, Binding.ConfigName, Saved, GGameUserSettingsIni);
        const FKey Key = Saved.IsEmpty() ? Binding.DefaultKey : FKey(FName(*Saved));
        if (!IsBindableKey(Binding, Key) || Keys.Contains(Key)) return Defaults();
        Keys.Add(Key);
    }
    return Keys;
}

void AelorControls::Save(const TArray<FKey>& Keys)
{
    const auto Bindings = Definitions();
    for (int32 Index = 0; Index < Bindings.Num(); ++Index)
        GConfig->SetString(Section, Bindings[Index].ConfigName, *Keys[Index].GetFName().ToString(), GGameUserSettingsIni);
    GConfig->Flush(false, GGameUserSettingsIni);
}

FKey AelorControls::GetKey(const FKey& DefaultKey)
{
    const int32 Index = Definitions().IndexOfByPredicate(
        [&DefaultKey](const FBinding& Binding) { return Binding.DefaultKey == DefaultKey; });
    return Index == INDEX_NONE ? DefaultKey : Load()[Index];
}
