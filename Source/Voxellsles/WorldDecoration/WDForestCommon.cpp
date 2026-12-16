#include "WDForestCommon.h"
#include "Common/WDRegion.h"
#include "Common/WDPlacement.h"
#include "Common/WDDistribution.h"


#include "WDForestSplineActors.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/SplineComponent.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "../Terrain/IslandTerrainData.h"


namespace WDForest
{
	TSharedPtr<const FIslandTerrainDataProvider> ResolveProvider(UPCGComponent* ExecutionComponent,
		APCGVolume* SourceVolume, UPCGComponent* SourceComponent)
	{
		UPCGComponent* Target = nullptr;
		if (SourceVolume && SourceVolume->PCGComponent)
		{
			Target = SourceVolume->PCGComponent;
		}
		else if (SourceComponent)
		{
			Target = SourceComponent;
		}
		else
		{
			Target = ExecutionComponent;
		}
		if (!Target)
		{
			return nullptr;
		}
		return FIslandTerrainRegistry::Get().Find(Target);
	}

	APCGVolume* FindTerrainVolume(UWorld* World, const FString& VolumeActorName)
	{
		if (!World || VolumeActorName.IsEmpty())
		{
			return nullptr;
		}
		const FName Wanted(*VolumeActorName);
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			APCGVolume* Volume = *It;
			if (!Volume)
			{
				continue;
			}
			if (Volume->GetFName() == Wanted || Volume->GetActorNameOrLabel().Equals(VolumeActorName, ESearchCase::IgnoreCase))
			{
				return Volume;
			}
		}
		return nullptr;
	}

	TSharedPtr<const FIslandTerrainDataProvider> ResolveProviderByName(UWorld* World,
		const FString& VolumeActorName, UPCGComponent* ExecutionComponent)
	{
		if (APCGVolume* Volume = FindTerrainVolume(World, VolumeActorName))
		{
			if (TSharedPtr<const FIslandTerrainDataProvider> Provider =
				ResolveProvider(ExecutionComponent, Volume, nullptr))
			{
				return Provider;
			}
		}
		return ResolveProvider(ExecutionComponent, nullptr, nullptr);
	}

	static void SampleSplinePolygon(const USplineComponent* Spline, TArray<FVector2D>& OutPolygon)
	{
		OutPolygon.Reset();
		if (!Spline)
		{
			return;
		}
		const float Length = Spline->GetSplineLength();
		if (Length <= 1.0f)
		{
			return;
		}
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(Length / 200.0f), 8, 1024);
		OutPolygon.Reserve(Steps);
		for (int32 i = 0; i < Steps; ++i)
		{
			const FVector P = Spline->GetLocationAtDistanceAlongSpline(Length * i / Steps, ESplineCoordinateSpace::World);
			OutPolygon.Emplace(P.X, P.Y);
		}
	}

	bool BuildMainSpline(UWorld* World, FWDMainSplineInfo& OutInfo)
	{
		OutInfo = FWDMainSplineInfo();
		if (!World)
		{
			return false;
		}
		for (TActorIterator<AWDForestMainSpline> It(World); It; ++It)
		{
			AWDForestMainSpline* Actor = *It;
			if (!Actor || !Actor->Spline)
			{
				continue;
			}
			OutInfo.bPresent = true;
			if (!Actor->Spline->IsClosedLoop())
			{
				OutInfo.bValid = false;
				OutInfo.Error = TEXT("Main spline must be a closed loop.");
				return false;
			}
			SampleSplinePolygon(Actor->Spline, OutInfo.Polygon);
			if (OutInfo.Polygon.Num() < 3)
			{
				OutInfo.bValid = false;
				OutInfo.Error = TEXT("Main spline has too few sampled points.");
				return false;
			}
			for (const FVector2D& P : OutInfo.Polygon)
			{
				OutInfo.Bounds += P;
			}
			OutInfo.bValid = true;
			return true;
		}
		return true;
	}

	void BuildArtRegions(UWorld* World, TArray<FWDArtRegionInfo>& OutRegions)
	{
		OutRegions.Reset();
		if (!World)
		{
			return;
		}
		int32 AutoId = 0;
		for (TActorIterator<AWDForestArtRegion> It(World); It; ++It)
		{
			AWDForestArtRegion* Actor = *It;
			if (!Actor || !Actor->Spline || !Actor->Spline->IsClosedLoop())
			{
				continue;
			}
			FWDArtRegionInfo Info;
			Info.RegionId = Actor->RegionId != 0 ? Actor->RegionId : (++AutoId);
			Info.Mode = Actor->Mode;
			Info.DensityMultiplier = Actor->DensityMultiplier;
			Info.ClusterSizeMultiplier = Actor->ClusterSizeMultiplier;
			Info.TreeScaleMultiplier = Actor->TreeScaleMultiplier;
			Info.EdgeFalloffCm = Actor->EdgeFalloffCm;
			Info.Priority = Actor->Priority;
			Info.bOverrideComposition = Actor->bOverrideComposition;
			for (int32 i = 0; i < 4; ++i)
			{
				Info.CompositionWeights[i] = Actor->CompositionWeights.IsValidIndex(i) ? Actor->CompositionWeights[i] : 0.0f;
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
			OutRegions.Add(Info);
		}
	}

	bool PointInPolygon(const TArray<FVector2D>& Polygon, const FVector2D& P)
	{
		return WDRegion::Contains(Polygon, P);
	}

	float DistanceToPolygonEdge(const TArray<FVector2D>& Polygon, const FVector2D& P)
	{
		return WDRegion::DistanceToEdge(Polygon, P);
	}

	float ArtRegionWeight(const FWDArtRegionInfo& Region, const FVector2D& P)
	{
		return WDRegion::EdgeWeight(Region.Polygon, Region.EdgeFalloffCm, P);
	}

	float ClusterDensity(float CoastMeters, float HeightCm, float Noise01)
	{
		return WDDistribution::CoastDensity(CoastMeters, HeightCm, Noise01);
	}

	float MacroSlope(const FIslandTerrainDataProvider& Provider, const FVector& World, float RadiusCm)
	{
		return WDPlacement::MacroSlope(Provider, World, RadiusCm);
	}

	void CompositionWeights(float CoastMeters, float HeightCm, float SlopeRatio, float OutWeights[4])
	{
		for (int32 i = 0; i < 4; ++i)
		{
			OutWeights[i] = 0.0f;
		}
		if (CoastMeters < 25.0f)
		{
			OutWeights[0] = 1.0f;
		}
		else if (CoastMeters < 60.0f)
		{
			const float T = (CoastMeters - 25.0f) / 35.0f;
			OutWeights[0] = 1.0f - T;
			OutWeights[1] = T;
		}
		else if (CoastMeters < 100.0f)
		{
			const float T = (CoastMeters - 60.0f) / 40.0f;
			OutWeights[1] = 1.0f - T * 0.5f;
			OutWeights[3] = T * 0.5f;
		}
		else
		{
			const float Conifer = HeightCm > 1000.0f ? FMath::Clamp((HeightCm - 1000.0f) / 1200.0f, 0.0f, 0.8f) : 0.0f;
			OutWeights[1] = 1.0f - Conifer;
			OutWeights[2] = Conifer * 0.6f;
			OutWeights[3] = Conifer * 0.4f + 0.35f;
			OutWeights[1] *= 0.65f;
		}
		const float Steep = FMath::Clamp(SlopeRatio / 0.45f, 0.0f, 1.0f);
		OutWeights[0] *= FMath::Lerp(1.0f, 0.0f, Steep);
		OutWeights[1] *= FMath::Lerp(1.0f, 0.4f, Steep);
		OutWeights[2] *= FMath::Lerp(1.0f, 1.3f, Steep);
		OutWeights[3] *= FMath::Lerp(1.0f, 1.2f, Steep);
		float Sum = 0.0f;
		for (int32 i = 0; i < 4; ++i) Sum += OutWeights[i];
		if (Sum <= SMALL_NUMBER)
		{
			OutWeights[3] = 1.0f;
		}
		else
		{
			for (int32 i = 0; i < 4; ++i) OutWeights[i] /= Sum;
		}
	}

	int32 PickWeighted(const float* Weights, int32 Count, FRandomStream& Stream)
	{
		float Sum = 0.0f;
		for (int32 i = 0; i < Count; ++i) Sum += FMath::Max(0.0f, Weights[i]);
		if (Sum <= SMALL_NUMBER)
		{
			return 0;
		}
		float R = Stream.FRandRange(0.0f, Sum);
		for (int32 i = 0; i < Count; ++i)
		{
			R -= FMath::Max(0.0f, Weights[i]);
			if (R <= 0.0f) return i;
		}
		return Count - 1;
	}

	FVector SnapToVoxelCenter(const FVector& In, float BlockSizeCm)
	{
		return WDPlacement::SnapCenter(In, BlockSizeCm);
	}

	FVector SnapToVoxelCorner(const FVector& In, float BlockSizeCm)
	{
		return WDPlacement::SnapCorner(In, BlockSizeCm);
	}
}

float WDForest::SpeciesWeight(const FWDTreeProfile& Profile, float CoastMeters, float HeightCm, float SlopeRatio)
{
	if (CoastMeters < Profile.MinCoastCells || CoastMeters > Profile.MaxCoastCells) return 0.0f;
	if (HeightCm < Profile.MinHeightCm || HeightCm > Profile.MaxHeightCm) return 0.0f;
	if (SlopeRatio > Profile.MaxSlopeRatio) return 0.0f;

	const bool bCoastal = Profile.MaxCoastCells < 60.0f;
	const bool bHighland = Profile.MinHeightCm > 900.0f;
	float Env = 1.0f;
	if (bCoastal)
	{
		// Coastal species fade smoothly inland instead of stopping at a hard line.
		Env = FMath::Lerp(1.0f, 0.12f, FMath::Clamp((CoastMeters - 18.0f) / 45.0f, 0.0f, 1.0f));
	}
	else if (bHighland)
	{
		Env = FMath::Lerp(0.25f, 1.0f, FMath::Clamp((HeightCm - 900.0f) / 1400.0f, 0.0f, 1.0f));
	}
	else
	{
		// Inland broadleaf species are sparse on the open beach.
		Env = FMath::Lerp(0.10f, 1.0f, FMath::Clamp((CoastMeters - 10.0f) / 30.0f, 0.0f, 1.0f));
	}
	return FMath::Max(0.0f, Profile.Weight) * Env;
}
