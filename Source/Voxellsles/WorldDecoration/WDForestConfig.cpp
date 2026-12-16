#include "WDForestConfig.h"
#include "WDForestCommon.h"
#include "Common/WDRegion.h"

bool UWDForestCompositions::Allows(const TArray<FWDArtRegionInfo>& Regions, const FVector2D& XY, const FString& Name, int32& Id) const
{
	const FWDArtRegionInfo* Winner = nullptr;
	for (const auto& R : Regions)
	{
		if (!WDRegion::Contains(R.Polygon, XY)) continue;
		if (R.Mode == EWDForestArtMode::Exclude) return false;
		if (R.Mode == EWDForestArtMode::Replace && R.bOverrideComposition && (!Winner || R.Priority > Winner->Priority)) Winner = &R;
	}
	if (!Winner) return true;
	for (const auto& C : Compositions)
	{
		if (Winner->CompositionWeights[int32(C.Composition)] > 0 && (C.MainSpecies.Contains(Name) || C.SupportSpecies.Contains(Name)))
		{
			Id = int32(C.Composition);
			return true;
		}
	}
	return false;
}

#if WITH_EDITOR
void UWDTreeProfiles::InitializeCatalog()
{
	if (!TreeProfiles.IsEmpty()) return;
	auto AddProfile = [this](const TCHAR* Species, const TCHAR* Mesh, float MinScale, float MaxScale,
		float MinCoast, float MaxCoast, float MinHeight, float MaxHeight, float MaxSlope,
		float Trunk, float Canopy, float Weight)
	{
		FWDTreeProfile P;
		P.Species = Species;
		P.Mesh = FSoftObjectPath(FString::Printf(TEXT("/Game/NatureKit/Meshes/%s.%s"), Mesh, Mesh));
		P.ScaleMin = MinScale;
		P.ScaleMax = MaxScale;
		P.MinCoastCells = MinCoast;
		P.MaxCoastCells = MaxCoast;
		P.MinHeightCm = MinHeight;
		P.MaxHeightCm = MaxHeight;
		P.MaxSlopeRatio = MaxSlope;
		P.TrunkRadiusCm = Trunk;
		P.CanopyRadiusCm = Canopy;
		P.Weight = Weight;
		TreeProfiles.Add(P);
	};

	AddProfile(TEXT("palm_straight"), TEXT("palm_straight"), 2.10f, 2.45f, 0.0f, 30.0f, 80.0f, 800.0f, 0.32f, 30.0f, 155.0f, 1.0f);
	AddProfile(TEXT("palm_curved"), TEXT("palm_curved"), 1.95f, 2.20f, 0.0f, 30.0f, 80.0f, 800.0f, 0.32f, 24.0f, 160.0f, 1.0f);
	AddProfile(TEXT("palm_small"), TEXT("palm_small"), 1.55f, 1.75f, 0.0f, 30.0f, 80.0f, 800.0f, 0.34f, 18.0f, 100.0f, 1.0f);
	AddProfile(TEXT("tree_fern"), TEXT("tree_fern"), 1.55f, 1.80f, 0.0f, 45.0f, 80.0f, 1400.0f, 0.40f, 15.0f, 135.0f, 1.0f);

	AddProfile(TEXT("oak_large"), TEXT("oak_large"), 2.05f, 2.35f, 18.0f, 10000.0f, 200.0f, 3000.0f, 0.45f, 45.0f, 210.0f, 1.0f);
	AddProfile(TEXT("oak_medium"), TEXT("oak_medium"), 1.85f, 2.10f, 16.0f, 10000.0f, 200.0f, 3000.0f, 0.45f, 35.0f, 135.0f, 1.0f);
	AddProfile(TEXT("oak_small"), TEXT("oak_small"), 1.55f, 1.75f, 14.0f, 10000.0f, 180.0f, 3000.0f, 0.45f, 25.0f, 90.0f, 1.0f);
	AddProfile(TEXT("birch_tall"), TEXT("birch_tall"), 1.90f, 2.15f, 20.0f, 10000.0f, 250.0f, 3200.0f, 0.45f, 18.0f, 90.0f, 1.0f);
	AddProfile(TEXT("birch_medium"), TEXT("birch_medium"), 1.75f, 2.00f, 18.0f, 10000.0f, 220.0f, 3200.0f, 0.45f, 15.0f, 80.0f, 1.0f);
	AddProfile(TEXT("birch_small"), TEXT("birch_small"), 1.51f, 1.70f, 16.0f, 10000.0f, 200.0f, 3000.0f, 0.45f, 12.0f, 65.0f, 1.0f);
	AddProfile(TEXT("sapling"), TEXT("sapling"), 1.35f, 1.60f, 14.0f, 10000.0f, 180.0f, 2400.0f, 0.45f, 10.0f, 45.0f, 1.0f);

	AddProfile(TEXT("pine_tall"), TEXT("pine_tall"), 1.90f, 2.15f, 30.0f, 10000.0f, 1200.0f, 4500.0f, 0.50f, 30.0f, 140.0f, 1.0f);
	AddProfile(TEXT("pine_medium"), TEXT("pine_medium"), 1.75f, 1.95f, 28.0f, 10000.0f, 1000.0f, 4200.0f, 0.50f, 25.0f, 120.0f, 1.0f);
	AddProfile(TEXT("pine_small"), TEXT("pine_small"), 1.55f, 1.75f, 26.0f, 10000.0f, 900.0f, 4000.0f, 0.48f, 18.0f, 90.0f, 1.0f);
	AddProfile(TEXT("cypress_tall"), TEXT("cypress_tall"), 1.75f, 2.00f, 28.0f, 10000.0f, 1000.0f, 4300.0f, 0.48f, 18.0f, 45.0f, 1.0f);

}
void UWDForestCompositions::InitializeCatalog()
{
	if (!Compositions.IsEmpty()) return;
	auto AddComposition = [this](EWDForestComposition Comp, float Density, float Spacing,
		std::initializer_list<const TCHAR*> Main, std::initializer_list<const TCHAR*> Support)
	{
		FWDForestComposition C;
		C.Composition = Comp;
		C.BaseDensity = Density;
		C.MinSpacingCm = Spacing;
		for (const TCHAR* S : Main) { C.MainSpecies.Add(S); }
		for (const TCHAR* S : Support) { C.SupportSpecies.Add(S); }
		Compositions.Add(C);
	};

	AddComposition(EWDForestComposition::Palm, 0.035f, 400.0f,
		{ TEXT("palm_straight"), TEXT("palm_curved") },
		{ TEXT("palm_small"), TEXT("tree_fern") });
	AddComposition(EWDForestComposition::Broadleaf, 0.055f, 280.0f,
		{ TEXT("oak_large"), TEXT("oak_medium") },
		{ TEXT("oak_small"), TEXT("birch_small"), TEXT("birch_medium"), TEXT("birch_tall") });
	AddComposition(EWDForestComposition::Conifer, 0.045f, 320.0f,
		{ TEXT("pine_tall"), TEXT("pine_medium") },
		{ TEXT("pine_small"), TEXT("cypress_tall") });
	AddComposition(EWDForestComposition::Mixed, 0.050f, 300.0f,
		{ TEXT("oak_large"), TEXT("oak_medium"), TEXT("pine_tall"), TEXT("pine_medium") },
		{ TEXT("oak_small"), TEXT("pine_small"), TEXT("birch_small"), TEXT("birch_medium"), TEXT("birch_tall"), TEXT("sapling") });
}
#endif
