#include "DazMorphActor.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Engine/SkeletalMesh.h"

namespace
{
struct FDazLeg
{
    int32 Thigh, Shin, Foot;
    FVector Start, Knee, End;
    double Upper, Lower;
    FQuat Flat;

    bool Read(const FReferenceSkeleton& Ref, const TArray<FTransform>& Pose, int32 Hip, bool bLeft)
    {
        Thigh = Ref.FindBoneIndex(bLeft ? TEXT("l_thigh") : TEXT("r_thigh"));
        Shin = Ref.FindBoneIndex(bLeft ? TEXT("l_shin") : TEXT("r_shin"));
        Foot = Ref.FindBoneIndex(bLeft ? TEXT("l_foot") : TEXT("r_foot"));
        if (!Pose.IsValidIndex(Thigh) || !Pose.IsValidIndex(Shin) || !Pose.IsValidIndex(Foot)
            || Ref.GetParentIndex(Shin) != Thigh || Ref.GetParentIndex(Foot) != Shin
            || !Ref.BoneIsChildOf(Thigh, Hip))
            return false;
        Start = Pose[Thigh].GetLocation();
        Knee = Pose[Shin].GetLocation();
        End = Pose[Foot].GetLocation();
        Upper = FVector::Distance(Start, Knee);
        Lower = FVector::Distance(Knee, End);
        Flat = FQuat::Identity;
        for (int32 I = Foot; I >= 0; I = Ref.GetParentIndex(I))
            Flat = Ref.GetRefBonePose()[I].GetRotation() * Flat;
        return Upper > UE_KINDA_SMALL_NUMBER && Lower > UE_KINDA_SMALL_NUMBER;
    }

    double MaxRise(const FVector& Goal) const
    {
        const double Reach = Upper + Lower;
        const double Horizontal = (Goal - Start).SizeSquared2D();
        return Goal.Z - Start.Z + FMath::Sqrt(FMath::Max(0., Reach * Reach - Horizontal));
    }

    void Solve(TArray<FTransform>& Pose, const FVector& Rise, const FVector& Goal, double Weight) const
    {
        // Preserve the animated bend plane as the hip moves. Never stretch a segment.
        const FVector Origin = Start + Rise;
        const FVector Offset = Goal - Origin;
        const FVector Axis = Offset.GetSafeNormal();
        Pose[Shin].AddToTranslation(Rise);
        Pose[Foot].AddToTranslation(Rise);
        if (Axis.IsZero())
            return;
        const double Span = FMath::Clamp(Offset.Size(), FMath::Abs(Upper - Lower) + 1.e-6, Upper + Lower);
        const double Along = (Upper * Upper - Lower * Lower + Span * Span) / (2. * Span);
        const FVector SourceAxis = (End - Start).GetSafeNormal();
        FVector Pole = FVector::VectorPlaneProject(Knee - Start, SourceAxis);
        if (!Pole.Normalize())
            Pole = FVector::RightVector; // Native bridge forward is +Y.
        Pole = FVector::VectorPlaneProject(Pole, Axis);
        if (!Pole.Normalize())
            return;

        const FVector Mid = Origin + Axis * Along + Pole * FMath::Sqrt(FMath::Max(0., Upper * Upper - Along * Along));
        const FVector Tip = Origin + Axis * Span;
        auto Redirect = [&](int32 Bone, const FVector& Before, const FVector& After)
        {
            const FQuat Delta = FQuat::FindBetweenNormals(Before.GetSafeNormal(), After.GetSafeNormal());
            Pose[Bone].SetRotation((Delta * Pose[Bone].GetRotation()).GetNormalized());
        };
        Redirect(Thigh, Knee - Start, Mid - Origin);
        Redirect(Shin, End - Knee, Tip - Mid);
        Pose[Shin].SetLocation(Mid);
        Pose[Foot].SetLocation(Tip);
        Pose[Foot].SetRotation(FQuat::Slerp(Pose[Foot].GetRotation(), Flat, Weight));
    }
};
}

void UDazMorphMeshComponent::SetDazFootGoals(FVector Left, FVector Right, FVector2D Support)
{
    if (Left.ContainsNaN() || Right.ContainsNaN() || Support.ContainsNaN())
    {
        FootSupport = FVector2D::ZeroVector;
        return;
    }
    FootGoals[0] = Left;
    FootGoals[1] = Right;
    FootSupport = FVector2D(FMath::Clamp(Support.X, 0., 1.), FMath::Clamp(Support.Y, 0., 1.));
}

void UDazMorphMeshComponent::ApplyDazFootGoals()
{
    USkeletalMesh* Mesh = GetSkeletalMeshAsset();
    if (!Mesh || !IsRegistered() || GetPostProcessInstance() ||
        GetAnimationMode() != EAnimationMode::AnimationSingleNode || !Mesh->GetAssetUserData<UDazWidthData>())
        return;
    auto* Instance = GetSingleNodeInstance();
    const auto* Clip = Instance ? Cast<UAnimSequence>(Instance->GetCurrentAsset()) : nullptr;
    if (!Clip || Clip->IsValidAdditive() || Clip->GetSkeleton() != Mesh->GetSkeleton())
        return;

    const auto& Ref = Mesh->GetRefSkeleton();
    auto& Pose = GetEditableComponentSpaceTransforms();
    const int32 Hip = Ref.FindBoneIndex(TEXT("hip"));
    FDazLeg Legs[2];
    if (Pose.Num() != Ref.GetNum() || !Pose.IsValidIndex(Hip) ||
        !Legs[0].Read(Ref, Pose, Hip, true) || !Legs[1].Read(Ref, Pose, Hip, false))
        return;

    // Share the height correction between supports and respect both reach limits.
    const double Total = FMath::Max(1., FootSupport.X + FootSupport.Y);
    double Height = 0.;
    for (int32 I = 0; I < 2; ++I)
        Height += (FootGoals[I].Z - Legs[I].End.Z) * FootSupport[I] / Total;
    const double DesiredHeight = Height;
    for (int32 I = 0; I < 2; ++I)
    {
        const double Limit = Legs[I].MaxRise(FootGoals[I]);
        Height = FMath::Min(Height, FMath::Lerp(DesiredHeight, Limit, FootSupport[I]));
    }

    const FVector Rise(0., 0., Height);
    const TArray<FTransform> Source = Pose;
    Pose[Hip].AddToTranslation(Rise);
    for (int32 I = 0; I < 2; ++I)
    {
        const FDazLeg& Leg = Legs[I];
        if (FootSupport[I] <= 0.)
            continue;
        Pose[Leg.Thigh].AddToTranslation(Rise);
        const FVector Goal = FMath::Lerp(Leg.End + Rise, FootGoals[I], FootSupport[I]);
        Leg.Solve(Pose, Rise, Goal, FootSupport[I]);
    }

    // Recompose descendants of edited bones, including twist bones, toes and spine.
    for (int32 Index = Hip + 1; Index < Pose.Num(); ++Index)
    {
        if (!Ref.BoneIsChildOf(Index, Hip))
            continue;
        bool bSolved = false;
        for (int32 I = 0; I < 2; ++I)
        {
            const FDazLeg& Leg = Legs[I];
            bSolved |= FootSupport[I] > 0. && (Index == Leg.Thigh || Index == Leg.Shin || Index == Leg.Foot);
        }
        if (!bSolved)
        {
            const int32 Parent = Ref.GetParentIndex(Index);
            Pose[Index] = Source[Index].GetRelativeTransform(Source[Parent]) * Pose[Parent];
        }
    }
}
