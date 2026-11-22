#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "LlsMontageUtility.generated.h"

class UAnimMontage;
class UAnimInstance;

UCLASS()
class COMPREHENSIVEGS_API ULlsMontageUtility : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/// Stops all active animation montages that use the specified slot.
	UFUNCTION(BlueprintCallable, Category = "Lls|Montage Utility")
	static void StopMontagesWithSlot(UAnimInstance* AnimationInstance, FName SlotName, float BlendOutDuration = -1.0f);
};
