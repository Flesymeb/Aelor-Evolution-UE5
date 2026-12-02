#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"

class UImage;
class UTextBlock;
class UWidgetTree;

namespace AelorTheme
{
FSlateBrush Art(const TCHAR* Key, bool bSlice, FVector2D Size = FVector2D(64, 64));
UTextBlock* Text(UWidgetTree& Tree, FText Value, float Size,
    FLinearColor Color = FLinearColor(.94f, .88f, .72f), bool bDisplay = false);
UImage* Image(UWidgetTree& Tree, const TCHAR* Key, bool bSlice, FVector2D Size);
}
