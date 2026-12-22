#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DazArmImport.generated.h"

UCLASS()
class UDazArmImport : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    /** Apply a pre-matched Genesis 9 arm set to a private, single-LOD mesh. */
    UFUNCTION(BlueprintCallable, Category="Daz|Shape")
    static bool ImportArmSet(USkeletalMesh* Mesh, const FString& ArmJson);
};
