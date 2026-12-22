#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WidthMotionDriver.generated.h"

class ADazMorphActor;

/** Test-only clock for a six-second clip at unit play rate. */
UCLASS()
class AWidthMotionDriver : public AActor
{
    GENERATED_BODY()
public:
    AWidthMotionDriver();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(EditInstanceOnly, Category="Test")
    TObjectPtr<ADazMorphActor> Target;

    UPROPERTY(EditAnywhere, Category="Test")
    TArray<FVector2D> Samples;

    UFUNCTION(BlueprintCallable, Category="Test")
    void RestartTrack(bool bPlay);

    UPROPERTY(EditAnywhere, Category="Test")
    bool bLengths = false;

    /** Unlifted component XYZ at unit scale, plus support weight. */
    UPROPERTY(EditAnywhere, Category="Test")
    TArray<FVector4> LeftGoals;

    UPROPERTY(EditAnywhere, Category="Test")
    TArray<FVector4> RightGoals;

    UPROPERTY(EditAnywhere, Category="Test")
    FVector2D AnkleHeightPerUnit = FVector2D::ZeroVector;

private:
    FVector InitialLocation = FVector::ZeroVector;
    bool bRunning = true;
    double Seconds = 0.;
};
