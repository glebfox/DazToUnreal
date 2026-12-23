#include "DazArmImport.h"
#include "DazMorphActor.h"
#include "Engine/SkeletalMesh.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "SkeletalMeshAttributes.h"
#include "Serialization/JsonSerializer.h"

static bool ImportSet(USkeletalMesh* Mesh, const FString& ShapeJson, bool bLower, bool bLoweredArms = false)
{
    if (!Mesh || Mesh->GetLODNum() != 1)
        return false;
    UDazWidthData* Data = Mesh->GetAssetUserData<UDazWidthData>();
    FMeshDescription* Source = Mesh->GetMeshDescription(0);
    TSharedPtr<FJsonObject> Root;
    if (!Data || !Source || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ShapeJson), Root) || !Root)
        return false;
    const TSharedPtr<FJsonObject>* Bases;
    const TSharedPtr<FJsonObject>* Targets;
    if (!Root->TryGetObjectField(TEXT("bases"), Bases) || (*Bases)->Values.Num() != (bLower ? 12 : 6) ||
        !Root->TryGetObjectField(TEXT("targets"), Targets) || (*Targets)->Values.Num() != (bLower ? 37 : (bLoweredArms ? 4 : 12)))
        return false;

    TSet<FName> Bones = { TEXT("l_shoulder"), TEXT("r_shoulder"), TEXT("l_upperarm"),
        TEXT("r_upperarm"), TEXT("l_forearm"), TEXT("r_forearm") };
    TSet<FName> Expected = {
        TEXT("body_cbs_shoulder_z55p_l"), TEXT("body_cbs_shoulder_z55n_r"),
        TEXT("body_cbs_upperarm_z90p_l"), TEXT("body_cbs_upperarm_z90n_r"),
        TEXT("body_cbs_upperarm_y110n_l"), TEXT("body_cbs_upperarm_y110p_r"),
        TEXT("body_cbs_upperarm_y110n_z90p_l"), TEXT("body_cbs_upperarm_y110p_z90n_r"),
        TEXT("body_cbs_forearm_y75n_l"), TEXT("body_cbs_forearm_y75p_r"),
        TEXT("body_cbs_forearm_y135n_l"), TEXT("body_cbs_forearm_y135p_r")
    };
    if (bLower)
    {
        Bones = {
            TEXT("pelvis"),
            TEXT("l_thigh"),
            TEXT("l_shin"),
            TEXT("l_foot"),
            TEXT("l_toes"),
            TEXT("r_thigh"),
            TEXT("r_shin"),
            TEXT("r_foot"),
            TEXT("r_toes"),
            TEXT("spine1"),
            TEXT("spine2"),
            TEXT("spine3")
        };
        Expected = {
            TEXT("body_bs_ProportionLegsLength"),
            TEXT("body_bs_ProportionTorsoLength"),
            TEXT("body_cbs_foot_x45n_l"),
            TEXT("body_cbs_foot_x45n_r"),
            TEXT("body_cbs_foot_x65p_l"),
            TEXT("body_cbs_foot_x65p_r"),
            TEXT("body_cbs_foot_z45n_l"),
            TEXT("body_cbs_foot_z45p_r"),
            TEXT("body_cbs_pelvis_x25n"),
            TEXT("body_cbs_pelvis_x25p"),
            TEXT("body_cbs_shin_x155p_l"),
            TEXT("body_cbs_shin_x155p_r"),
            TEXT("body_cbs_shin_x90p_l"),
            TEXT("body_cbs_shin_x90p_r"),
            TEXT("body_cbs_spine1_x35p"),
            TEXT("body_cbs_spine1_z15n_l"),
            TEXT("body_cbs_spine1_z15p_r"),
            TEXT("body_cbs_spine2_x40p"),
            TEXT("body_cbs_spine2_z24n_l"),
            TEXT("body_cbs_spine2_z24p_r"),
            TEXT("body_cbs_spine3_x35p"),
            TEXT("body_cbs_spine3_z20n_l"),
            TEXT("body_cbs_spine3_z20p_r"),
            TEXT("body_cbs_thigh_x115n_l"),
            TEXT("body_cbs_thigh_x115n_r"),
            TEXT("body_cbs_thigh_x115n_z90n_r"),
            TEXT("body_cbs_thigh_x115n_z90p_l"),
            TEXT("body_cbs_thigh_x35p_l"),
            TEXT("body_cbs_thigh_x35p_r"),
            TEXT("body_cbs_thigh_x90n_l"),
            TEXT("body_cbs_thigh_x90n_r"),
            TEXT("body_cbs_thigh_z90n_r"),
            TEXT("body_cbs_thigh_z90p_l"),
            TEXT("body_cbs_toes_x40p_l"),
            TEXT("body_cbs_toes_x40p_r"),
            TEXT("body_cbs_toes_x60n_l"),
            TEXT("body_cbs_toes_x60n_r")
        };
    }
    if (bLoweredArms)
    {
        if (Data->ArmBases.Num() != 6)
            return false;
        Expected = {
            TEXT("body_cbs_upperarm_z40n_l"), TEXT("body_cbs_upperarm_z40p_r"),
            TEXT("body_cbs_upperarm_y110n_z40n_l"), TEXT("body_cbs_upperarm_y110p_z40p_r")
        };
    }
    auto IsNumeric = [](const TArray<TSharedPtr<FJsonValue>>& Array, int32 Count)
    {
        if (Array.Num() != Count)
            return false;
        for (const auto& Item : Array)
            if (Item->Type != EJson::Number || !FMath::IsFinite(Item->AsNumber()))
                return false;
        return true;
    };
    TMap<FName, FQuat> Axes;
    for (const auto& Pair : (*Bases)->Values)
    {
        const FName Bone(*Pair.Key);
        const auto& A = Pair.Value->AsArray();
        if (!Bones.Remove(Bone) || Mesh->GetRefSkeleton().FindBoneIndex(Bone) < 0 || !IsNumeric(A, 4))
            return false;
        const FQuat Q(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber(), A[3]->AsNumber());
        if (!Q.IsNormalized() || Q.ContainsNaN())
            return false;
        if (bLoweredArms)
        {
            const FQuat* Existing = Data->ArmBases.Find(Bone);
            if (!Existing || !Existing->Equals(Q, 1.e-6))
                return false;
        }
        Axes.Add(Bone, Q);
    }
    double Lift = 0.;
    FDazWidthChannel Torso, Legs;
    if (bLower)
    {
        const auto& Ref = Mesh->GetRefSkeleton();
        TArray<FTransform> Rest = Ref.GetRawRefBonePose();
        for (int32 I = 1; I < Rest.Num(); ++I)
            Rest[I] *= Rest[Ref.GetRawParentIndex(I)];

        auto ReadChannel = [&](const TCHAR* Key, FName Morph, FDazWidthChannel& Channel)
        {
            const TSharedPtr<FJsonObject>* Object;
            if (!Root->TryGetObjectField(Key, Object) || (*Object)->Values.IsEmpty())
                return false;
            TArray<FVector> Offsets;
            Offsets.Init(FVector::ZeroVector, Rest.Num());
            for (const auto& Pair : (*Object)->Values)
            {
                const FName Bone(*Pair.Key);
                const int32 Index = Ref.FindRawBoneIndex(Bone);
                const auto& V = Pair.Value->AsArray();
                if (Index == INDEX_NONE || !IsNumeric(V, 3))
                    return false;
                Offsets[Index] = FVector(V[0]->AsNumber(), V[1]->AsNumber(), V[2]->AsNumber());
            }
            // DSF center points are absolute. Unlisted children may still need
            // a local correction to cancel the displacement of their parent.
            Channel.Morph = Morph;
            for (int32 I = 0; I < Rest.Num(); ++I)
            {
                const int32 Parent = Ref.GetRawParentIndex(I);
                const FVector Local = Parent == INDEX_NONE ? Offsets[I] :
                    Rest[Parent].InverseTransformVector(Offsets[I] - Offsets[Parent]);
                if (!Local.IsNearlyZero(1.e-9))
                    Channel.LocalOffsets.Add(Ref.GetBoneName(I), Local);
            }
            return !Channel.LocalOffsets.IsEmpty();
        };
        if (!Root->TryGetNumberField(TEXT("lift"), Lift) || !FMath::IsFinite(Lift) ||
            !ReadChannel(TEXT("Torso"), TEXT("body_bs_ProportionTorsoLength"), Torso) ||
            !ReadChannel(TEXT("Legs"), TEXT("body_bs_ProportionLegsLength"), Legs))
            return false;
    }

    // Stage edits on a copy so a failed position check leaves no partial targets.
    FMeshDescription Edited(*Source);
    FSkeletalMeshAttributes Attributes(Edited);
    const auto Positions = Edited.GetVertexPositions();
    for (const auto& Pair : (*Targets)->Values)
    {
        const FName Name(*Pair.Key);
        const auto& Deltas = Pair.Value->AsArray();
        if (!Expected.Remove(Name) || Deltas.IsEmpty() || Mesh->FindMorphTarget(Name)
            || !Attributes.RegisterMorphTargetAttribute(Name, false))
            return false;
        auto Offsets = Attributes.GetVertexMorphPositionDelta(Name);
        TSet<int32> Seen;
        for (const auto& Item : Deltas)
        {
            const auto& A = Item->AsArray();
            if (!IsNumeric(A, 7) || A[0]->AsNumber() < 0 || A[0]->AsNumber() >= 25182)
                return false;
            const FVertexID Id(static_cast<int32>(A[0]->AsNumber()));
            if (Id.GetValue() != A[0]->AsNumber() || Seen.Contains(Id.GetValue()))
                return false;
            Seen.Add(Id.GetValue());
            const FVector3f Rest(A[1]->AsNumber(), A[2]->AsNumber(), A[3]->AsNumber());
            const FVector3f Delta(A[4]->AsNumber(), A[5]->AsNumber(), A[6]->AsNumber());
            if (!Edited.Vertices().IsValid(Id) || !Positions[Id].Equals(Rest, 0.001f)
                || Delta.ContainsNaN() || Rest.ContainsNaN())
                return false;
            Offsets[Id] = Delta;
        }
    }
    Mesh->Modify();
    Data->Modify();
    FMeshDescription Original = MoveTemp(*Source);
    *Source = MoveTemp(Edited);
    if (!Mesh->CommitMeshDescription(0))
    {
        *Source = MoveTemp(Original);
        return false;
    }
    if (bLower)
    {
        Data->BodyBases = MoveTemp(Axes);
        Data->LegLift = Lift;
        Data->Torso = MoveTemp(Torso);
        Data->Legs = MoveTemp(Legs);
    }
    else if (bLoweredArms)
        Data->bHasLoweredArms = true;
    else
        Data->ArmBases = MoveTemp(Axes);
    Mesh->PostEditChange();
    Mesh->MarkPackageDirty();
    return true;
}

bool UDazArmImport::ImportArmSet(USkeletalMesh* Mesh, const FString& ArmJson)
{
    return ImportSet(Mesh, ArmJson, false);
}

bool UDazArmImport::ImportLowerSet(USkeletalMesh* Mesh, const FString& ShapeJson)
{
    return ImportSet(Mesh, ShapeJson, true);
}

bool UDazArmImport::ImportLoweredArms(USkeletalMesh* Mesh, const FString& ShapeJson)
{
    return ImportSet(Mesh, ShapeJson, false, true);
}

bool UDazArmImport::ImportLengthFollowers(USkeletalMesh* Mesh, const FString& Filename)
{
    if (!Mesh || Mesh->GetLODNum() != 1)
        return false;
    const auto* Data = Mesh->GetAssetUserData<UDazWidthData>();
    FMeshDescription* Source = Mesh->GetMeshDescription(0);
    if (!Data || !Source || Data->Torso.Morph.IsNone() || Data->Legs.Morph.IsNone())
        return false;

    // G9LF0001: one row per follower vertex, in source order. The three float32
    // vectors are rest, torso delta and leg delta in UE cm without actor lift.
    constexpr int32 First = 25182;
    constexpr int32 Header = 8;
    constexpr int32 Stride = 9 * sizeof(float);
    const int32 Count = Source->Vertices().Num();
    TArray<uint8> Bytes;
    if (Count <= First || !FFileHelper::LoadFileToArray(Bytes, *Filename) ||
        Bytes.Num() != Header + int64(Count - First) * Stride ||
        FMemory::Memcmp(Bytes.GetData(), "G9LF0001", Header) != 0)
        return false;

    FMeshDescription Edited(*Source);
    FSkeletalMeshAttributes Attributes(Edited);
    if (!Attributes.HasMorphTargetPositionsAttribute(Data->Torso.Morph) ||
        !Attributes.HasMorphTargetPositionsAttribute(Data->Legs.Morph))
        return false;
    const auto Positions = Edited.GetVertexPositions();
    auto Torso = Attributes.GetVertexMorphPositionDelta(Data->Torso.Morph);
    auto Legs = Attributes.GetVertexMorphPositionDelta(Data->Legs.Morph);
    for (int32 I = First; I < Count; ++I)
    {
        const FVertexID Id(I);
        float Row[9];
        FMemory::Memcpy(Row, Bytes.GetData() + Header + (I - First) * Stride, Stride);
        for (float Value : Row)
            if (!FMath::IsFinite(Value))
                return false;
        const FVector3f Rest(Row[0], Row[1], Row[2]);
        if (!Edited.Vertices().IsValid(Id) || !Positions[Id].Equals(Rest, .001f)
            || !Torso[Id].IsZero() || !Legs[Id].IsZero())
            return false;
        Torso[Id] = FVector3f(Row[3], Row[4], Row[5]);
        Legs[Id] = FVector3f(Row[6], Row[7], Row[8]);
    }

    Mesh->Modify();
    FMeshDescription Original = MoveTemp(*Source);
    *Source = MoveTemp(Edited);
    if (!Mesh->CommitMeshDescription(0))
    {
        *Source = MoveTemp(Original);
        return false;
    }
    Mesh->PostEditChange();
    Mesh->MarkPackageDirty();
    return true;
}
