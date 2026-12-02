#include "LlsAnimationInstance.h"
#include "CoreGlobals.h"
#include "LlsCharacter.h"
#include "LlsCharacterMovementComponent.h"
#include "LlsAnimationInstanceProxy.h"

#include "Logging/LogMacros.h"
#include "Logging/LogVerbosity.h"

#include "Utility/LlsConstants.h"
#include "Utility/LlsMath.h"
#include "Utility/LlsGameplayTags.h"
#include "Utility/LlsPrivateMemberAccessor.h"
#include "Utility/VectorExtension.h"
#include "Utility/LlsMontageUtility.h"

#include "Settings/LlsAnimationInstanceSettings.h"

#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimInstanceProxy.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Math/SpringMath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LlsAnimationInstance)

LLS_DEFINE_PRIVATE_MEMBER_ACCESSOR(LlsGetAnimationCurvesAccessor, &FAnimInstanceProxy::GetAnimationCurves,
                                   const TMap<FName, float>& (FAnimInstanceProxy::*)(EAnimCurveType) const)

FAnimInstanceProxy* ULlsAnimationInstance::CreateAnimInstanceProxy()
{
	return new FLlsAnimationInstanceProxy(this);
}

void ULlsAnimationInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();

    Character = Cast<ALlsCharacter>(TryGetPawnOwner());

	const auto* Mesh{GetSkelMeshComponent()};

	if (IsValid(Mesh) && IsValid(Mesh->GetSkinnedAsset()))
	{
		const auto& ReferenceSkeleton{Mesh->GetSkinnedAsset()->GetRefSkeleton()};
		const auto PelvisBoneIndex{ReferenceSkeleton.FindBoneIndex(ULlsConstants::PelvisBoneName())};

		static const auto GetThighAxis{
			[](const FReferenceSkeleton& ReferenceSkeleton, const FName FootBoneName,
			   const int32 PelvisBoneIndex, FVector3f& ThighAxisPelvisSpace)
			{
				auto ParentBoneIndex{ReferenceSkeleton.FindBoneIndex(FootBoneName)};
				if (ParentBoneIndex < 0)
				{
					return;
				}

				while (true)
				{
					const auto NextParentBoneIndex{ReferenceSkeleton.GetParentIndex(ParentBoneIndex)};
					if (NextParentBoneIndex <= 0)
					{
						return;
					}

					if (NextParentBoneIndex == PelvisBoneIndex)
					{
						break;
					}

					ParentBoneIndex = NextParentBoneIndex;
				}

				const auto& ThighTransform{ReferenceSkeleton.GetRefBonePose()[ParentBoneIndex]};

				ThighAxisPelvisSpace = FVector3f{ThighTransform.GetLocation()};
				ThighAxisPelvisSpace.Normalize();
			}
		};

		GetThighAxis(ReferenceSkeleton, ULlsConstants::FootLeftBoneName(), PelvisBoneIndex, FeetState.Left.ThighAxisPelvisSpace);
		GetThighAxis(ReferenceSkeleton, ULlsConstants::FootRightBoneName(), PelvisBoneIndex, FeetState.Right.ThighAxisPelvisSpace);
	}
}

void ULlsAnimationInstance::NativeUpdateAnimation(float DeltaTime)
{
    Super::NativeUpdateAnimation(DeltaTime);

    if (!IsValid(Settings) || !IsValid(Character))
	{
		return;
	}

    Gait = Character->GetGait();

	RefreshViewOnGameThread();
    RefreshLocomotionOnGameThread();
	RefreshFeetOnGameThread();
}

void ULlsAnimationInstance::PlayQueuedTransitionAnimation()
{
	check(IsInGameThread())

	if (TransitionsState.bStopTransitionsQueued || !IsValid(TransitionsState.QueuedTransitionSequence))
	{
		return;
	}

	PlaySlotAnimationAsDynamicMontage(TransitionsState.QueuedTransitionSequence, ULlsConstants::TransitionSlotName(),
	                                  TransitionsState.QueuedTransitionBlendInDuration, TransitionsState.QueuedTransitionBlendOutDuration,
	                                  TransitionsState.QueuedTransitionPlayRate, 1, 0.0f, TransitionsState.QueuedTransitionStartTime);

	TransitionsState.QueuedTransitionSequence = nullptr;
	TransitionsState.QueuedTransitionBlendInDuration = 0.0f;
	TransitionsState.QueuedTransitionBlendOutDuration = 0.0f;
	TransitionsState.QueuedTransitionPlayRate = 1.0f;
	TransitionsState.QueuedTransitionStartTime = 0.0f;
}

void ULlsAnimationInstance::StopQueuedTransitionAnimations()
{
	check(IsInGameThread())

	if (!TransitionsState.bStopTransitionsQueued)
	{
		return;
	}

	ULlsMontageUtility::StopMontagesWithSlot(this, ULlsConstants::TransitionSlotName(),
	                                         TransitionsState.QueuedStopTransitionsBlendOutDuration);

	TransitionsState.bStopTransitionsQueued = false;
	TransitionsState.QueuedStopTransitionsBlendOutDuration = -1.0f;
}

void ULlsAnimationInstance::RefreshViewOnGameThread()
{
	check(IsInGameThread());
	const auto& View = Character->GetViewState();

	ViewState.RotationWorldSpace = View.Rotation;
	ViewState.YawSpeed = View.YawSpeed;
}

void ULlsAnimationInstance::RefreshLocomotionOnGameThread()
{
    check(IsInGameThread())

    const auto DeltaTime{GetDeltaSeconds()};
	const auto bCanCalculateRateOfChange{!bPendingUpdate && DeltaTime > UE_SMALL_NUMBER};

    const auto& Locomotion{Character->GetLocomotionState()};

    LocomotionState.bHasInput = Locomotion.bHasInput;
	LocomotionState.InputYawAngleWorldSpace = Locomotion.InputYawAngle;

    const auto PreviousVelocity{
		MovementBase.bHasRelativeRotation
			? MovementBase.DeltaRotation.RotateVector(LocomotionState.VelocityWorldSpace)
			: LocomotionState.VelocityWorldSpace
	};

    LocomotionState.Speed = Locomotion.Speed;
	LocomotionState.VelocityWorldSpace = Locomotion.Velocity;
	LocomotionState.VelocityYawAngleWorldSpace = Locomotion.VelocityYawAngle;

    LocomotionState.AccelerationWorldSpace = bCanCalculateRateOfChange
		                                         ? (LocomotionState.VelocityWorldSpace - PreviousVelocity) / DeltaTime
		                                         : FVector::ZeroVector;

    const auto* Movement{Character->GetCharacterMovement()};

    LocomotionState.MaxAcceleration = Movement->GetMaxAcceleration();
	LocomotionState.MaxBrakingDeceleration = Movement->GetMaxBrakingDeceleration();
	LocomotionState.WalkableFloorAngleCos = Movement->GetWalkableFloorZ();

    LocomotionState.bMoving = Locomotion.bMoving;

    LocomotionState.bMovingSmooth = (Locomotion.bHasInput && Locomotion.bHasVelocity) ||
                                    LocomotionState.Speed > Settings->General.MovingSmoothSpeedThreshold;

    LocomotionState.TargetYawAngleWorldSpace = Locomotion.TargetYawAngle;

    auto PreviousYawAngle{LocomotionState.RotationWorldSpace.Yaw};

	if (MovementBase.bHasRelativeRotation)
	{
		// Offset the angle to keep it in the movement base space.
		PreviousYawAngle = FMath::UnwindDegrees(UE_REAL_TO_FLOAT(PreviousYawAngle + MovementBase.DeltaRotation.Yaw));
	}

    const auto& Proxy{GetProxyOnGameThread<FAnimInstanceProxy>()};
	const auto& ActorTransform{Proxy.GetActorTransform()};
	const auto& ComponentTransformActorSpace{Proxy.GetComponentRelativeTransform()};

    LocomotionState.LocationWorldSpace = ActorTransform.GetLocation();
	LocomotionState.RotationWorldSpace = ActorTransform.Rotator();
	LocomotionState.RotationQuaternionWorldSpace = ActorTransform.GetRotation();

    LocomotionState.YawVelocityWorldSpace = bCanCalculateRateOfChange
		                                        ? FMath::UnwindDegrees(UE_REAL_TO_FLOAT(
			                                          LocomotionState.RotationWorldSpace.Yaw - PreviousYawAngle)) / DeltaTime
		                                        : 0.0f;

	LocomotionState.ScaleWorldSpace = UE_REAL_TO_FLOAT(Proxy.GetComponentTransform().GetScale3D().Z);

    const auto* Capsule{Character->GetCapsuleComponent()};

	LocomotionState.CapsuleRadius = Capsule->GetScaledCapsuleRadius();
	LocomotionState.CapsuleHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
}

void ULlsAnimationInstance::RefreshFeetOnGameThread()
{
	check(IsInGameThread());

	const auto* Mesh{GetSkelMeshComponent()};
	const auto PelvisTransform{Mesh->GetSocketTransform(ULlsConstants::PelvisBoneName(), RTS_Component)};

	if (bPendingUpdate)
	{
		FeetState.bValid = false;
		FeetState.bBecameValid = false;
	}
	else if (!FeetState.bValid)
	{
		// USkinnedMeshComponent::GetSocketTransform() can return an invalid transform in some cases, so we need to check this.
		// Ideally, we should use USkinnedMeshComponent.::bHasValidBoneTransform here instead, but it can't be accessed.
		// TODO Wait for https://github.com/EpicGames/UnrealEngine/pull/14322 to be merged into the engine.

		if (PelvisTransform.EqualsNoScale(FTransform::Identity))
		{
			return;
		}

		FeetState.bValid = true;
		FeetState.bBecameValid = true;
	}
	else
	{
		FeetState.bBecameValid = false;
	}

	FeetState.PelvisRotation = FQuat4f{PelvisTransform.GetRotation()};

	const auto FootLeftTargetTransform{
		Mesh->GetSocketTransform(Settings->General.bUseFootIkBones
			                         ? ULlsConstants::FootLeftIkBoneName()
			                         : ULlsConstants::FootLeftVirtualBoneName())
	};

	FeetState.Left.TargetLocationWorldSpace = FootLeftTargetTransform.GetLocation();
	FeetState.Left.TargetRotationWorldSpace = FootLeftTargetTransform.GetRotation();

	const auto FootRightTargetTransform{
		Mesh->GetSocketTransform(Settings->General.bUseFootIkBones
			                         ? ULlsConstants::FootRightIkBoneName()
			                         : ULlsConstants::FootRightVirtualBoneName())
	};

	FeetState.Right.TargetLocationWorldSpace = FootRightTargetTransform.GetLocation();
	FeetState.Right.TargetRotationWorldSpace = FootRightTargetTransform.GetRotation();
}

void ULlsAnimationInstance::NativeThreadSafeUpdateAnimation(float DeltaTime)
{
    Super::NativeThreadSafeUpdateAnimation(DeltaTime);

    if (!IsValid(Settings) || !IsValid(Character))
    {
        return;
    }

	RefreshPose();
	RefreshStandingMovement();
	RefreshGroundedMovement();
	RefreshFeet(DeltaTime);

	RefreshGrounded();
}

void ULlsAnimationInstance::NativePostUpdateAnimation()
{	
	if (!IsValid(Settings) || !IsValid(Character))
	{
		return;
	}

	PlayQueuedTransitionAnimation();
	StopQueuedTransitionAnimations();

	// Reset bPendingUpdate only when all components have been registered to
	// ensure that all data the animation instance depends on is up to date.

	bPendingUpdate = !Character->HasActorRegisteredAllComponents();

	DrawFootLockDebug();
}

void ULlsAnimationInstance::PlayTransitionAnimation(UAnimSequenceBase *Sequence, float BlendInDuration, 
	float BlendOutDuration, float PlayRate, float StartTime, bool bFromStandingIdleOnly)
{
	if (bFromStandingIdleOnly && (LocomotionState.bMoving || Stance != LlsStanceTags::Standing))
	{
		return;
	}

	// Animation montages can't be played in the worker thread, so queue them up to play later in the game thread.

	TransitionsState.QueuedTransitionSequence = Sequence;
	TransitionsState.QueuedTransitionBlendInDuration = BlendInDuration;
	TransitionsState.QueuedTransitionBlendOutDuration = BlendOutDuration;
	TransitionsState.QueuedTransitionPlayRate = PlayRate;
	TransitionsState.QueuedTransitionStartTime = StartTime;

	if (IsInGameThread())
	{
		PlayQueuedTransitionAnimation();
	}
}

void ULlsAnimationInstance::StopTransitionAnimations(float BlendOutDuration)
{
	TransitionsState.bStopTransitionsQueued = true;
	TransitionsState.QueuedStopTransitionsBlendOutDuration = BlendOutDuration;

	if (IsInGameThread())
	{
		StopQueuedTransitionAnimations();
	}
}

FVector ULlsAnimationInstance::GetFootFinalLocation(bool bLeft) const
{
	return FVector{bLeft ? FeetState.Left.FinalLocation : FeetState.Right.FinalLocation};
}

FRotator ULlsAnimationInstance::GetFootFinalRotation(bool bLeft) const
{
	return FRotator{FQuat{bLeft ? FeetState.Left.FinalRotation : FeetState.Right.FinalRotation}};
}

void ULlsAnimationInstance::RefreshPose()
{       
	// RefreshPose is called on Work thread, so we have to use GetProxyOnAnyThread.
	const auto& AnimationCurves{
		LlsGetAnimationCurvesAccessor::Access(GetProxyOnAnyThread<FAnimInstanceProxy>(), EAnimCurveType::AttributeCurve)
	};
	
    static const auto GetCurveValue{
		[](const TMap<FName, float>& Curves, const FName CurveName, float DefaultValue = 0.f) -> float
		{
			const auto* Value{Curves.Find(CurveName)};

			return Value != nullptr ? *Value : DefaultValue;
		}
	};

	PoseState.GroundedAmount = GetCurveValue(AnimationCurves, ULlsConstants::PoseGroundedCurveName());
	PoseState.InAirAmount = GetCurveValue(AnimationCurves, ULlsConstants::PoseInAirCurveName());

	PoseState.StandingAmount = GetCurveValue(AnimationCurves, ULlsConstants::PoseStandingCurveName());
	PoseState.CrouchingAmount = GetCurveValue(AnimationCurves, ULlsConstants::PoseCrouchingCurveName());

	PoseState.MovingAmount = GetCurveValue(AnimationCurves, ULlsConstants::PoseMovingCurveName());

	PoseState.GaitAmount = FMath::Clamp(GetCurveValue(AnimationCurves, ULlsConstants::PoseGaitCurveName()), 0.0f, 3.0f);
	PoseState.GaitWalkingAmount = ULlsMath::Clamp01(PoseState.GaitAmount);
	PoseState.GaitRunningAmount = ULlsMath::Clamp01(PoseState.GaitAmount - 1.0f);
	PoseState.GaitSprintingAmount = ULlsMath::Clamp01(PoseState.GaitAmount - 2.0f);

	// Use the grounded pose curve value to "unweight" the gait pose curve. This is used to
	// instantly get the full gait value from the very beginning of transitions to grounded states.

	PoseState.UnweightedGaitAmount = PoseState.GroundedAmount > UE_SMALL_NUMBER
		                                 ? PoseState.GaitAmount / PoseState.GroundedAmount
		                                 : PoseState.GaitAmount;
	
	PoseState.UnweightedGaitWalkingAmount = ULlsMath::Clamp01(PoseState.UnweightedGaitAmount);
	PoseState.UnweightedGaitRunningAmount = ULlsMath::Clamp01(PoseState.UnweightedGaitAmount - 1.0f);
	PoseState.UnweightedGaitSprintingAmount = ULlsMath::Clamp01(PoseState.UnweightedGaitAmount - 2.0f);
}

void ULlsAnimationInstance::RefreshStandingMovement()
{
	if (!IsValid(Settings))
	{
		return;
	}

	const auto Speed{LocomotionState.Speed / LocomotionState.ScaleWorldSpace};

	// Calculate the stride blend amount. This value is used within the blend spaces to scale the stride (distance feet travel)
	// so that the character can walk or run at different movement speeds. It also allows the walk or run gait animations to
	// blend independently while still matching the animation speed to the movement speed, preventing the character from needing
	// to play a half walk + half run blend. The curves are used to map the stride amount to the speed for maximum control.

	StandingState.StrideBlendAmount = FMath::Lerp(Settings->Standing.StrideBlendAmountWalkCurve->GetFloatValue(Speed),
	                                              Settings->Standing.StrideBlendAmountRunCurve->GetFloatValue(Speed),
	                                              PoseState.UnweightedGaitRunningAmount);										  

	// Calculate the walk run blend amount. This value is used within the blend spaces to blend between walking and running.

	StandingState.WalkRunBlendAmount = Gait == LlsGaitTags::Walking ? 0.0f : 1.0f;	

	const auto WalkRunSpeedAmount{
		FMath::Lerp(Speed / Settings->Standing.AnimatedWalkSpeed,
		            Speed / Settings->Standing.AnimatedRunSpeed,
		            PoseState.UnweightedGaitRunningAmount)
	};

	const auto WalkRunSprintSpeedAmount{
		FMath::Lerp(WalkRunSpeedAmount,
		            Speed / Settings->Standing.AnimatedSprintSpeed,
		            PoseState.UnweightedGaitSprintingAmount)
	};

	/// ---------------------------------------------------------------------------
	/// Why PlayRate is computed the way it is
	/// ---------------------------------------------------------------------------
	///
	/// A locomotion cycle is authored in place: it depicts a character moving forward
	/// at AnimatedSpeed, but the root bone does not actually translate. During one
	/// cycle of duration T, the depicted character would travel:
	///
	///     depicted distance per cycle = AnimatedSpeed * T            [cm]
	///
	/// The stride blend scales that distance, because the blend space mixes towards a
	/// short-stride variant of the very same cycle:
	///
	///     depicted distance = AnimatedSpeed * T * s                  [cm]
	///
	/// Meanwhile the character is really being moved by the character movement
	/// component at Speed. Playing the cycle at PlayRate p makes one cycle take
	/// T / p seconds, so during one cycle the character actually travels:
	///
	///     actual distance = Speed * (T / p)                          [cm]
	///
	/// The feet only stay planted if the distance the animation depicts equals the
	/// distance the character actually covers, so:
	///
	///     AnimatedSpeed * T * s = Speed * (T / p)
	///
	/// Cancelling T on both sides gives:
	///
	///     AnimatedSpeed * s = Speed / p
	///
	/// and solving for p:
	///
	///     p = Speed / (AnimatedSpeed * s)
	///
	/// which is exactly what this function computes:
	///
	///     PlayRate = WalkRunSprintSpeedAmount / StrideBlendAmount
	///              = Speed / AnimatedSpeed / StrideBlendAmount

	StandingState.PlayRate = FMath::Clamp(WalkRunSprintSpeedAmount / StandingState.StrideBlendAmount, UE_KINDA_SMALL_NUMBER, 3.0f);
		
	StandingState.SprintBlockAmount = ULlsMath::Clamp01(GetCurveValue(ULlsConstants::SprintBlockCurveName()));

	if (Gait != LlsGaitTags::Sprinting)
	{
		StandingState.SprintTime = 0.0f;
		StandingState.SprintAccelerationAmount = 0.0f;
		return;
	}

	// Set the sprint acceleration amount to zero if more than 0.5 seconds have elapsed since the
	// start of the sprint. Otherwise, use the acceleration amount as the sprint acceleration amount.
	// This ensures that the acceleration animation is applied only at the beginning of the sprint.

	static constexpr auto SprintTimeThreshold{0.5f};

	StandingState.SprintTime = bPendingUpdate
		                           ? SprintTimeThreshold
		                           : StandingState.SprintTime + GetDeltaSeconds();

	StandingState.SprintAccelerationAmount = StandingState.SprintTime >= SprintTimeThreshold
		                                         ? 0.0f
		                                         : GetAccelerationAmount().X;
}

void ULlsAnimationInstance::RefreshGroundedMovement()
{
	if (!IsValid(Settings))
	{
		return;
	}

	GroundedState.HipsDirectionLockAmount = FMath::Clamp(GetCurveValue(ULlsConstants::HipsDirectionLockCurveName()), -1.0f, 1.0f);

	const auto VelocityYawAngleViewSpace{
		FMath::UnwindDegrees(UE_REAL_TO_FLOAT(LocomotionState.VelocityYawAngleWorldSpace - ViewState.RotationWorldSpace.Yaw))
	};

	RefreshMovementDirection(VelocityYawAngleViewSpace);
	RefreshRotationYawOffsets(VelocityYawAngleViewSpace);
}

void ULlsAnimationInstance::RefreshMovementDirection(float VelocityYawAngleViewSpace)
{
	// Calculate the movement direction. This value represents the direction in which the character is moving relative to the camera
	// in view direction and aiming rotation modes. It used in cycle blending to transition to the appropriate directional state.

	if (RotationMode == LlsRotationModeTags::VelocityDirection || Gait == LlsGaitTags::Sprinting)
	{
		GroundedState.MovementDirection = ELlsMovementDirection::Forward;
		return;
	}

	static constexpr auto ForwardHalfAngle{70.0f};
	static constexpr auto AngleThreshold{5.0f};

	GroundedState.MovementDirection = ULlsMath::CalculateMovementDirection(VelocityYawAngleViewSpace, ForwardHalfAngle, AngleThreshold);	
}

void ULlsAnimationInstance::RefreshRotationYawOffsets(float VelocityYawAngleViewSpace)
{
	// Rotation yaw offsets influence the rotation yaw offset curve in the animation graph. It is used to offset the character's
	// rotation, creating more natural movement. These curves enable precise control of the offset for each movement direction.
	
	auto& RotationYawOffsets{GroundedState.RotationYawOffsets};

	RotationYawOffsets.ForwardAngle = Settings->Grounded.RotationYawOffsetForwardCurve->GetFloatValue(VelocityYawAngleViewSpace);
	RotationYawOffsets.BackwardAngle = Settings->Grounded.RotationYawOffsetBackwardCurve->GetFloatValue(VelocityYawAngleViewSpace);
	RotationYawOffsets.LeftAngle = Settings->Grounded.RotationYawOffsetLeftCurve->GetFloatValue(VelocityYawAngleViewSpace);
	RotationYawOffsets.RightAngle = Settings->Grounded.RotationYawOffsetRightCurve->GetFloatValue(VelocityYawAngleViewSpace);
}

void ULlsAnimationInstance::RefreshGrounded()
{
	if (!IsValid(Settings))
	{
		return;
	}

	RefreshVelocityBlend();
	RefreshGroundedLean();
}

void ULlsAnimationInstance::RefreshGroundedLean()
{
	const auto TargetLeanAmount{GetAccelerationAmount()};

	if (bPendingUpdate || Settings->General.LeanInterpolationHalfLife <= 0.0f)
	{
		LeanState.RightAmount = TargetLeanAmount.Y;
		LeanState.ForwardAmount = TargetLeanAmount.X;
	}
	else
	{
		const auto InterpolationAmount{ULlsMath::DamperExactAlpha(GetDeltaSeconds(), Settings->General.LeanInterpolationHalfLife)};

		LeanState.RightAmount = FMath::Lerp(LeanState.RightAmount, TargetLeanAmount.Y, InterpolationAmount);
		LeanState.ForwardAmount = FMath::Lerp(LeanState.ForwardAmount, TargetLeanAmount.X, InterpolationAmount);
	}	
}

void ULlsAnimationInstance::RefreshVelocityBlend()
{
	// Calculate and interpolate the velocity blend amounts. This value represents the velocity amount of
	// the character in each direction (normalized so that diagonals equal 0.5 for each direction) and is
	// used in a blend multi node to produce better directional blending than a standard blend space.

	auto& VelocityBlend{GroundedState.VelocityBlend};

	auto VelocityDirection{GetVelocity()};
	auto TargetVelocityBlend{FVector3f::ZeroVector};

	if (VelocityDirection.Normalize())
	{
		TargetVelocityBlend = VelocityDirection /
		                      (FMath::Abs(VelocityDirection.X) + FMath::Abs(VelocityDirection.Y) + FMath::Abs(VelocityDirection.Z));
	}

	if (VelocityBlend.bInitializationRequired || Settings->Grounded.VelocityBlendInterpolationHalfLife <= 0.0f)
	{
		VelocityBlend.bInitializationRequired = false;

		VelocityBlend.ForwardAmount = ULlsMath::Clamp01(TargetVelocityBlend.X);
		VelocityBlend.BackwardAmount = FMath::Abs(FMath::Clamp(TargetVelocityBlend.X, -1.0f, 0.0f));
		VelocityBlend.LeftAmount = FMath::Abs(FMath::Clamp(TargetVelocityBlend.Y, -1.0f, 0.0f));
		VelocityBlend.RightAmount = ULlsMath::Clamp01(TargetVelocityBlend.Y);
	}
	else
	{
		// We use ULlsMath::DamperExact() instead of FMath::FInterpTo(), because FMath::FInterpTo() is very sensitive to large
		// delta time, at low FPS interpolation becomes almost instant which causes issues with character pose during the stop.

		const auto InterpolationAmount{
			ULlsMath::DamperExactAlpha(GetDeltaSeconds(), Settings->Grounded.VelocityBlendInterpolationHalfLife)
		};

		VelocityBlend.ForwardAmount = FMath::Lerp(VelocityBlend.ForwardAmount,
		                                          ULlsMath::Clamp01(TargetVelocityBlend.X),
		                                          InterpolationAmount);

		VelocityBlend.BackwardAmount = FMath::Lerp(VelocityBlend.BackwardAmount,
		                                           FMath::Abs(FMath::Clamp(TargetVelocityBlend.X, -1.0f, 0.0f)),
		                                           InterpolationAmount);

		VelocityBlend.LeftAmount = FMath::Lerp(VelocityBlend.LeftAmount,
		                                       FMath::Abs(FMath::Clamp(TargetVelocityBlend.Y, -1.0f, 0.0f)),
		                                       InterpolationAmount);

		VelocityBlend.RightAmount = FMath::Lerp(VelocityBlend.RightAmount,
		                                        ULlsMath::Clamp01(TargetVelocityBlend.Y),
		                                        InterpolationAmount);
	}
}

void ULlsAnimationInstance::RefreshFeet(float DeltaTime)
{
	if (!FeetState.bValid)
	{
		return;
	}
	
	FeetState.FootPlantedAmount = FMath::Clamp(GetCurveValue(ULlsConstants::FootPlantedCurveName()), -1.0f, 1.0f);
	FeetState.FeetCrossingAmount = FMath::Clamp(GetCurveValue(ULlsConstants::FeetCrossingCurveName()), 0.0f, 1.0f);	

	const auto ComponentTransform{GetProxyOnAnyThread<FAnimInstanceProxy>().GetComponentTransform()};

	FLlsFootUpdateContext Context{
		.ComponentTransform{ComponentTransform},
		.ComponentTransformInverse{ComponentTransform.Inverse()},
		.DeltaTime = DeltaTime
	};

	Context.FootState = &FeetState.Left;	
	Context.IkAmount = FMath::Clamp(GetCurveValue(ULlsConstants::FootLeftIkCurveName()), 0.0f, 1.0f);
	Context.LockAmount = FMath::Clamp(GetCurveValue(ULlsConstants::FootLeftLockCurveName()), 0.0f, 1.0f);

	ProcessFootLockTeleport(Context);
	//ProcessFootLockBaseChange(Context);
	RefreshFootLock(Context);

	Context.FootState = &FeetState.Right;
	Context.IkAmount = FMath::Clamp(GetCurveValue(ULlsConstants::FootRightIkCurveName()), 0.0f, 1.0f);
	Context.LockAmount = FMath::Clamp(GetCurveValue(ULlsConstants::FootRightLockCurveName()), 0.0f, 1.0f);

	ProcessFootLockTeleport(Context);
	//ProcessFootLockBaseChange(Context);
	RefreshFootLock(Context);
}

void ULlsAnimationInstance::ProcessFootLockTeleport(const FLlsFootUpdateContext& Context) const
{
	auto& FootState{*Context.FootState};

	// If teleportation happens within 0.2 seconds, recalculate the world space using component space.
	if (FeetState.bBecameValid || GetWorld()->TimeSince(TeleportedTime) > 0.2f ||
	    !FAnimWeight::IsRelevant(Context.IkAmount * FootState.LockAmount))
	{
		return;
	}

	FootState.LockLocationWorldSpace = Context.ComponentTransform.TransformPosition(FVector{FootState.LockLocation});
	FootState.LockRotationWorldSpace = Context.ComponentTransform.TransformRotation(FQuat{FootState.LockRotation});
}

void ULlsAnimationInstance::RefreshFootLock(const FLlsFootUpdateContext& Context) const
{
	auto& FootState{*Context.FootState};
	// LockAmount is from animation curve, and only be ticked in work thread.
	auto NewLockAmount{Context.LockAmount};

	if (LocomotionState.bMovingSmooth || LocomotionMode != LlsLocomotionModeTags::Grounded)
	{
		// Smoothly override the previous value and disable foot lock if the character is moving or in the air,
		// instead of relying on the curve value from the animation blueprint.

		// If charcater is on the groumd, lock will be disabled after 1 / 5 = 0.2s.
		// If character is in the air, lock will be disabled after 1 / 0.6 = 1.666s.
		static constexpr auto MovingDecreaseSpeed{5.0f};
		static constexpr auto NotGroundedDecreaseSpeed{0.6f};

		// If this this the first frame since the pose is valid, there is no valid previous lock amount, so we use 0.0f.
		// NewLockAmount ≤ Prev - dt × speed
		NewLockAmount = FeetState.bBecameValid
			                ? 0.0f
			                : FMath::Max(0.0f, FMath::Min(
				                             NewLockAmount,
				                             FootState.LockAmount - Context.DeltaTime *
				                             (LocomotionState.bMovingSmooth ? MovingDecreaseSpeed : NotGroundedDecreaseSpeed)));
	}

	if (!Settings->FootLock.bAllowFootLock || !FAnimWeight::IsRelevant(Context.IkAmount * NewLockAmount))
	{
		if (FootState.LockAmount > 0.0f)
		{
			FootState.LockAmount = 0.0f;

			FootState.LockLocationWorldSpace = FVector::ZeroVector;
			FootState.LockRotationWorldSpace = FQuat::Identity;

			FootState.LockLocationMovementBaseSpace = FVector3f::ZeroVector;
			FootState.LockRotationMovementBaseSpace = FQuat4f::Identity;

			FootState.LockLocation = FVector3f::ZeroVector;
			FootState.LockRotation = FQuat4f::Identity;
		}

		FootState.FinalLocation = FVector3f{Context.ComponentTransformInverse.TransformPosition(FootState.TargetLocationWorldSpace)};
		FootState.FinalRotation = FQuat4f{Context.ComponentTransformInverse.TransformRotation(FootState.TargetRotationWorldSpace)};
		return;
	}

	const auto bNewAmountEqualOne{FAnimWeight::IsFullWeight(NewLockAmount)};
	const auto bNewAmountGreaterThanPrevious{NewLockAmount > FootState.LockAmount};

	// Update the foot lock amount only if the new amount is less than the current amount or equal to 1. This
	// allows the foot to blend out from a locked location or lock to a new location, but never blend in.

	if (bNewAmountEqualOne)
	{
		if (bNewAmountGreaterThanPrevious)
		{
			// If the new foot lock amount is 1 and the previous amount is less than 1, then save the new foot lock location and rotation.

			FVector TargetLocation;
			FQuat TargetRotation;

			if (FeetState.bBecameValid)
			{
				TargetLocation = FootState.TargetLocationWorldSpace;
				TargetRotation = FootState.TargetRotationWorldSpace;
			}
			else
			{
				// We use the final transform here (the transform of the foot from the previous frame, but
				// without the foot IK applied), since using the target transform may cause the foot to teleport.

				TargetLocation = Context.ComponentTransform.TransformPosition(FVector{FootState.FinalLocation});
				TargetRotation = Context.ComponentTransform.TransformRotation(FQuat{FootState.FinalRotation});
			}					

			// If last frame's lock amount is weak, we can only change the lock points.
			if (FootState.LockAmount <= 0.9f)
			{
				// Keep the same lock location and rotation when the previous lock
				// amount is close to 1 to get rid of the foot "teleportation" issue.

				FootState.LockLocationWorldSpace = TargetLocation;
				FootState.LockRotationWorldSpace = TargetRotation;

				FootState.LockLocation =
					FVector3f{Context.ComponentTransformInverse.TransformPosition(FootState.LockLocationWorldSpace)};

				FootState.LockRotation =
					FQuat4f{Context.ComponentTransformInverse.TransformRotation(FootState.LockRotationWorldSpace)};
			}
		}

		FootState.LockAmount = 1.0f;
	}
	else if (!bNewAmountGreaterThanPrevious)
	{
		FootState.LockAmount = NewLockAmount;
	}

	FootState.LockLocation = FVector3f{Context.ComponentTransformInverse.TransformPosition(FootState.LockLocationWorldSpace)};
	FootState.LockRotation = FQuat4f{Context.ComponentTransformInverse.TransformRotation(FootState.LockRotationWorldSpace)};

	ConstrainFootLock(FootState);

	const auto FinalLocation{FMath::Lerp(FootState.TargetLocationWorldSpace, FootState.LockLocationWorldSpace, FootState.LockAmount)};

	auto FinalRotation{FQuat::FastLerp(FootState.TargetRotationWorldSpace, FootState.LockRotationWorldSpace, FootState.LockAmount)};
	FinalRotation.Normalize();

	FootState.FinalLocation = FVector3f{Context.ComponentTransformInverse.TransformPosition(FinalLocation)};
	FootState.FinalRotation = FQuat4f{Context.ComponentTransformInverse.TransformRotation(FinalRotation)};
}

void ULlsAnimationInstance::ConstrainFootLock(FLlsFootState &FootState) const
{
	// Limit the location of the locked foot to prevent legs from twisting into a spiral when the character rotates quickly.

	// FeetState.PelvisRotation is assgined in RefreshFeetOnGameThread(), and it's in component space.
	// RotateVector translate ThighAxis in pelvis space to component space.
	const auto ThighAxis{FeetState.PelvisRotation.RotateVector(FootState.ThighAxisPelvisSpace)};
	const auto ThighDeltaAngle{UVectorExtension::AngleBetweenSignedXY(ThighAxis, FootState.LockLocation)};

	if (FMath::Abs(ThighDeltaAngle) > Settings->FootLock.ThighAngleLimit + UE_KINDA_SMALL_NUMBER)
	{
		const auto ClampedAngle{FMath::Clamp(ThighDeltaAngle, -Settings->FootLock.ThighAngleLimit, Settings->FootLock.ThighAngleLimit)};
		const FQuat4f OffsetRotation{FVector3f::UpVector, FMath::DegreesToRadians(ClampedAngle - ThighDeltaAngle)};

		FootState.LockLocation = OffsetRotation.RotateVector(FootState.LockLocation);
		FootState.LockRotation = OffsetRotation * FootState.LockRotation;
		FootState.LockRotation.Normalize();

		const auto& ComponentTransform{GetProxyOnAnyThread<FAnimInstanceProxy>().GetComponentTransform()};

		FootState.LockLocationWorldSpace = ComponentTransform.TransformPosition(FVector{FootState.LockLocation});
		FootState.LockRotationWorldSpace = ComponentTransform.TransformRotation(FQuat{FootState.LockRotation});
	}

	// Limit the rotation of the locked foot.

	const auto FootDeltaAngle{
		FMath::RadiansToDegrees(
			FQuat4f{FootState.LockRotationWorldSpace * FootState.TargetRotationWorldSpace.Inverse()}
			.GetTwistAngle(FVector3f::UpVector))
	};

	if (FMath::Abs(FootDeltaAngle) > Settings->FootLock.FootAngleLimit + UE_KINDA_SMALL_NUMBER)
	{
		const auto ClampedAngle{FMath::Clamp(FootDeltaAngle, -Settings->FootLock.FootAngleLimit, Settings->FootLock.FootAngleLimit)};
		const FQuat4f OffsetRotation{FVector3f::UpVector, FMath::DegreesToRadians(ClampedAngle - FootDeltaAngle)};

		FootState.LockRotationWorldSpace = FQuat{OffsetRotation} * FootState.LockRotationWorldSpace;
	}
}

FVector2f ULlsAnimationInstance::GetAccelerationAmount() const
{
	// This value represents the current acceleration / deceleration. It is normalized to a range of -1 to 1, where
	// -1 equals max braking deceleration and 1 equals max acceleration from the character movement component.

	// MaxAcceleration is float
	const auto MaxAcceleration {
		// '|' is dot operation		
		(LocomotionState.AccelerationWorldSpace | LocomotionState.VelocityWorldSpace) >= 0.0f
			? LocomotionState.MaxAcceleration
			: LocomotionState.MaxBrakingDeceleration
	};

	if (MaxAcceleration <= UE_KINDA_SMALL_NUMBER)
	{
		return FVector2f::ZeroVector;
	}

	const FVector3f Acceleration{LocomotionState.RotationQuaternionWorldSpace.UnrotateVector(LocomotionState.AccelerationWorldSpace)};

	return FVector2f{UVectorExtension::ClampMagnitude01(Acceleration / MaxAcceleration)};
}

FVector3f ULlsAnimationInstance::GetVelocity() const
{
	return FVector3f{LocomotionState.RotationQuaternionWorldSpace.UnrotateVector(LocomotionState.VelocityWorldSpace)};
}

void ULlsAnimationInstance::DrawFootLockDebug()
{
	if(!FeetState.bValid)
	{
		return;
	}

	const auto* Mesh{GetSkelMeshComponent()};
    if (!IsValid(Mesh))
    {
        return;
    }

	const auto* World{Mesh->GetWorld()};
    if (!IsValid(World))
    {
        return;
    }

	const auto& ComponentTransform{Mesh->GetComponentTransform()};

	const FLlsFootState* Feet[2]{&FeetState.Left, &FeetState.Right};
	for (const auto* Foot : Feet)
    {
		// if (Foot->LockAmount <= 0.0f)
        // {
        //     continue;
        // }

		//const FVector LockPoint{Foot->LockLocationWorldSpace};     // 🔴 
        //const FVector TargetPoint{Foot->TargetLocationWorldSpace}; // 🟢
        const FVector FinalPoint{ComponentTransform.TransformPosition(FVector{Foot->FinalLocation})};

		//DrawDebugSphere(World, LockPoint,   4.0f, 8, FColor::Red);
        //DrawDebugSphere(World, TargetPoint, 4.0f, 8, FColor::Green);
        DrawDebugSphere(World, FinalPoint,  15.0f, 8, FColor::Orange); 

		//DrawDebugLine(World, LockPoint, TargetPoint, FColor::Yellow, false, -1.0f, 0, 1.5f);
		//DrawDebugLine(World, TargetPoint, FinalPoint, FColor::Cyan, false, -1.0f, 0, 3.0f);
	}
}
