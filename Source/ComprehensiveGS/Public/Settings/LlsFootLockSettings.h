#pragma once

#include "LlsFootLockSettings.generated.h"

USTRUCT(BlueprintType)
struct COMPREHENSIVEGS_API FLlsFootLockSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	uint8 bAllowFootLock : 1 {true};

	/// Maximum angle by which the vector to the location of the locked foot can differ from the thigh
	/// bone axis. This prevents legs from twisting into a spiral when the character rotates quickly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls", Meta = (ClampMin = 0, ClampMax = 180, ForceUnits = "deg"))
	float ThighAngleLimit{90.0f};

	/// Maximum angle by which the rotation of the locked foot can differ from the desired foot rotation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls", Meta = (ClampMin = 0, ClampMax = 180, ForceUnits = "deg"))
	float FootAngleLimit{40.0f};
};
