#include "PCGWDForestScatteredTrees.h"

#include "PCGContext.h"
#include "WDForestGeneratorActor.h"
#include "WDForestPolicy.h"
#include "Common/WDRegion.h"
#include "WDForestConfig.h"
#include "Common/WDCluster.h"
#include "Common/WDPlacement.h"
#include "Common/WDSpatial.h"
#include "Common/WDTerrain.h"
#include "PCGComponent.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGPointData.h"
#include "Data/PCGSpatialData.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Engine/World.h"
#include "Common/WDTerrain.h"
#include "Common/WDRegion.h"
#include "Common/WDDistribution.h"
#include "Common/WDPlacement.h"
#include "Common/WDSpatial.h"
#include "Common/WDUtilities.h"
#include "WDForestCommon.h"
#include "../Terrain/IslandTerrainData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGWDForestScatteredTrees)

namespace
{
	struct FWDScatteredInstance
	{
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float Scale = 1.0f;
		FString MeshPath;
		FString Species;
		int32 CompositionId = -1;
		int32 ClusterId = -1;
		float Trunk = 0.0f;
		float Canopy = 0.0f;
		float Height = 0.0f;
		int64 Version = 0;
		bool bScattered = false;
	};

}


#if WITH_EDITOR
FName UPCGWDForestScatteredTreesSettings::GetDefaultNodeName() const { return FName(TEXT("ForestScatteredTrees")); }
FText UPCGWDForestScatteredTreesSettings::GetDefaultNodeTitle() const { return FText::FromString(TEXT("Forest Scattered Trees")); }
FText UPCGWDForestScatteredTreesSettings::GetNodeTooltipText() const { return FText::FromString(TEXT("Adds environment-driven scattered trees around cluster trees, sharing the same occupancy.")); }
#endif

TArray<FPCGPinProperties> UPCGWDForestScatteredTreesSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(FName(TEXT("Trees")), EPCGDataType::Point).SetAllowMultipleConnections(true);
	Pins.Emplace_GetRef(FName(TEXT("Candidates")), EPCGDataType::Point).SetAllowMultipleConnections(false);
	return Pins;
}

TArray<FPCGPinProperties> UPCGWDForestScatteredTreesSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(FName(TEXT("Out")), EPCGDataType::Point);
	return Pins;
}

FPCGElementPtr UPCGWDForestScatteredTreesSettings::CreateElement() const
{
	return MakeShared<FPCGWDForestScatteredTreesElement>();
}

bool FPCGWDForestScatteredTreesElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGWDForestScatteredTreesElement::Execute);
	const UPCGWDForestScatteredTreesSettings* Settings = Context->GetInputSettings<UPCGWDForestScatteredTreesSettings>();
	if (!Settings) return true;

	UPCGComponent* ExecComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
	const AWDForestGenerator* Controller = ExecComponent ? Cast<AWDForestGenerator>(ExecComponent->GetOwner()) : nullptr;
	if (!Controller) return true;
	const auto* Pack = Controller->CompositionAsset.LoadSynchronous();
	if (!Pack || Pack->Compositions.Num() != 4) return true;
	const auto* Catalog = Controller->ProfileAsset.LoadSynchronous();
	if (!Catalog || Catalog->TreeProfiles.IsEmpty()) return true;
	const auto& Profiles = Catalog->TreeProfiles;
	UWorld* World = ExecComponent ? ExecComponent->GetWorld() : nullptr;
	TSharedPtr<const FIslandTerrainDataProvider> Provider = WDTerrain::Resolve(World, Controller->TerrainVolumeActorName, ExecComponent);
	if (!Provider.IsValid())
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("ForestScatteredTrees: terrain provider not found.")));
		return true;
	}

	double OceanWaterZ = 0.0;
	AIslandOceanActor* Ocean = WDTerrain::ResolveOcean(World, Controller->TerrainVolumeActorName, ExecComponent, OceanWaterZ);
	if (!Ocean)
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("ForestScatteredTrees: no valid ocean bound to the terrain source; refusing to place trees on unverified ground.")));
		return true;
	}

	FWDMainSplineInfo MainSpline;
	WDForest::BuildMainSpline(World, MainSpline);
	if (Controller->GenerationMode == EWDGenerationMode::WholeIsland) MainSpline = {};
	if (Controller->GenerationMode == EWDGenerationMode::MainSpline && !MainSpline.bPresent) return true;
	if (MainSpline.bPresent && !MainSpline.bValid)
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(FString::Printf(TEXT("ForestScatteredTrees: %s"), *MainSpline.Error)));
		return true;
	}
	TArray<FWDArtRegionInfo> ArtRegions;
	WDForest::BuildArtRegions(World, ArtRegions);

	TArray<FWDScatteredInstance> Instances;
	FWDSpatialHash Hash(500.0f);

	// 1. Keep cluster trees and rebuild their occupancy.
	for (const FPCGTaggedData& Tagged : Context->InputData.GetInputsByPin(FName(TEXT("Trees"))))
	{
		const UPCGPointData* PointsData = Cast<UPCGPointData>(Tagged.Data);
		if (!PointsData) continue;
		const UPCGMetadata* Meta = PointsData->ConstMetadata();
		if (Meta)
		{
			TArray<FName> AttrNames;
			TArray<EPCGMetadataTypes> AttrTypes;
			Meta->GetAttributes(AttrNames, AttrTypes);
			FString Joined;
			for (int32 i = 0; i < AttrNames.Num(); ++i)
			{
				Joined += FString::Printf(TEXT("%s:%d "), *AttrNames[i].ToString(), (int32)AttrTypes[i]);
			}
			UE_LOG(LogTemp, Warning, TEXT("WD-Forest scattered input attrs: %s"), *Joined);
		}
		const auto* MeshAttr = Meta ? Meta->GetConstTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath")))) : nullptr;
		const auto* SpeciesAttr = Meta ? Meta->GetConstTypedAttribute<FString>(FPCGAttributeIdentifier(FName(TEXT("Species")))) : nullptr;
		const auto* CompAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID")))) : nullptr;
		const auto* ClusterAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID")))) : nullptr;
		const auto* TrunkAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("TrunkRadius")))) : nullptr;
		const auto* CanopyAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("CanopyRadius")))) : nullptr;
		const auto* HeightAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Height")))) : nullptr;
		const auto* VersionAttr = Meta ? Meta->GetConstTypedAttribute<int64>(FPCGAttributeIdentifier(FName(TEXT("TerrainVersion")))) : nullptr;

		for (const FPCGPoint& Point : PointsData->GetPoints())
		{
			FWDScatteredInstance T;
			T.Location = Point.Transform.GetLocation();
			T.Rotation = Point.Transform.Rotator();
			T.Scale = Point.Transform.GetScale3D().X;
			T.MeshPath = MeshAttr ? MeshAttr->GetValueFromItemKey(Point.MetadataEntry).ToString() : FString();
			T.Species = SpeciesAttr ? SpeciesAttr->GetValueFromItemKey(Point.MetadataEntry) : FString();
			if (T.MeshPath.IsEmpty() && !T.Species.IsEmpty())
			{
				T.MeshPath = FString::Printf(TEXT("/Game/NatureKit/Meshes/%s.%s"), *T.Species, *T.Species);
			}
			T.CompositionId = CompAttr ? CompAttr->GetValueFromItemKey(Point.MetadataEntry) : -1;
			T.ClusterId = ClusterAttr ? ClusterAttr->GetValueFromItemKey(Point.MetadataEntry) : -1;
			T.Trunk = TrunkAttr ? TrunkAttr->GetValueFromItemKey(Point.MetadataEntry) : 30.0f;
			T.Canopy = CanopyAttr ? CanopyAttr->GetValueFromItemKey(Point.MetadataEntry) : 120.0f;
			T.Height = HeightAttr ? HeightAttr->GetValueFromItemKey(Point.MetadataEntry) : (T.Location.Z - Provider->GetSeaLevelWorldZ());
			T.Version = VersionAttr ? VersionAttr->GetValueFromItemKey(Point.MetadataEntry) : Provider->GetVersion();
			T.bScattered = false;
			Instances.Add(T);
			FWDOccupancyEntry Entry;
			Entry.XY = FVector2D(T.Location.X, T.Location.Y);
			Entry.TrunkRadiusCm = T.Trunk;
			Entry.CanopyRadiusCm = T.Canopy;
			Hash.Add(Entry);
		}
	}
	const int32 ClusterTreeCount = Instances.Num();
	int32 EmptyMeshPath = 0;
	for (const FWDScatteredInstance& T : Instances)
	{
		if (T.MeshPath.IsEmpty()) ++EmptyMeshPath;
	}
	UE_LOG(LogTemp, Warning, TEXT("WD-Forest scattered input: clusterTrees=%d emptyMeshPath=%d firstMesh=%s firstSpecies=%s"),
		ClusterTreeCount, EmptyMeshPath,
		Instances.Num() > 0 ? *Instances[0].MeshPath : TEXT("none"),
		Instances.Num() > 0 ? *Instances[0].Species : TEXT("none"));

	// 2. Scatter independent trees from the common candidate grid.
	int32 Candidates = 0, RejectedTerrain = 0, RejectedSpecies = 0, RejectedSpace = 0, RejectedSupport = 0, RejectedWater = 0;
	if (Controller->bEnableScatteredTrees)
	{
		for (const FPCGTaggedData& Tagged : Context->InputData.GetInputsByPin(FName(TEXT("Candidates"))))
		{
			const UPCGPointData* PointsData = Cast<UPCGPointData>(Tagged.Data);
			if (!PointsData) continue;
			for (const FPCGPoint& Cell : PointsData->GetPoints())
			{
				if (Instances.Num() >= Controller->MaxTotalTrees || Instances.Num() - ClusterTreeCount >= Controller->MaxScatteredTrees) break;
				const FVector CellLoc = Cell.Transform.GetLocation();
				const FVector2D XY = WDUtilities::JitterInCell(CellLoc, 800.0f, Controller->ScatteredSeed);
			FRandomStream ScatterStream = WDCluster::MakeStream(Controller->ScatteredSeed, FMath::RoundToInt(CellLoc.X), FMath::RoundToInt(CellLoc.Y));
			if (Candidates >= Controller->ScatteredSamples) break;
			++Candidates;
				if (MainSpline.bPresent && !WDRegion::Contains(MainSpline.Polygon, XY)) continue;

				bool bExcluded = false;
				float ArtDensity = 1.0f, ArtScale = 1.0f;
				for (const FWDArtRegionInfo& Region : ArtRegions)
				{
					if (!WDRegion::Contains(Region.Polygon, XY)) continue;
					if (Region.Mode == EWDForestArtMode::Exclude) { bExcluded = true; break; }
					const float W = WDRegion::EdgeWeight(Region.Polygon, Region.EdgeFalloffCm, XY);
					if (W <= 0.0f) continue;
					if (Region.Mode == EWDForestArtMode::Add) ArtDensity *= FMath::Lerp(1.0f, FMath::Max(0.0f, Region.DensityMultiplier), W);
					else if (Region.Mode == EWDForestArtMode::Reduce) ArtDensity *= FMath::Lerp(1.0f, FMath::Clamp(Region.DensityMultiplier, 0.0f, 1.0f), W);
					ArtScale *= FMath::Lerp(1.0f, FMath::Max(0.0f, Region.TreeScaleMultiplier), W);
				}
				if (bExcluded) continue;

				const FVector Query(XY.X, XY.Y, 0.0f);
				FWDTerrainSample Sample;
				if (!WDTerrain::Sample(*Provider, Query, 260.0f, Sample, OceanWaterZ) || !Sample.DryLandOnly()) { ++RejectedTerrain; continue; }
				if (Sample.HeightCm < Controller->MinHeightCm || Sample.HeightCm > Controller->MaxHeightCm || Sample.SlopeRatio > Controller->MaxSlopeRatio)
				{
					++RejectedTerrain; continue;
				}

				const float CoastM = Sample.CoastCells * Provider->GetBlockSizeCm() * 0.01f;
				const float Noise = WDDistribution::Noise01(XY, 1.0f);
				const float NormDensity = FMath::Clamp(WDDistribution::CoastDensity(CoastM, Sample.HeightCm, Noise) / 0.26f, 0.0f, 1.0f);
				const float Edge = MainSpline.bPresent ? WDRegion::EdgeWeight(MainSpline.Polygon, Controller->SplineFalloff, XY) : 1.f;
				const float Probability = FMath::Clamp(Edge * Controller->ScatteredDensity * (0.25f + 0.75f * NormDensity) * ArtDensity * Controller->GlobalDensity, 0.0f, 1.0f);
				if (ScatterStream.FRand() > Probability) continue;

				float Weights[32];
				int32 Indices[32];
				int32 NumChoices = 0;
				for (int32 i = 0; i < Profiles.Num() && NumChoices < 32; ++i)
				{
					const float SpeciesW = WDForest::SpeciesWeight(Profiles[i], Sample.CoastCells, Sample.HeightCm, Sample.SlopeRatio);
					if (SpeciesW <= 0.0f) continue;
					Weights[NumChoices] = SpeciesW;
					Indices[NumChoices] = i;
					++NumChoices;
				}
				if (NumChoices == 0) { ++RejectedSpecies; continue; }
				const int32 Pick = WDForest::PickWeighted(Weights, NumChoices, ScatterStream);
				const FWDTreeProfile& Profile = Profiles[Indices[FMath::Clamp(Pick, 0, NumChoices - 1)]];

				const float Scale = ScatterStream.FRandRange(Profile.ScaleMin, Profile.ScaleMax) * FMath::Max(0.5f, ArtScale) * Controller->ScaleMultiplier;
				const float Trunk = FMath::Max(Profile.TrunkRadiusCm * Scale, 10.0f);
				const float Canopy = FMath::Clamp(Profile.CanopyRadiusCm * Scale, 30.0f, 650.0f);
				const FVector Origin = Provider->GetGridMinWorld();
				FVector Snapped = Origin + ((Trunk >= 32.0f) ? WDPlacement::SnapCenter(Query - Origin, Provider->GetBlockSizeCm())
					: WDPlacement::SnapCorner(Query - Origin, Provider->GetBlockSizeCm()));
				const FVector2D SnappedXY(Snapped.X, Snapped.Y);
				if (MainSpline.bPresent && !WDRegion::Contains(MainSpline.Polygon, SnappedXY)) continue;
				const FIntPoint RootCell = Provider->WorldToGrid(Snapped);
				if (!Provider->IsInsideGrid(RootCell)) continue;
				const bool Beach = Provider->GetTerrainType(RootCell.X, RootCell.Y) == EIslandBlockType::Sand;
				if (!WDTreePolicy::AcceptSurface(Beach, Profile.Mesh == Controller->BeachTreeMesh.ToSoftObjectPath())) continue;
				if (Hash.Overlaps(SnappedXY, Trunk, Canopy, FMath::Max(1.f, Settings->TrunkClearanceFactor), Settings->CanopyClearanceFactor, 2,
					WDTreePolicy::RootSpacing(Provider->GetBlockSizeCm(), Controller->ScatteredMinSpacing, Beach)))
				{
					++RejectedSpace; continue;
				}
				if (!WDTerrain::IsDryRoot(*Provider, OceanWaterZ, Snapped, Trunk))
				{
					++RejectedWater; continue;
				}
			FWDTerrainSample FinalSample;
			if (!WDTerrain::Sample(*Provider, Snapped, 260.f, FinalSample, OceanWaterZ) ||
				!FinalSample.DryLandOnly() || FinalSample.CoastCells < Controller->MinCoastCells || FinalSample.HeightCm < Controller->MinHeightCm ||
				FinalSample.HeightCm > Controller->MaxHeightCm || FinalSample.SlopeRatio > Controller->MaxSlopeRatio ||
				WDForest::SpeciesWeight(Profile, FinalSample.CoastCells, FinalSample.HeightCm, FinalSample.SlopeRatio) <= 0)
			{ ++RejectedTerrain; continue; }
			int32 FinalComposition = -1;
			if (!Pack->Allows(ArtRegions, FVector2D(Snapped), Profile.Species, FinalComposition))
			{ ++RejectedSpecies; continue; }
				const float Support = WDTerrain::SupportSpread(*Provider, FVector(Snapped.X, Snapped.Y, 0.0f), Trunk);
				if (Support > Controller->SupportMultiplier * ((Trunk >= 32.0f) ? 260.0f : 180.0f)) { ++RejectedSupport; continue; }

				FWDScatteredInstance T;
				T.Location = FVector(Snapped.X, Snapped.Y, WDPlacement::GroundZ(*Provider, FVector(Snapped.X, Snapped.Y, 0.0f), Trunk, Profile.PivotOffsetCm * Scale));
			if (T.Location.Z - Profile.PivotOffsetCm * Scale < OceanWaterZ) { ++RejectedWater; continue; }
				T.Rotation = FRotator(0.0f, ScatterStream.RandRange(0, 3) * 90.0f, 0.0f);
				T.Scale = Scale;
				T.MeshPath = Profile.Mesh.ToString();
				T.Species = Profile.Species;
				T.CompositionId = FinalComposition;
				T.ClusterId = -1;
				Controller->RootRecords.Add(Controller->RootKey(T.Location), AWDForestGenerator::FRootRecord{-1, FinalComposition, Trunk, Profile.PivotOffsetCm * Scale, Canopy});
				T.Trunk = Trunk;
				T.Canopy = Canopy;
				T.Height = Sample.HeightCm;
				T.Version = Sample.TerrainVersion;
				T.bScattered = true;
				Instances.Add(T);
				FWDOccupancyEntry Entry;
				Entry.XY = SnappedXY;
				Entry.TrunkRadiusCm = Trunk;
				Entry.CanopyRadiusCm = Canopy;
				Hash.Add(Entry);
			}
		}
	}

	if (Instances.Num() == 0)
	{
		PCGE_LOG(Warning, GraphAndLog, FText::FromString(TEXT("ForestScatteredTrees: no trees in result.")));
		return true;
	}

	const TArray<FPCGTaggedData>& InitInputs = Context->InputData.GetInputsByPin(FName(TEXT("Trees")));
	const UPCGPointData* InitSource = InitInputs.Num() > 0 ? Cast<UPCGPointData>(InitInputs[0].Data) : nullptr;
	UPCGPointData* OutputData = Cast<UPCGPointData>(FPCGContext::NewPointData_AnyThread(Context));
	if (!OutputData) OutputData = NewObject<UPCGPointData>(Context->ExecutionSource.GetObject());
	FPCGInitializeFromDataParams InitParams(InitSource);
	InitParams.bInheritSpatialData = false;
	InitParams.bInheritMetadata = false;
	InitParams.bInheritAttributes = false;
	OutputData->InitializeFromDataWithParams(InitParams);
	const int32 OutputStart = ClusterTreeCount;
	const int32 OutputCount = FMath::Max(0, Instances.Num() - OutputStart);
	OutputData->SetNumPoints(OutputCount, false);
	OutputData->AllocateProperties(EPCGPointNativeProperties::All);
	UPCGMetadata* Meta = OutputData->MutableMetadata();
	auto* MeshAttr = Meta->FindOrCreateAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))), FSoftObjectPath(), false, true);
	auto* SpeciesAttr = Meta->FindOrCreateAttribute<FString>(FPCGAttributeIdentifier(FName(TEXT("Species"))), FString(), false, true);
	auto* CompAttr = Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))), -1, false, true);
	auto* ClusterAttr = Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))), -1, false, true);
	auto* TrunkAttr = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("TrunkRadius"))), 0.0f, false, true);
	auto* CanopyAttr = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("CanopyRadius"))), 0.0f, false, true);
	auto* HeightAttr = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Height"))), 0.0f, false, true);
	auto* VersionAttr = Meta->FindOrCreateAttribute<int64>(FPCGAttributeIdentifier(FName(TEXT("TerrainVersion"))), 0, false, true);
	auto* ScatteredAttr = Meta->FindOrCreateAttribute<bool>(FPCGAttributeIdentifier(FName(TEXT("Scattered"))), false, false, true);

	TArray<int64> EntryKeys;
	EntryKeys.Reserve(OutputCount);
	for (int32 i = 0; i < OutputCount; ++i)
	{
		EntryKeys.Add(Meta->AddEntry());
	}
	MeshAttr = Meta->GetMutableTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))));
	SpeciesAttr = Meta->GetMutableTypedAttribute<FString>(FPCGAttributeIdentifier(FName(TEXT("Species"))));
	CompAttr = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))));
	ClusterAttr = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))));
	TrunkAttr = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("TrunkRadius"))));
	CanopyAttr = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("CanopyRadius"))));
	HeightAttr = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Height"))));
	VersionAttr = Meta->GetMutableTypedAttribute<int64>(FPCGAttributeIdentifier(FName(TEXT("TerrainVersion"))));
	ScatteredAttr = Meta->GetMutableTypedAttribute<bool>(FPCGAttributeIdentifier(FName(TEXT("Scattered"))));

	FPCGPointValueRanges Ranges(OutputData, false);
	for (int32 i = 0; i < OutputCount; ++i)
	{
		const FWDScatteredInstance& T = Instances[OutputStart + i];
		const int64 Entry = EntryKeys[i];
		Ranges.MetadataEntryRange[i] = Entry;
		Ranges.TransformRange[i] = FTransform(T.Rotation, T.Location, FVector(T.Scale));
		Ranges.DensityRange[i] = 1.0f;
		Ranges.SeedRange[i] = WDUtilities::StableHash(Controller->ScatteredSeed, FMath::RoundToInt(T.Location.X), FMath::RoundToInt(T.Location.Y));
		MeshAttr->SetValue(Entry, FSoftObjectPath(T.MeshPath));
		SpeciesAttr->SetValue(Entry, T.Species);
		CompAttr->SetValue(Entry, T.CompositionId);
		ClusterAttr->SetValue(Entry, T.ClusterId);
		TrunkAttr->SetValue(Entry, T.Trunk);
		CanopyAttr->SetValue(Entry, T.Canopy);
		HeightAttr->SetValue(Entry, T.Height);
		VersionAttr->SetValue(Entry, T.Version);
		ScatteredAttr->SetValue(Entry, T.bScattered);
	}

	FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef();
	Output.Data = OutputData;
	Output.Pin = FName(TEXT("Out"));

	UE_LOG(LogTemp, Warning, TEXT("WD-Forest scattered: clusterTrees=%d candidates=%d result=%d scattered=%d rejT=%d rejWater=%d rejS=%d rejSpace=%d rejSupport=%d"),
		ClusterTreeCount, Candidates, Instances.Num(), Instances.Num() - ClusterTreeCount,
		RejectedTerrain, RejectedWater, RejectedSpecies, RejectedSpace, RejectedSupport);
	return true;
}
