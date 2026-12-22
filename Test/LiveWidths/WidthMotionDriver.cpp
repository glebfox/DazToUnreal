#include "WidthMotionDriver.h"
#include "DazMorphActor.h"

AWidthMotionDriver::AWidthMotionDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PrePhysics;
}

void AWidthMotionDriver::BeginPlay()
{
    Super::BeginPlay();
    if (IsValid(Target))
        InitialLocation = Target->GetActorLocation();
    if (IsValid(Target))
        Target->GetSkeletalMeshComponent()->AddTickPrerequisiteActor(this);
}

void AWidthMotionDriver::RestartTrack(bool bPlay)
{
    Seconds = 0.;
    bRunning = bPlay;
}

void AWidthMotionDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!IsValid(Target) || Samples.Num() != 181)
        return;

    if (bRunning)
        Seconds = FMath::Fmod(Seconds + DeltaSeconds, 6.);
    double Frame = Seconds * 30.;
    if (FMath::Abs(Frame - FMath::RoundToDouble(Frame)) < 0.0001)
        Frame = FMath::RoundToDouble(Frame);
    const int32 Index = FMath::Clamp(FMath::FloorToInt(Frame), 0, 179);
    const FVector2D Width = FMath::Lerp(Samples[Index], Samples[Index + 1], Frame - Index);
    if (auto* Mesh = Cast<UDazMorphMeshComponent>(Target->GetSkeletalMeshComponent()))
    {
        if (bLengths)
            Target->SetActorLocation(InitialLocation + FVector(0, 0, Mesh->SetDazLengths(Width.X, Width.Y)));
        else
            Mesh->SetDazWidths(Width.X, Width.Y);
    }
}
