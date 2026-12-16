// WDRockSplineActors.cpp (WD-006)
#include "WDRockSplineActors.h"

#include "Components/SplineComponent.h"

AWDRockMainSpline::AWDRockMainSpline()
{
	PrimaryActorTick.bCanEverTick = false;
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	SetRootComponent(Spline);
	Spline->SetClosedLoop(true);
	Tags.Add(TEXT("WDRockMainSpline"));
}

AWDRockArtRegion::AWDRockArtRegion()
{
	PrimaryActorTick.bCanEverTick = false;
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	SetRootComponent(Spline);
	Spline->SetClosedLoop(true);
	Tags.Add(TEXT("WDRockArtRegion"));
}

#include UE_INLINE_GENERATED_CPP_BY_NAME(WDRockSplineActors)
