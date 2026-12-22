#include "DazMorphActor.h"
#include "AnimationRuntime.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Engine/SkeletalMesh.h"

// In the native bridge convention, Daz world rotations are inverse quaternions
// with Y/Z exchanged. Remove the imported rest axes before isolating a joint.
static FQuat DazJointRotation(const TArray<FTransform>& Pose, const FReferenceSkeleton& Ref,
    int32 Index, const FQuat& Basis)
{
    const int32 Parent = Ref.GetParentIndex(Index);
    FQuat RestParent = FQuat::Identity;
    for (int32 I = Parent; I >= 0; I = Ref.GetParentIndex(I))
        RestParent = Ref.GetRefBonePose()[I].GetRotation() * RestParent;

    const FQuat Local = Pose[Parent].GetRotation().Inverse() * Pose[Index].GetRotation();
    const FQuat Delta = RestParent * Local * Ref.GetRefBonePose()[Index].GetRotation().Inverse() * RestParent.Inverse();
    const FQuat DazDelta(-Delta.X, -Delta.Z, -Delta.Y, Delta.W);
    return (Basis.Inverse() * DazDelta * Basis).GetNormalized();
}

static float DazUnit(double Value)
{
    return static_cast<float>(FMath::Clamp(Value, 0., 1.));
}

static void AddArmCurves(const TArray<FTransform>& Pose, const FReferenceSkeleton& Ref,
    const UDazWidthData* Data, TMap<FName, float>& Curves)
{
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
            X[I] = DazJointRotation(Pose, Ref, Index, *Basis).GetAxisX();
        }
        // Genesis 9 shoulder and upper arm use XYZ, the forearm uses XZY.
        const float Clavicle = DazUnit(Sign * FMath::RadiansToDegrees(FMath::Atan2(X[0].Y, X[0].X)) / 55.);
        const double Elevation = Sign * FMath::RadiansToDegrees(FMath::Atan2(X[1].Y, X[1].X));
        const float Raise = DazUnit(Elevation / 90.);
        const float Forward = DazUnit(Sign * FMath::RadiansToDegrees(FMath::Asin(X[1].Z)) / 110.);
        if (Data->bHasLoweredArms)
        {
            const float Lower = DazUnit(-Elevation / 40.);
            Curves.Add(Left ? TEXT("body_cbs_upperarm_z40n_l") : TEXT("body_cbs_upperarm_z40p_r"), Lower);
            Curves.Add(Left ? TEXT("body_cbs_upperarm_y110n_z40n_l") : TEXT("body_cbs_upperarm_y110p_z40p_r"),
                Forward * Lower);
        }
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
}

// Two successive TCB ramps, with a nonzero middle tangent on the deeper ramp.
static void AddBend(TMap<FName, float>& Curves, FName First, FName Second, double Degrees, double Limit)
{
    const float S = DazUnit(Degrees / 90.);
    const float T = DazUnit((Degrees - 90.) / (Limit - 90.));
    const float Tangent = static_cast<float>((Limit - 90.) / Limit);
    Curves.Add(First, S * S * (3.f - 2.f * S));
    Curves.Add(Second, T * T * (3.f - 2.f * T) + Tangent * T * (1.f - T) * (1.f - T));
}

static void AddBodyCurves(const TArray<FTransform>& Pose, const FReferenceSkeleton& Ref,
    const UDazWidthData& Data, TMap<FName, float>& Curves)
{
    auto Angles = [&](FName Bone, bool bZYX = false) -> FVector2D
    {
        const int32 Index = Ref.FindBoneIndex(Bone);
        const FQuat* Basis = Data.BodyBases.Find(Bone);
        if (!Basis || !Pose.IsValidIndex(Index) || Ref.GetParentIndex(Index) < 0)
            return FVector2D::ZeroVector;
        const FQuat Q = DazJointRotation(Pose, Ref, Index, *Basis);
        // Extract X bend and Z side bend in the joint's native rotation order.
        const FVector Y = Q.GetAxisY();
        const double XAngle = bZYX ? FMath::Atan2(-Q.GetAxisZ().Y, Q.GetAxisZ().Z) : FMath::Atan2(Y.Z, Y.Y);
        const double ZAngle = bZYX ? FMath::Atan2(-Y.X, Q.GetAxisX().X) : FMath::Asin(-Y.X);
        return FVector2D(FMath::RadiansToDegrees(XAngle), FMath::RadiansToDegrees(ZAngle));
    };
    const double Pelvis = Angles(TEXT("pelvis")).X;
    Curves.Add(TEXT("body_cbs_pelvis_x25p"), DazUnit(Pelvis / 25.));
    Curves.Add(TEXT("body_cbs_pelvis_x25n"), DazUnit(-Pelvis / 25.));
    const FVector2D Spine1 = Angles(TEXT("spine1"));
    Curves.Add(TEXT("body_cbs_spine1_x35p"), DazUnit(Spine1.X / 35.));
    Curves.Add(TEXT("body_cbs_spine1_z15n_l"), DazUnit(-Spine1.Y / 15.));
    Curves.Add(TEXT("body_cbs_spine1_z15p_r"), DazUnit(Spine1.Y / 15.));
    const FVector2D Spine2 = Angles(TEXT("spine2"));
    Curves.Add(TEXT("body_cbs_spine2_x40p"), DazUnit(Spine2.X / 40.));
    Curves.Add(TEXT("body_cbs_spine2_z24n_l"), DazUnit(-Spine2.Y / 24.));
    Curves.Add(TEXT("body_cbs_spine2_z24p_r"), DazUnit(Spine2.Y / 24.));
    const FVector2D Spine3 = Angles(TEXT("spine3"));
    Curves.Add(TEXT("body_cbs_spine3_x35p"), DazUnit(Spine3.X / 35.));
    Curves.Add(TEXT("body_cbs_spine3_z20n_l"), DazUnit(-Spine3.Y / 20.));
    Curves.Add(TEXT("body_cbs_spine3_z20p_r"), DazUnit(Spine3.Y / 20.));

    for (bool Left : {true, false})
    {
        const double Sign = Left ? 1. : -1.;
        const FVector2D Thigh = Angles(Left ? TEXT("l_thigh") : TEXT("r_thigh"));
        const double Shin = Angles(Left ? TEXT("l_shin") : TEXT("r_shin")).X;
        const FVector2D Foot = Angles(Left ? TEXT("l_foot") : TEXT("r_foot"), true);
        const double Toes = Angles(Left ? TEXT("l_toes") : TEXT("r_toes"), true).X;
        const float Side = DazUnit(Sign * Thigh.Y / 90.);
        AddBend(Curves, Left ? TEXT("body_cbs_thigh_x90n_l") : TEXT("body_cbs_thigh_x90n_r"),
            Left ? TEXT("body_cbs_thigh_x115n_l") : TEXT("body_cbs_thigh_x115n_r"), -Thigh.X, 115.);
        Curves.Add(Left ? TEXT("body_cbs_thigh_x35p_l") : TEXT("body_cbs_thigh_x35p_r"), DazUnit(Thigh.X / 35.));
        Curves.Add(Left ? TEXT("body_cbs_thigh_z90p_l") : TEXT("body_cbs_thigh_z90n_r"), Side);
        Curves.Add(Left ? TEXT("body_cbs_thigh_x115n_z90p_l") : TEXT("body_cbs_thigh_x115n_z90n_r"),
            Side * DazUnit(-Thigh.X / 115.));
        AddBend(Curves, Left ? TEXT("body_cbs_shin_x90p_l") : TEXT("body_cbs_shin_x90p_r"),
            Left ? TEXT("body_cbs_shin_x155p_l") : TEXT("body_cbs_shin_x155p_r"), Shin, 155.);
        Curves.Add(Left ? TEXT("body_cbs_foot_x45n_l") : TEXT("body_cbs_foot_x45n_r"), DazUnit(-Foot.X / 45.));
        Curves.Add(Left ? TEXT("body_cbs_foot_x65p_l") : TEXT("body_cbs_foot_x65p_r"), DazUnit(Foot.X / 65.));
        Curves.Add(Left ? TEXT("body_cbs_foot_z45n_l") : TEXT("body_cbs_foot_z45p_r"), DazUnit(-Sign * Foot.Y / 45.));
        Curves.Add(Left ? TEXT("body_cbs_toes_x40p_l") : TEXT("body_cbs_toes_x40p_r"), DazUnit(Toes / 40.));
        Curves.Add(Left ? TEXT("body_cbs_toes_x60n_l") : TEXT("body_cbs_toes_x60n_r"), DazUnit(-Toes / 60.));
    }
}

void UDazMorphMeshComponent::FinalizeBoneTransform()
{
    if (bNeedToFlipSpaceBaseBuffers && !FootSupport.IsZero())
        ApplyDazFootGoals();
    Super::FinalizeBoneTransform();
    USkeletalMesh* Mesh = GetSkeletalMeshAsset();
    if (!Mesh || !IsRegistered() || GetPostProcessInstance())
        return;
    const auto* Data = Mesh->GetAssetUserData<UDazWidthData>();
    if (!Data || GetAnimationMode() != EAnimationMode::AnimationSingleNode)
        return;
    auto* Instance = GetSingleNodeInstance();
    const auto* Clip = Instance ? Cast<UAnimSequence>(Instance->GetCurrentAsset()) : nullptr;
    if (!Clip || Clip->IsValidAdditive() || Clip->GetSkeleton() != Mesh->GetSkeleton())
        return;

    const auto& Pose = GetComponentSpaceTransforms();
    const auto& Ref = Mesh->GetRefSkeleton();
    TMap<FName, float> Curves;
    if (bDazArmCorrectives && Data->ArmBases.Num() == 6)
        AddArmCurves(Pose, Ref, Data, Curves);
    if (bDazBodyCorrectives && Data->BodyBases.Num() == 12)
        AddBodyCurves(Pose, Ref, *Data, Curves);
    if (Curves.IsEmpty())
        return;
    FAnimationRuntime::AppendActiveMorphTargets(Mesh, Curves, ActiveMorphTargets, MorphTargetWeights);
}
