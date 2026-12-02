#pragma once

#include "LlsFeetState.generated.h"

USTRUCT(BlueprintType)
struct COMPREHENSIVEGS_API FLlsFootState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls", Meta = (ClampMin = 0, ClampMax = 1))
	float LockAmount{0.0f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FVector3f ThighAxisPelvisSpace{ForceInit};

	// Value is assgined in game thread from skeleton in RefreshFeetOnGameThread().
	// It is the animation's ideal position.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FVector TargetLocationWorldSpace{ForceInit};

	// Value is assgined in game thread from skeleton in RefreshFeetOnGameThread().
	// It is the animation's ideal rotation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FQuat TargetRotationWorldSpace{ForceInit};

	// Value is assgined in work thread by RefreshFeet().
	// It is the ideal lock position.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FVector LockLocationWorldSpace{ForceInit};

	// Value is assgined in work thread by RefreshFeet().
	// It is the ideal lock rotation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FQuat LockRotationWorldSpace{ForceInit};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FVector3f LockLocationMovementBaseSpace{ForceInit};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FQuat4f LockRotationMovementBaseSpace{ForceInit};

	// Used as authority when teleporting.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FVector3f LockLocation{ForceInit};

	// Used as authority when teleporting.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FQuat4f LockRotation{ForceInit};

	// Foot's actual position in component space,  and will be assgined to ControlRig.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FVector3f FinalLocation{ForceInit};

	// Foot's actual rotation in component space,  and will be assgined to ControlRig.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FQuat4f FinalRotation{ForceInit};
};

USTRUCT(BlueprintType)
struct COMPREHENSIVEGS_API FLlsFeetState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FQuat4f PelvisRotation{ForceInit};

	/// Indicates whether a foot is planted or about to be planted during a stop.
	/// A value >= 0.5 means the foot is planted, and a value < 0.5 means the foot is still in the air.
	/// It also determines which foot is planted (or about to be planted). 
	/// Positive values indicate that the right foot is planted and negative values indicate that the left foot is planted.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls", Meta = (ClampMin = -1, ClampMax = 1))
	float FootPlantedAmount{0.0f};

	// when value is 1.0, it means the feet are crossed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls", Meta = (ClampMin = 0, ClampMax = 1))
	float FeetCrossingAmount{0.0f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	uint8 bValid : 1 {false};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	uint8 bBecameValid : 1 {false};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FLlsFootState Left{
		.ThighAxisPelvisSpace = -FVector3f::ZAxisVector
	};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lls")
	FLlsFootState Right{
		.ThighAxisPelvisSpace = FVector3f::ZAxisVector
	};
};

struct COMPREHENSIVEGS_API FLlsFootUpdateContext
{
	FTransform ComponentTransform;

	FTransform ComponentTransformInverse;

	FLlsFootState* FootState{nullptr};

	float IkAmount{0.0f};

	float LockAmount{0.0f};

	float DeltaTime{0.0f};
};
