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

private:
    FVector InitialLocation = FVector::ZeroVector;
    bool bRunning = true;
    double Seconds = 0.;
};
