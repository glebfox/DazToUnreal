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
    {
        Seconds += DeltaSeconds;
        if (Seconds > 6.00001)
            Seconds = FMath::Fmod(Seconds, 6.);
    }
    double Frame = FMath::Min(180., Seconds * 30.);
    if (FMath::Abs(Frame - FMath::RoundToDouble(Frame)) < 0.0001)
        Frame = FMath::RoundToDouble(Frame);
    const int32 Index = FMath::Clamp(FMath::FloorToInt(Frame), 0, 179);
    const FVector2D Width = FMath::Lerp(Samples[Index], Samples[Index + 1], Frame - Index);
    if (auto* Mesh = Cast<UDazMorphMeshComponent>(Target->GetSkeletalMeshComponent()))
    {
        if (bLengths)
        {
            const double Lift = Mesh->SetDazLengths(Width.X, Width.Y);
            Target->SetActorLocation(InitialLocation + FVector(0, 0, Lift));
            if (LeftGoals.Num() == 181 && RightGoals.Num() == 181)
            {
                auto Sample = [&](const TArray<FVector4>& Goals, double AnkleHeight)
                {
                    FVector4 Goal = FMath::Lerp(Goals[Index], Goals[Index + 1], Frame - Index);
                    Goal.Z += AnkleHeight * Width.Y - Lift;
                    return Goal;
                };
                const auto Left = Sample(LeftGoals, AnkleHeightPerUnit.X);
                const auto Right = Sample(RightGoals, AnkleHeightPerUnit.Y);
                Mesh->SetDazFootGoals(FVector(Left), FVector(Right), FVector2D(Left.W, Right.W));
            }
            else
                Mesh->SetDazFootGoals(FVector::ZeroVector, FVector::ZeroVector, FVector2D::ZeroVector);
        }
        else
            Mesh->SetDazWidths(Width.X, Width.Y);
    }
}
