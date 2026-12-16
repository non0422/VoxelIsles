#include "WDForestSplineActors.h"

#include "Components/SplineComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WDForestSplineActors)

AWDForestMainSpline::AWDForestMainSpline()
{
	PrimaryActorTick.bCanEverTick = false;
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	SetRootComponent(Spline);
	Spline->SetClosedLoop(true);
	Tags.Add(TEXT("WDForestMainSpline"));
}

AWDForestArtRegion::AWDForestArtRegion()
{
	PrimaryActorTick.bCanEverTick = false;
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	SetRootComponent(Spline);
	Spline->SetClosedLoop(true);
	Tags.Add(TEXT("WDForestArtRegion"));
}
