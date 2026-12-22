#pragma once

#include "CoreMinimal.h"
#include "Animation/SkeletalMeshActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetUserData.h"
#include "DazMorphActor.generated.h"

USTRUCT()
struct DAZMORPHRUNTIME_API FDazWidthChannel
{
    GENERATED_BODY()

    UPROPERTY()
    FName Morph;

    // Local translations per unit of morph weight, expressed in the parent's rest axes.
    UPROPERTY()
    TMap<FName, FVector> LocalOffsets;
};

UCLASS()
class DAZMORPHRUNTIME_API UDazWidthData : public UAssetUserData
{
    GENERATED_BODY()
public:
    UPROPERTY()
    FDazWidthChannel Chest;

    UPROPERTY()
    FDazWidthChannel Shoulders;

    UPROPERTY()
    TMap<FName, FQuat> ArmBases;
};

/** Opt-in Genesis 9 width support for the reference pose and skeleton-retargeted clips. */
UCLASS(ClassGroup=(Daz), meta=(BlueprintSpawnableComponent))
class DAZMORPHRUNTIME_API UDazMorphMeshComponent : public USkeletalMeshComponent
{
    GENERATED_BODY()
public:
    UDazMorphMeshComponent();
    virtual void FinalizeBoneTransform() override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Daz|Shape")
    bool bDazArmCorrectives = true;
    virtual void RefreshBoneTransforms(FActorComponentTickFunction* TickFunction = nullptr) override;

    UFUNCTION(BlueprintCallable, Category="Daz|Shape")
    void SetDazWidths(float ChestWidth, float ShoulderWidth);

private:
    void UpdateWidthPose();
    TWeakObjectPtr<UDazWidthData> AppliedData;
    TWeakPtr<FSkelMeshRefPoseOverride> AppliedPose;
    FVector2f AppliedWeights = FVector2f::ZeroVector;
};

/** Set the imported mesh, then adjust the two shape controls in Details. */
UCLASS()
class DAZMORPHRUNTIME_API ADazMorphActor : public ASkeletalMeshActor
{
    GENERATED_BODY()
public:
    explicit ADazMorphActor(const FObjectInitializer& Init);
    virtual void PostRegisterAllComponents() override;
    virtual void OnConstruction(const FTransform& Transform) override;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Daz|Shape", meta=(ClampMin="0", ClampMax="1"))
    float ChestWidth = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Daz|Shape", meta=(ClampMin="0", ClampMax="1"))
    float ShoulderWidth = 0.f;

private:
    void ApplyWidths();
};
