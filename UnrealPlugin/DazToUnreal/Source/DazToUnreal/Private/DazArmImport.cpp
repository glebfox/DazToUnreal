#include "DazArmImport.h"
#include "DazMorphActor.h"
#include "Engine/SkeletalMesh.h"
#include "MeshDescription.h"
#include "SkeletalMeshAttributes.h"
#include "Serialization/JsonSerializer.h"

bool UDazArmImport::ImportArmSet(USkeletalMesh* Mesh, const FString& ArmJson)
{
    if (!Mesh || Mesh->GetLODNum() != 1)
        return false;
    UDazWidthData* Data = Mesh->GetAssetUserData<UDazWidthData>();
    FMeshDescription* Source = Mesh->GetMeshDescription(0);
    TSharedPtr<FJsonObject> Root;
    if (!Data || !Source || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ArmJson), Root) || !Root)
        return false;
    const TSharedPtr<FJsonObject>* Bases;
    const TSharedPtr<FJsonObject>* Targets;
    if (!Root->TryGetObjectField(TEXT("bases"), Bases) || (*Bases)->Values.Num() != 6 ||
        !Root->TryGetObjectField(TEXT("targets"), Targets) || (*Targets)->Values.Num() != 12)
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
        Axes.Add(Bone, Q);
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
    Data->ArmBases = MoveTemp(Axes);
    Mesh->PostEditChange();
    Mesh->MarkPackageDirty();
    return true;
}
