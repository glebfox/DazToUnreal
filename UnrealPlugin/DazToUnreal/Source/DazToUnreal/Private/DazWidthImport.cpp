#include "DazWidthImport.h"
#include "DazMorphActor.h"
#include "DazToUnreal.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"

namespace DazWidthImport
{
    // Native Genesis 9 FBX, centimetres. Verify the axes and scale against the
    // exported joint centres before accepting any offsets for a channel.
    static bool ReadChannel(const FJsonObject& Channel, const FJsonObject& Heads,
        const FReferenceSkeleton& Skeleton, const TArray<FTransform>& Rest, FDazWidthChannel& Out)
    {
        const TArray<TSharedPtr<FJsonValue>>* Links;
        if (!Channel.TryGetArrayField(TEXT("SubLinks"), Links))
            return false;

        TArray<FVector> Offsets;
        Offsets.Init(FVector::ZeroVector, Rest.Num());
        TMap<int32, uint8> Axes;
        for (const auto& Value : *Links)
        {
            const TSharedPtr<FJsonObject>* Link;
            FString Bone, Property;
            if (!Value->TryGetObject(Link) || !(*Link)->TryGetStringField(TEXT("Property"), Property))
                return false;
            // UE stores a joint origin and a rotation. End points are not extra translations.
            if (Property == TEXT("xEnd") || Property == TEXT("yEnd") || Property == TEXT("zEnd"))
                continue;

            const int32 Axis = Property == TEXT("xOrigin") ? 0 : Property == TEXT("yOrigin") ? 2 :
                Property == TEXT("zOrigin") ? 1 : INDEX_NONE;
            double Type, Scalar, Addend;
            if (Axis == INDEX_NONE || !(*Link)->TryGetStringField(TEXT("Bone"), Bone)
                || !(*Link)->TryGetNumberField(TEXT("Type"), Type) || Type != 0
                || !(*Link)->TryGetNumberField(TEXT("Addend"), Addend) || Addend != 0
                || !(*Link)->TryGetNumberField(TEXT("Scalar"), Scalar) || !FMath::IsFinite(Scalar))
                return false;

            const int32 Index = Skeleton.FindRawBoneIndex(FName(*Bone));
            if (Index == INDEX_NONE)
                return false;
            uint8& Mask = Axes.FindOrAdd(Index);
            if (Mask & (1 << Axis))
                return false;
            Mask |= 1 << Axis;
            Offsets[Index][Axis] = Scalar;
        }

        for (const auto& Pair : Axes)
        {
            const TArray<TSharedPtr<FJsonValue>>* Head;
            const FString Bone = Skeleton.GetBoneName(Pair.Key).ToString();
            if (Pair.Value != 7 || !Heads.TryGetArrayField(Bone, Head) || Head->Num() < 3)
                return false;
            FVector Position;
            if (!(*Head)[0]->TryGetNumber(Position.X) || !(*Head)[1]->TryGetNumber(Position.Z)
                || !(*Head)[2]->TryGetNumber(Position.Y) || !Rest[Pair.Key].GetLocation().Equals(Position, 0.01))
                return false;
        }
        // SubLinks are absolute in figure space. Subtract the parent's movement
        // before conversion, otherwise every link down the arm repeats it.
        for (int32 Index = 0; Index < Rest.Num(); ++Index)
        {
            const int32 Parent = Skeleton.GetRawParentIndex(Index);
            const FVector Local = Parent == INDEX_NONE ? Offsets[Index] :
                Rest[Parent].InverseTransformVector(Offsets[Index] - Offsets[Parent]);
            if (!Local.IsNearlyZero(1.e-9))
                Out.LocalOffsets.Add(Skeleton.GetBoneName(Index), Local);
        }
        return !Out.LocalOffsets.IsEmpty();
    }

    void Update(USkeletalMesh& Mesh, const FJsonObject& Dtu, const TMap<FString, FString>& MorphMappings,
        bool bNativeSkeleton)
    {
        if (Mesh.GetAssetUserData<UDazWidthData>())
        {
            Mesh.RemoveUserDataOfClass(UDazWidthData::StaticClass());
            Mesh.MarkPackageDirty();
        }
        const TSharedPtr<FJsonObject>* Channels;
        const TSharedPtr<FJsonObject>* Heads;
        if (!bNativeSkeleton || !Dtu.TryGetObjectField(TEXT("MorphLinks"), Channels)
            || !Dtu.TryGetObjectField(TEXT("HeadTailData"), Heads))
            return;

        const FReferenceSkeleton& Skeleton = Mesh.GetRefSkeleton();
        TArray<FTransform> Rest = Skeleton.GetRawRefBonePose();
        for (int32 Index = 1; Index < Rest.Num(); ++Index)
            Rest[Index] *= Rest[Skeleton.GetRawParentIndex(Index)];

        UDazWidthData* Data = NewObject<UDazWidthData>(&Mesh);
        auto Import = [&](const FString& Key, FDazWidthChannel& Target)
        {
            const TSharedPtr<FJsonObject>* Channel;
            const FString* Mapped = MorphMappings.Find(Key);
            if (!Mapped || !(*Channels)->TryGetObjectField(Key, Channel))
                return;
            FString Name = *Mapped;
            if (!Mesh.FindMorphTarget(FName(*Name)))
                Name.ReplaceInline(TEXT(" "), TEXT("_"));
            if (!Mesh.FindMorphTarget(FName(*Name)) || !ReadChannel(**Channel, **Heads, Skeleton, Rest, Target))
            {
                UE_LOG(LogDazToUnreal, Warning, TEXT("Skipping incompatible width data for %s on %s"), *Key, *Mesh.GetName());
                return;
            }
            Target.Morph = FName(*Name);
            UE_LOG(LogDazToUnreal, Display, TEXT("Imported width channel %s (%d local offsets)"), *Name, Target.LocalOffsets.Num());
        };
        Import(TEXT("body_bs_ProportionChestWidth"), Data->Chest);
        Import(TEXT("body_bs_ProportionShoulderWidth"), Data->Shoulders);
        if (!Data->Chest.Morph.IsNone() || !Data->Shoulders.Morph.IsNone())
        {
            Mesh.AddAssetUserData(Data);
            Mesh.MarkPackageDirty();
        }
    }
}
