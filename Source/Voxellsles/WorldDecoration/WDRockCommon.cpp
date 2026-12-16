// WDRockCommon.cpp - Rock generation helpers (WD-006)
#include "WDRockCommon.h"

#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Common/WDRegion.h"
#include "Common/WDDistribution.h"
#include "Common/WDPlacement.h"
#include "Common/WDTerrain.h"
#include "WDRockSplineActors.h"
#include "Components/SplineComponent.h"
#include "../Terrain/IslandTerrainData.h"

TSharedPtr<const FIslandTerrainDataProvider> WDRock::ResolveProvider(UPCGComponent* ExecutionComponent, APCGVolume* SourceVolume, UPCGComponent* SourceComponent)
{
	UPCGComponent* Target = nullptr;
	if (SourceVolume)
	{
		Target = SourceVolume->GetComponentByClass<UPCGComponent>();
	}
	if (!Target && SourceComponent)
	{
		Target = SourceComponent;
	}
	if (!Target)
	{
		Target = ExecutionComponent;
	}
	if (!Target)
	{
		return nullptr;
	}
	return FIslandTerrainRegistry::Get().Find(Target);
}

APCGVolume* WDRock::FindTerrainVolume(UWorld* World, const FString& VolumeActorName)
{
	if (!World || VolumeActorName.IsEmpty())
	{
		return nullptr;
	}
	for (TActorIterator<APCGVolume> It(World); It; ++It)
	{
		APCGVolume* Volume = *It;
		if (Volume && (Volume->GetFName().ToString() == VolumeActorName
			|| Volume->GetActorNameOrLabel() == VolumeActorName))
		{
			return Volume;
		}
	}
	return nullptr;
}

TSharedPtr<const FIslandTerrainDataProvider> WDRock::ResolveProviderByName(UWorld* World, const FString& VolumeActorName, UPCGComponent* ExecutionComponent)
{
	APCGVolume* Volume = FindTerrainVolume(World, VolumeActorName);
	if (Volume)
	{
		if (TSharedPtr<const FIslandTerrainDataProvider> P = ResolveProvider(ExecutionComponent, Volume, nullptr))
		{
			return P;
		}
	}
	return ResolveProvider(ExecutionComponent, nullptr, nullptr);
}

static void SampleSplinePolygon(const USplineComponent* Spline, TArray<FVector2D>& OutPolygon)
{
	OutPolygon.Reset();
	if (!Spline || Spline->GetNumberOfSplinePoints() < 3)
	{
		return;
	}
	const float Length = Spline->GetSplineLength();
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Length / 200.0f), 8, 1024);
	for (int32 i = 0; i < Steps; ++i)
	{
		const float Alpha = static_cast<float>(i) / static_cast<float>(Steps);
		const FVector P = Spline->GetLocationAtDistanceAlongSpline(Alpha * Length, ESplineCoordinateSpace::World);
		OutPolygon.Add(FVector2D(P.X, P.Y));
	}
}

bool WDRock::BuildMainSpline(UWorld* World, FWDRockMainSplineInfo& OutInfo)
{
	OutInfo = FWDRockMainSplineInfo();
	if (!World)
	{
		return true;
	}
	for (TActorIterator<AWDRockMainSpline> It(World); It; ++It)
	{
		AWDRockMainSpline* Actor = *It;
		if (!Actor || !Actor->Spline)
		{
			continue;
		}
		if (!Actor->Spline->IsClosedLoop())
		{
			OutInfo.bPresent = true;
			OutInfo.bValid = false;
			OutInfo.Error = TEXT("Main spline is not a closed loop.");
			return false;
		}
		SampleSplinePolygon(Actor->Spline, OutInfo.Polygon);
		if (OutInfo.Polygon.Num() < 3)
		{
			OutInfo.bPresent = true;
			OutInfo.bValid = false;
			OutInfo.Error = TEXT("Main spline polygon has fewer than 3 points.");
			return false;
		}
		OutInfo.bPresent = true;
		OutInfo.bValid = true;
		for (const FVector2D& P : OutInfo.Polygon)
		{
			OutInfo.Bounds += P;
		}
		return true;
	}
	return true;
}

void WDRock::BuildArtRegions(UWorld* World, TArray<FWDRockArtRegionInfo>& OutRegions)
{
	OutRegions.Reset();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AWDRockArtRegion> It(World); It; ++It)
	{
		AWDRockArtRegion* Actor = *It;
		if (!Actor || !Actor->Spline || !Actor->Spline->IsClosedLoop())
		{
			continue;
		}
		FWDRockArtRegionInfo Info;
		Info.RegionId = Actor->RegionId;
		Info.Mode = Actor->Mode;
		Info.DensityMultiplier = Actor->DensityMultiplier;
		Info.ClusterSizeMultiplier = Actor->ClusterSizeMultiplier;
		Info.RockScaleMultiplier = Actor->RockScaleMultiplier;
		Info.EdgeFalloffCm = Actor->EdgeFalloffCm;
		Info.Priority = Actor->Priority;
		Info.bOverrideComposition = Actor->bOverrideComposition;
		for (int32 i = 0; i < 4; ++i)
		{
			Info.CompositionWeights[i] = Actor->CompositionWeights.IsValidIndex(i) ? Actor->CompositionWeights[i] : 1.0f;
		}
		SampleSplinePolygon(Actor->Spline, Info.Polygon);
		if (Info.Polygon.Num() < 3)
		{
			continue;
		}
		for (const FVector2D& P : Info.Polygon)
		{
			Info.Bounds += P;
		}
		OutRegions.Add(MoveTemp(Info));
	}
}

bool WDRock::PointInPolygon(const TArray<FVector2D>& Polygon, const FVector2D& P)
{
	return WDRegion::Contains(Polygon, P);
}

float WDRock::DistanceToPolygonEdge(const TArray<FVector2D>& Polygon, const FVector2D& P)
{
	return WDRegion::DistanceToEdge(Polygon, P);
}

float WDRock::ArtRegionWeight(const FWDRockArtRegionInfo& Region, const FVector2D& P)
{
	return WDRegion::EdgeWeight(Region.Polygon, Region.EdgeFalloffCm, P);
}

float WDRock::RockDensity(float CoastMeters, float HeightCm, float Noise01)
{
	return WDDistribution::CoastDensity(CoastMeters, HeightCm, Noise01);
}

float WDRock::MacroSlope(const FIslandTerrainDataProvider& Provider, const FVector& World, float RadiusCm)
{
	return WDPlacement::MacroSlope(Provider, World, RadiusCm);
}

void WDRock::RockCompositionWeights(float CoastMeters, float HeightCm, float SlopeRatio, float OutWeights[4])
{
	// Four rock compositions: 0=Boulder,1=Spire,2=Flat,3=Coast.
	float Boulder = 0.0f;
	float Spire = 0.0f;
	float Flat = 0.0f;
	float Coast = 0.0f;

	const float Steep = FMath::Clamp(SlopeRatio / 0.45f, 0.0f, 1.0f);

	// Steep / mid-slope favours boulder and spire; flat/low favours flat and coast.
	Boulder = 0.35f + 0.65f * Steep;
	Spire = 0.15f + 0.55f * Steep;
	Flat = 0.65f - 0.35f * Steep;

	if (CoastMeters < 25.0f)
	{
		Coast = 1.0f;
		Boulder *= 0.4f;
		Spire *= 0.3f;
	}
	else if (CoastMeters < 60.0f)
	{
		const float T = (CoastMeters - 25.0f) / 35.0f;
		Coast = 1.0f - T;
		Boulder *= 0.6f + 0.4f * T;
	}

	// High altitude reduces coast/flat, keeps boulder/spire.
	if (HeightCm > 2500.0f)
	{
		const float T = FMath::Clamp((HeightCm - 2500.0f) / 1500.0f, 0.0f, 1.0f);
		Flat *= 1.0f - 0.5f * T;
		Coast *= 1.0f - 0.6f * T;
		Spire *= 1.0f + 0.4f * T;
	}

	OutWeights[0] = FMath::Max(0.0f, Boulder);
	OutWeights[1] = FMath::Max(0.0f, Spire);
	OutWeights[2] = FMath::Max(0.0f, Flat);
	OutWeights[3] = FMath::Max(0.0f, Coast);

	const float Sum = OutWeights[0] + OutWeights[1] + OutWeights[2] + OutWeights[3];
	if (Sum <= 0.0001f)
	{
		OutWeights[0] = OutWeights[1] = OutWeights[2] = OutWeights[3] = 0.25f;
		return;
	}
	for (int32 i = 0; i < 4; ++i)
	{
		OutWeights[i] /= Sum;
	}
}

int32 WDRock::PickWeighted(const float* Weights, int32 Count, FRandomStream& Stream)
{
	float Sum = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		Sum += FMath::Max(0.0f, Weights[i]);
	}
	if (Sum <= 0.0f)
	{
		return 0;
	}
	float R = Stream.FRandRange(0.0f, Sum);
	for (int32 i = 0; i < Count; ++i)
	{
		R -= FMath::Max(0.0f, Weights[i]);
		if (R <= 0.0f)
		{
			return i;
		}
	}
	return Count - 1;
}

float WDRock::RockWeight(const FWDRockProfile& Profile, float CoastMeters, float HeightCm, float SlopeRatio)
{
	if (CoastMeters < Profile.MinCoastCells || CoastMeters > Profile.MaxCoastCells)
	{
		return 0.0f;
	}
	if (HeightCm < Profile.MinHeightCm || HeightCm > Profile.MaxHeightCm)
	{
		return 0.0f;
	}
	if (SlopeRatio > Profile.MaxSlopeRatio)
	{
		return 0.0f;
	}
	return Profile.Weight;
}
