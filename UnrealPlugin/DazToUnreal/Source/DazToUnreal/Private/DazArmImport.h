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

    /** Add matched Genesis 9 length channels and lower-body correctives. */
    UFUNCTION(BlueprintCallable, Category="Daz|Shape")
    static bool ImportLowerSet(USkeletalMesh* Mesh, const FString& ShapeJson);

    /** Add the four lowered-arm correctives after ImportArmSet. */
    UFUNCTION(BlueprintCallable, Category="Daz|Shape")
    static bool ImportLoweredArms(USkeletalMesh* Mesh, const FString& ShapeJson);

    /** Fill existing length channels for the matched, appended follower vertices only. */
    UFUNCTION(BlueprintCallable, Category="Daz|Shape")
    static bool ImportLengthFollowers(USkeletalMesh* Mesh, const FString& Filename);
};
