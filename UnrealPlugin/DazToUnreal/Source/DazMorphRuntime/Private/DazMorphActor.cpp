#include "DazMorphActor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, DazMorphRuntime)

static UDazWidthData* GetWidthData(USkeletalMesh* Mesh)
{
    return Mesh ? Mesh->GetAssetUserData<UDazWidthData>() : nullptr;
}

UDazMorphMeshComponent::UDazMorphMeshComponent()
{
    SetAnimationMode(EAnimationMode::AnimationSingleNode, false);
}

void UDazMorphMeshComponent::SetDazWidths(float ChestWidth, float ShoulderWidth)
{
    if (const UDazWidthData* Data = GetWidthData(GetSkeletalMeshAsset()))
    {
        if (!Data->Chest.Morph.IsNone())
            SetMorphTarget(Data->Chest.Morph, ChestWidth);
        if (!Data->Shoulders.Morph.IsNone())
            SetMorphTarget(Data->Shoulders.Morph, ShoulderWidth);
    }
}

float UDazMorphMeshComponent::SetDazLengths(float TorsoLength, float LegsLength)
{
    const UDazWidthData* Data = GetWidthData(GetSkeletalMeshAsset());
    if (!Data || Data->Torso.Morph.IsNone() || Data->Legs.Morph.IsNone())
        return 0.f;
    SetMorphTarget(Data->Torso.Morph, TorsoLength);
    SetMorphTarget(Data->Legs.Morph, LegsLength);
    return static_cast<float>(Data->LegLift * LegsLength);
}

static bool UsesWidthTranslations(UAnimSingleNodeInstance* Instance, USkeletalMesh* Mesh,
    const UDazWidthData& Data)
{
    if (!Instance)
        return false;
    if (!Instance->GetCurrentAsset())
        return true;

    const UAnimSequence* Clip = Cast<UAnimSequence>(Instance->GetCurrentAsset());
    const USkeleton* Skeleton = Mesh->GetSkeleton();
    if (!Clip || !Skeleton || Clip->GetSkeleton() != Skeleton || Clip->IsValidAdditive())
        return false;

    // Absolute animation tracks would replace the adjusted reference translations.
    // Relative tracks add hip motion and clavicle-driven pectoral motion to the adjusted pose.
    for (const FDazWidthChannel* Channel : { &Data.Chest, &Data.Shoulders, &Data.Torso, &Data.Legs })
    {
        for (const auto& Offset : Channel->LocalOffsets)
        {
            const int32 Index = Skeleton->GetReferenceSkeleton().FindBoneIndex(Offset.Key);
            if (Index == INDEX_NONE)
                return false;
            const auto Mode = Skeleton->GetBoneTranslationRetargetingMode(Index);
            const bool bRelativeTrack = Offset.Key == TEXT("hip") ||
                Offset.Key == TEXT("l_pectoral") || Offset.Key == TEXT("r_pectoral");
            if (Mode != EBoneTranslationRetargetingMode::Skeleton &&
                !(bRelativeTrack && Mode == EBoneTranslationRetargetingMode::AnimationRelative))
                return false;
        }
    }
    return true;
}

void UDazMorphMeshComponent::UpdateWidthPose()
{
    USkeletalMesh* Mesh = GetSkeletalMeshAsset();
    UDazWidthData* Data = GetWidthData(Mesh);
    const auto& Current = GetRefPoseOverride();
    if (Current && Current != AppliedPose.Pin())
        return; // A different system owns this component's bind pose.

    // A clip or animation graph may supply its own local translations. Do not
    // change the inverse bind pose without a matching evaluated pose.
    UAnimSingleNodeInstance* SingleNode = GetSingleNodeInstance();
    const bool bSupported = Data && !GetPostProcessInstance() && UsesWidthTranslations(SingleNode, Mesh, *Data);
    FVector4f Weights(0, 0, 0, 0);
    if (bSupported)
    {
        Weights.X = GetMorphTarget(Data->Chest.Morph);
        Weights.Y = GetMorphTarget(Data->Shoulders.Morph);
        if (!Data->Torso.Morph.IsNone())
            Weights.Z = GetMorphTarget(Data->Torso.Morph);
        if (!Data->Legs.Morph.IsNone())
            Weights.W = GetMorphTarget(Data->Legs.Morph);
    }
    if (Weights == FVector4f(0, 0, 0, 0))
    {
        if (Current)
            ClearRefPoseOverride();
        AppliedPose.Reset();
        AppliedData.Reset();
        return;
    }
    if (Current && AppliedData.Get() == Data && AppliedWeights == Weights)
        return;

    // Rebuild from the imported rest pose, including when only one weight changes.
    // UE also recomputes inverse bind matrices, so skinning won't move the surface twice.
    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    TArray<FTransform> Pose = Skeleton.GetRawRefBonePose();
    auto Apply = [&](const FDazWidthChannel& Channel, float Weight)
    {
        if (Weight == 0.f)
            return;
        for (const auto& Entry : Channel.LocalOffsets)
        {
            const int32 Index = Skeleton.FindRawBoneIndex(Entry.Key);
            if (Pose.IsValidIndex(Index))
                Pose[Index].AddToTranslation(Entry.Value * Weight);
        }
    };
    Apply(Data->Chest, Weights.X);
    Apply(Data->Shoulders, Weights.Y);
    Apply(Data->Torso, Weights.Z);
    Apply(Data->Legs, Weights.W);
    SetRefPoseOverride(Pose);
    AppliedData = Data;
    AppliedWeights = Weights;
    AppliedPose = GetRefPoseOverride();
}

void UDazMorphMeshComponent::RefreshBoneTransforms(FActorComponentTickFunction* TickFunction)
{
    UpdateWidthPose();
    Super::RefreshBoneTransforms(TickFunction);
}

ADazMorphActor::ADazMorphActor(const FObjectInitializer& Init)
    : Super(Init.SetDefaultSubobjectClass<UDazMorphMeshComponent>(TEXT("SkeletalMeshComponent0")))
{
    GetSkeletalMeshComponent()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
}

void ADazMorphActor::PostRegisterAllComponents()
{
    Super::PostRegisterAllComponents();
    ApplyWidths();
}

void ADazMorphActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplyWidths();
}

void ADazMorphActor::ApplyWidths()
{
    UDazMorphMeshComponent* Component = CastChecked<UDazMorphMeshComponent>(GetSkeletalMeshComponent());
#if WITH_EDITOR
    if (GetWorld() && GetWorld()->WorldType == EWorldType::Editor)
        Component->SetUpdateAnimationInEditor(true);
#endif
    Component->SetDazWidths(ChestWidth, ShoulderWidth);
}
