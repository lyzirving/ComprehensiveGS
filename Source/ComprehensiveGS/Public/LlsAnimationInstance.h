#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"

#include "State/LlsLocomotionAnimationState.h"
#include "State/LlsPoseState.h"
#include "State/LlsViewAnimationState.h"
#include "State/LlsStandingState.h"
#include "State/LlsMovementBaseState.h"
#include "State/LlsGroundedState.h"
#include "State/LlsFeetState.h"
#include "State/LlsLeanState.h"
#include "State/LlsTransitionsState.h"
#include "Utility/LlsGameplayTags.h"

#include "LlsAnimationInstance.generated.h"

class ULlsLinkedAnimationInstance;
class ALlsCharacter;
class ULlsAnimationInstanceSettings;

UCLASS()
class COMPREHENSIVEGS_API ULlsAnimationInstance : public UAnimInstance
{
	GENERATED_BODY()

	friend ULlsLinkedAnimationInstance;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Settings")
	TObjectPtr<ULlsAnimationInstanceSettings> Settings;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	TObjectPtr<ALlsCharacter> Character;

	/// Indicates that the animation instance has not been updated in a long time, so
	/// its current state may not be correct (such as foot location used in foot lock).
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	uint8 bPendingUpdate : 1 {true};

	/// Time of the last teleportation event.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient, Meta = (ClampMin = 0))
	double TeleportedTime{0.0f};

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsLocomotionAnimationState LocomotionState;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsLeanState LeanState;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsViewAnimationState ViewState;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsMovementBaseState MovementBase;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsPoseState PoseState;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsGroundedState GroundedState;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsStandingState StandingState;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsFeetState FeetState;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FGameplayTag RotationMode{LlsRotationModeTags::ViewDirection};

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FGameplayTag LocomotionMode{LlsLocomotionModeTags::Grounded};

	// The gait the character is *actually* in, derived from the real movement speed.
	// It can lag behind MaxAllowedGait while the character accelerates or decelerates.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FGameplayTag Gait{LlsGaitTags::Walking};

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FGameplayTag Stance{LlsStanceTags::Standing};

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State", Transient)
	FLlsTransitionsState TransitionsState;

public:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	
	virtual void NativeInitializeAnimation() override;

	virtual void NativeUpdateAnimation(float DeltaTime) override;

	virtual void NativeThreadSafeUpdateAnimation(float DeltaTime) override;

	virtual void NativePostUpdateAnimation();

public:
	UFUNCTION(BlueprintCallable, Category = "Lls|Animation Instance", Meta = (BlueprintThreadSafe))
	void PlayTransitionAnimation(UAnimSequenceBase* Sequence, float BlendInDuration = 0.2f, float BlendOutDuration = 0.2f,
	                             float PlayRate = 1.0f, float StartTime = 0.0f, bool bFromStandingIdleOnly = false);

	UFUNCTION(BlueprintCallable, Category = "Lls|Animation Instance", Meta = (BlueprintThreadSafe))
	void StopTransitionAnimations(float BlendOutDuration = -1.0f);

	UFUNCTION(BlueprintPure, Category = "Lls|Animation Instance", Meta = (BlueprintThreadSafe))
	FVector GetFootFinalLocation(bool bLeft) const;

	UFUNCTION(BlueprintPure, Category = "Lls|Animation Instance", Meta = (BlueprintThreadSafe))
	FRotator GetFootFinalRotation(bool bLeft) const;

public:
	void MarkPendingUpdate();
	void MarkTeleported();

protected:
	UFUNCTION(BlueprintCallable, Category = "Lls|Animation Instance", Meta = (BlueprintThreadSafe))
	void SetHipsDirection(ELlsHipsDirection NewHipsDirection);

private:	
	void PlayQueuedTransitionAnimation();

	void StopQueuedTransitionAnimations();

	void RefreshViewOnGameThread();

	void RefreshLocomotionOnGameThread();
	
	void RefreshFeetOnGameThread();

	void RefreshPose();

	void RefreshStandingMovement();

	void RefreshGroundedMovement();

	void RefreshMovementDirection(float VelocityYawAngleViewSpace);

	void RefreshRotationYawOffsets(float VelocityYawAngleViewSpace);

	void RefreshGrounded();

	void RefreshVelocityBlend();

	void RefreshGroundedLean();

	void RefreshFeet(float DeltaTime);

	void ProcessFootLockTeleport(const FLlsFootUpdateContext& Context) const;

	void RefreshFootLock(const FLlsFootUpdateContext& Context) const;

	void ConstrainFootLock(FLlsFootState& FootState) const;

	FVector2f GetAccelerationAmount() const;

	FVector3f GetVelocity() const;

	void DrawFootLockDebug();
};

inline void ULlsAnimationInstance::SetHipsDirection(ELlsHipsDirection NewHipsDirection)
{
	GroundedState.HipsDirection = NewHipsDirection;
}

inline void ULlsAnimationInstance::MarkPendingUpdate()
{
	bPendingUpdate |= true;
}

inline void ULlsAnimationInstance::MarkTeleported()
{
	TeleportedTime = GetWorld()->GetTimeSeconds();
}
