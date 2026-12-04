#include "Core/AelorControls.h"
#include "Core/AelorSkills.h"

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
        {TEXT("Pause"), LOCTEXT("Pause", "Pause"), EKeys::P, false},
        {TEXT("Sprint"), LOCTEXT("Sprint", "Sprint"), EKeys::LeftShift},
        {TEXT("SwitchShoulder"), LOCTEXT("SwitchShoulder", "Switch shoulder"), EKeys::C},
        {TEXT("Whirlwind"), AelorSkill(EAelorSkill::Whirlwind).Name, AelorSkill(EAelorSkill::Whirlwind).DefaultKey},
        {TEXT("Cleave"), AelorSkill(EAelorSkill::Cleave).Name, AelorSkill(EAelorSkill::Cleave).DefaultKey},
        {TEXT("Fire"), AelorSkill(EAelorSkill::Fire).Name, AelorSkill(EAelorSkill::Fire).DefaultKey},
        {TEXT("Lightning"), AelorSkill(EAelorSkill::Lightning).Name, AelorSkill(EAelorSkill::Lightning).DefaultKey},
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
    const auto Bindings = Definitions();
    TArray<FKey> Keys;
    Keys.SetNum(Bindings.Num());
    // Reserve saved bindings before filling in defaults for actions added in an update.
    for (int32 Index = 0; Index < Bindings.Num(); ++Index)
    {
        FString Saved;
        GConfig->GetString(Section, Bindings[Index].ConfigName, Saved, GGameUserSettingsIni);
        if (Saved.IsEmpty()) continue;
        const FKey Key{FName(*Saved)};
        if (IsBindableKey(Bindings[Index], Key) && !Keys.Contains(Key)) Keys[Index] = Key;
    }
    for (int32 Index = 0; Index < Bindings.Num(); ++Index)
    {
        const FKey Default = Bindings[Index].DefaultKey;
        if (!Keys[Index].IsValid() && !Keys.Contains(Default)) Keys[Index] = Default;
    }
    for (int32 Index = 0; Index < Bindings.Num(); ++Index)
    {
        if (Keys[Index].IsValid()) continue;
        TArray<FKey> Available;
        EKeys::GetAllKeys(Available);
        Available.Sort([](const FKey& A, const FKey& B) { return A.GetFName().LexicalLess(B.GetFName()); });
        if (const FKey* Free = Available.FindByPredicate([&](const FKey& Candidate)
            { const FString Name = Candidate.GetFName().ToString();
                return Name.Len() == 1 && Name[0] >= TEXT('A') && Name[0] <= TEXT('Z') &&
                    IsBindableKey(Bindings[Index], Candidate) && !Keys.Contains(Candidate); }))
        {
            Keys[Index] = *Free;
        }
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
