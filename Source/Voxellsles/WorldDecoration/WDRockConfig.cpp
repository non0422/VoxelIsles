// WDRockConfig.cpp - Rock DataAssets (WD-006)
#include "WDRockConfig.h"

#include "WDRockCommon.h"

const FWDRockProfile* UWDCRockProfiles::Find(const FString& Name) const
{
	for (const FWDRockProfile& P : RockProfiles)
	{
		if (P.Name == Name)
		{
			return &P;
		}
	}
	return nullptr;
}

bool UWDCRockCompositions::Allows(const TArray<FWDRockArtRegionInfo>& Regions, const FVector2D& XY, const FString& Name, int32& Id) const
{
	const FWDRockArtRegionInfo* Winner = nullptr;
	for (const FWDRockArtRegionInfo& Region : Regions)
	{
		if (!WDRock::PointInPolygon(Region.Polygon, XY))
		{
			continue;
		}
		if (Region.Mode == EWDRockArtMode::Exclude)
		{
			return false;
		}
		if (Region.Mode == EWDRockArtMode::Replace && Region.bOverrideComposition)
		{
			if (!Winner || Region.Priority >= Winner->Priority)
			{
				Winner = &Region;
			}
		}
	}

	if (!Winner)
	{
		return true;
	}

	for (int32 i = 0; i < Compositions.Num(); ++i)
	{
		const FWDRockComposition& C = Compositions[i];
		if (Winner->CompositionWeights[i % 4] <= 0.0f)
		{
			continue;
		}
		if (C.MainRocks.Contains(Name) || C.CompanionRocks.Contains(Name))
		{
			Id = i;
			return true;
		}
	}
	return false;
}

#if WITH_EDITOR
void UWDCRockProfiles::InitializeCatalog()
{
	RockProfiles.Reset();

	auto AddProfile = [this](const TCHAR* Name, EWDRockClass Class, float ScaleMin, float ScaleMax,
		float Radius, float Pivot, bool bCollision, int32 MinCoast, int32 MaxCoast,
		float MinHeight, float MaxHeight, float MaxSlope, float Weight = 1.0f, float RockHeight = 0.0f)
	{
		FWDRockProfile P;
		P.Name = Name;
		P.Mesh = FSoftObjectPath(FString::Printf(TEXT("/Game/NatureKit/Meshes/%s.%s"), Name, Name));
		P.Class = Class;
		P.ScaleMin = ScaleMin;
		P.ScaleMax = ScaleMax;
		P.RadiusCm = Radius;
		P.PivotOffsetCm = Pivot;
		P.bCollision = bCollision;
		P.MinCoastCells = MinCoast;
		P.MaxCoastCells = MaxCoast;
		P.MinHeightCm = MinHeight;
		P.MaxHeightCm = MaxHeight;
		P.MaxSlopeRatio = MaxSlope;
		P.Weight = Weight;
		P.RockHeightCm = RockHeight;
		RockProfiles.Add(MoveTemp(P));
	};

	// Giant landmark rocks (largest, sparse, placed only in wide open supported areas).
	AddProfile(TEXT("cliff_block_sandstone"), EWDRockClass::Giant, 2.2f, 3.2f, 240.0f, -40.0f, true, 0, 10000, 120.0f, 4500.0f, 0.60f, 1.0f, 320.0f);
	AddProfile(TEXT("rock_large"), EWDRockClass::Giant, 2.0f, 2.8f, 200.0f, -30.0f, true, 0, 10000, 120.0f, 4500.0f, 0.60f, 1.0f, 260.0f);

	// Large landmark rocks (collision enabled).
	AddProfile(TEXT("rock_spires"), EWDRockClass::Large, 1.4f, 2.0f, 130.0f, -20.0f, true, 0, 10000, 200.0f, 4500.0f, 0.65f, 1.0f, 220.0f);
	AddProfile(TEXT("rock_standing"), EWDRockClass::Large, 1.3f, 1.8f, 120.0f, -15.0f, true, 0, 10000, 200.0f, 4500.0f, 0.60f, 1.0f, 200.0f);
	AddProfile(TEXT("rock_flat"), EWDRockClass::Large, 1.3f, 1.9f, 130.0f, -8.0f, true, 0, 10000, 80.0f, 4500.0f, 0.55f, 1.0f, 90.0f);
	// N-shaped arch rock: kept in catalog but intentionally excluded from every composition.
	AddProfile(TEXT("sandstone_arch"), EWDRockClass::Large, 1.1f, 1.7f, 200.0f, -30.0f, true, 0, 10000, 120.0f, 4500.0f, 0.55f, 0.0f, 160.0f);

	// Medium cluster rocks.
	AddProfile(TEXT("rock_medium"), EWDRockClass::Medium, 0.8f, 1.3f, 90.0f, -12.0f, false, 0, 10000, 80.0f, 4500.0f, 0.60f, 1.0f, 80.0f);
	AddProfile(TEXT("sandstone_rock"), EWDRockClass::Medium, 0.8f, 1.3f, 85.0f, -10.0f, false, 0, 10000, 80.0f, 4500.0f, 0.55f, 1.0f, 70.0f);

	// Small scattered/fill rocks.
	AddProfile(TEXT("rock_small"), EWDRockClass::Small, 0.7f, 1.2f, 45.0f, -6.0f, false, 0, 10000, 80.0f, 4500.0f, 0.55f, 1.0f, 45.0f);
	AddProfile(TEXT("terrain_stone"), EWDRockClass::Small, 0.7f, 1.1f, 40.0f, -5.0f, false, 0, 10000, 80.0f, 4500.0f, 0.55f, 1.0f, 35.0f);

	// Pebbles (no collision, always, reduced weight to avoid gravel overload).
	AddProfile(TEXT("pebbles"), EWDRockClass::Pebble, 0.6f, 1.0f, 20.0f, -3.0f, false, 0, 10000, 80.0f, 4500.0f, 0.55f, 0.4f, 15.0f);
}

void UWDCRockCompositions::InitializeCatalog()
{
	Compositions.Reset();

	auto AddComposition = [this](const TCHAR* Name, float Density, float Spacing, float SizeMult,
		std::initializer_list<const TCHAR*> Main, std::initializer_list<const TCHAR*> Companion, float Weight = 1.0f)
	{
		FWDRockComposition C;
		C.Name = Name;
		C.Weight = Weight;
		C.BaseDensity = Density;
		C.MinSpacingCm = Spacing;
		C.ClusterSizeMultiplier = SizeMult;
		for (const TCHAR* M : Main)
		{
			C.MainRocks.Add(M);
		}
		for (const TCHAR* S : Companion)
		{
			C.CompanionRocks.Add(S);
		}
		Compositions.Add(MoveTemp(C));
	};

	AddComposition(TEXT("Boulder"), 0.045f, 240.0f, 1.0f,
		{ TEXT("rock_large"), TEXT("cliff_block_sandstone") },
		{ TEXT("rock_medium"), TEXT("sandstone_rock"), TEXT("rock_small"), TEXT("terrain_stone") });

	AddComposition(TEXT("Spire"), 0.040f, 200.0f, 1.0f,
		{ TEXT("rock_spires"), TEXT("rock_standing") },
		{ TEXT("rock_medium"), TEXT("rock_small"), TEXT("pebbles") });

	AddComposition(TEXT("Flat"), 0.050f, 220.0f, 1.0f,
		{ TEXT("rock_flat") },
		{ TEXT("sandstone_rock"), TEXT("rock_small"), TEXT("terrain_stone") });

	AddComposition(TEXT("Coast"), 0.055f, 180.0f, 1.0f,
		{ TEXT("rock_large"), TEXT("rock_standing") },
		{ TEXT("rock_medium"), TEXT("rock_flat"), TEXT("rock_small") });
}
#endif
