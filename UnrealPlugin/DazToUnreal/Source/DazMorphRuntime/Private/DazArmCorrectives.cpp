#include "DazMorphActor.h"
#include "AnimationRuntime.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Engine/SkeletalMesh.h"

// In the native bridge convention, Daz world rotations are inverse quaternions
// with Y/Z exchanged. Remove the imported rest axes before isolating a joint.
static FVector DazArmDirection(const TArray<FTransform>& Pose, const FReferenceSkeleton& Ref,
    int32 Index, const FQuat& Basis)
{
    const int32 Parent = Ref.GetParentIndex(Index);
    FQuat RestParent = FQuat::Identity;
    for (int32 I = Parent; I >= 0; I = Ref.GetParentIndex(I))
        RestParent = Ref.GetRefBonePose()[I].GetRotation() * RestParent;

    const FQuat Local = Pose[Parent].GetRotation().Inverse() * Pose[Index].GetRotation();
    const FQuat Delta = RestParent * Local * Ref.GetRefBonePose()[Index].GetRotation().Inverse() * RestParent.Inverse();
    const FQuat DazDelta(-Delta.X, -Delta.Z, -Delta.Y, Delta.W);
    return (Basis.Inverse() * DazDelta * Basis).GetNormalized().GetAxisX();
}

static float DazUnit(double Value)
{
    return static_cast<float>(FMath::Clamp(Value, 0., 1.));
}

void UDazMorphMeshComponent::FinalizeBoneTransform()
{
    Super::FinalizeBoneTransform();
    USkeletalMesh* Mesh = GetSkeletalMeshAsset();
    if (!bDazArmCorrectives || !Mesh || !IsRegistered() || GetPostProcessInstance())
        return;
    const auto* Data = Mesh->GetAssetUserData<UDazWidthData>();
    if (!Data || Data->ArmBases.Num() != 6 || GetAnimationMode() != EAnimationMode::AnimationSingleNode)
        return;
    auto* Instance = GetSingleNodeInstance();
    const auto* Clip = Instance ? Cast<UAnimSequence>(Instance->GetCurrentAsset()) : nullptr;
    if (!Clip || Clip->IsValidAdditive() || Clip->GetSkeleton() != Mesh->GetSkeleton())
        return;

    const auto& Pose = GetComponentSpaceTransforms();
    const auto& Ref = Mesh->GetRefSkeleton();
    TMap<FName, float> Curves;
    for (bool Left : {true, false})
    {
        const double Sign = Left ? 1. : -1.;
        const FName Names[] = { Left ? TEXT("l_shoulder") : TEXT("r_shoulder"),
            Left ? TEXT("l_upperarm") : TEXT("r_upperarm"), Left ? TEXT("l_forearm") : TEXT("r_forearm") };
        FVector X[3];
        for (int32 I = 0; I < 3; ++I)
        {
            const int32 Index = Ref.FindBoneIndex(Names[I]);
            const FQuat* Basis = Data->ArmBases.Find(Names[I]);
            if (!Basis || !Pose.IsValidIndex(Index) || Ref.GetParentIndex(Index) < 0)
                return;
            X[I] = DazArmDirection(Pose, Ref, Index, *Basis);
        }
        // Genesis 9 shoulder and upper arm use XYZ, the forearm uses XZY.
        const float Clavicle = DazUnit(Sign * FMath::RadiansToDegrees(FMath::Atan2(X[0].Y, X[0].X)) / 55.);
        const float Raise = DazUnit(Sign * FMath::RadiansToDegrees(FMath::Atan2(X[1].Y, X[1].X)) / 90.);
        const float Forward = DazUnit(Sign * FMath::RadiansToDegrees(FMath::Asin(X[1].Z)) / 110.);
        const double Bend = Sign * FMath::RadiansToDegrees(FMath::Atan2(X[2].Z, X[2].X));
        // Both keys on the 75 degree TCB curve have zero endpoint slopes.
        const float S = DazUnit(Bend / 75.);
        const float Early = S * S * (3.f - 2.f * S);
        // The middle tangent of the 135 degree TCB curve uses unequal key spacing.
        const float T = DazUnit((Bend - 75.) / 60.);
        const float Tangent = 60.f / (Left ? 135.5f : 135.f);
        const float Deep = T * T * (3.f - 2.f * T) + Tangent * T * (1.f - T) * (1.f - T);
        Curves.Add(Left ? TEXT("body_cbs_shoulder_z55p_l") : TEXT("body_cbs_shoulder_z55n_r"), Clavicle);
        Curves.Add(Left ? TEXT("body_cbs_upperarm_z90p_l") : TEXT("body_cbs_upperarm_z90n_r"), Raise);
        Curves.Add(Left ? TEXT("body_cbs_upperarm_y110n_l") : TEXT("body_cbs_upperarm_y110p_r"), Forward);
        Curves.Add(Left ? TEXT("body_cbs_upperarm_y110n_z90p_l") : TEXT("body_cbs_upperarm_y110p_z90n_r"), Forward * Raise);
        Curves.Add(Left ? TEXT("body_cbs_forearm_y75n_l") : TEXT("body_cbs_forearm_y75p_r"), Early);
        Curves.Add(Left ? TEXT("body_cbs_forearm_y135n_l") : TEXT("body_cbs_forearm_y135p_r"), Deep);
    }
    FAnimationRuntime::AppendActiveMorphTargets(Mesh, Curves, ActiveMorphTargets, MorphTargetWeights);
}
