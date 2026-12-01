#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UAPAgentTypes.generated.h"

UENUM(BlueprintType)
enum class EAgentPIEPhase : uint8
{
    NotPlaying  UMETA(DisplayName="NotPlaying"),
    Starting    UMETA(DisplayName="Starting"),
    Playing     UMETA(DisplayName="Playing"),
    Paused      UMETA(DisplayName="Paused"),
    Ending      UMETA(DisplayName="Ending"),
};

UENUM(BlueprintType)
enum class EAgentLogVerbosity : uint8
{
    NoLogging   = 0,
    Fatal       = 1,
    Error       = 2,
    Warning     = 3,
    Display     = 4,
    Log         = 5,
    Verbose     = 6,
    VeryVerbose = 7,
};

UENUM(BlueprintType)
enum class EAgentMouseButton : uint8
{
    Left, Right, Middle, XButton1, XButton2,
};

UENUM(BlueprintType)
enum class EAgentGamepadButton : uint8
{
    FaceBottom, FaceRight, FaceLeft, FaceTop,
    ShoulderLeft, ShoulderRight,
    TriggerLeft, TriggerRight,
    ThumbLeft, ThumbRight,
    DPadUp, DPadDown, DPadLeft, DPadRight,
    Start, Back, Special,
    LeftStickX, LeftStickY, RightStickX, RightStickY,
};

USTRUCT(BlueprintType)
struct FAgentHelperDescriptor
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") FString Name;
    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") FString Category;
    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") FString Tooltip;
    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") FString PhaseRequirement;
    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") FString ArgSchemaJson;
    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") FString ReturnSchemaJson;
    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") bool    bSupported = true;
    UPROPERTY(BlueprintReadOnly, Category="UnrealAgentPlayer") FString UnsupportedReason;
};

UENUM(BlueprintType)
enum class EAgentXRHand : uint8
{
    Left,
    Right,
};

USTRUCT(BlueprintType)
struct FAgentControllerPose
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadWrite, Category="UnrealAgentPlayer") FVector  Position = FVector::ZeroVector;
    UPROPERTY(BlueprintReadWrite, Category="UnrealAgentPlayer") FRotator Orientation = FRotator::ZeroRotator;
    UPROPERTY(BlueprintReadWrite, Category="UnrealAgentPlayer") bool     bTracked = true;
};
