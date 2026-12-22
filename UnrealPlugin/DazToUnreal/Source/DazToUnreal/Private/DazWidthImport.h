#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class USkeletalMesh;

namespace DazWidthImport
{
    void Update(USkeletalMesh& Mesh, const FJsonObject& Dtu, const TMap<FString, FString>& MorphMappings,
        bool bNativeSkeleton);
}
