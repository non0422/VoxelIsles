// Copyright Voxelsles. All Rights Reserved.

#include "PCGWDRockScattered.h"

#include "PCGContext.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Data/PCGPointData.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Engine/World.h"

#include "WDRockGeneratorActor.h"
#include "WDRockConfig.h"
#include "WDRockTypes.h"
#include "WDRockCommon.h"
#include "WDForestGeneratorActor.h"
#include "Common/WDCluster.h"
#include "Common/WDDistribution.h"
#include "Common/WDPlacement.h"
#include "Common/WDRegion.h"
#include "Common/WDSpatial.h"
#include "Common/WDTerrain.h"
#include "Common/WDUtilities.h"
#include "../Terrain/IslandTerrainData.h"

#define LOCTEXT_NAMESPACE "PCGWDRockScattered"


#if WITH_EDITOR
FName UPCGWDRockScatteredSettings::GetDefaultNodeName() const
{
	return FName(TEXT("RockScattered"));
}

FText UPCGWDRockScatteredSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "Rock Scattered");
}

FText UPCGWDRockScatteredSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip", "Distributes independent scattered small and pebble rocks using a dedicated seed, avoiding the rock-cluster layer and forest trunks.");
}
#endif

TArray<FPCGPinProperties> UPCGWDRockScatteredSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(TEXT("Trees"), EPCGDataType::Point).SetAllowMultipleConnections(true);
	Pins.Emplace_GetRef(TEXT("Candidates"), EPCGDataType::Point).SetAllowMultipleConnections(false);
	return Pins;
}

TArray<FPCGPinProperties> UPCGWDRockScatteredSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(TEXT("Out"), EPCGDataType::Point).SetAllowMultipleConnections(false);
	return Pins;
}

FPCGElementPtr UPCGWDRockScatteredSettings::CreateElement() const
{
	return MakeShared<FPCGWDRockScatteredElement>();
}

namespace
{
	static void ApplyArtAt(const TArray<FWDRockArtRegionInfo>& Regions, const FVector2D& P,
		float& DensityMult, float& SizeMult,
		bool& bHaveReplace, float(&ReplaceWeights)[4], int32& ReplacePriority)
	{
		for (const FWDRockArtRegionInfo& R : Regions)
		{
			if (R.Mode == EWDRockArtMode::Exclude || !WDRock::PointInPolygon(R.Polygon, P))
			{
				continue;
			}
			const float W = WDRock::ArtRegionWeight(R, P);
			if (W <= 0.0f)
			{
				continue;
			}
			if (R.Mode == EWDRockArtMode::Add)
			{
				DensityMult *= FMath::Lerp(1.0f, R.DensityMultiplier, W);
			}
			else if (R.Mode == EWDRockArtMode::Reduce)
			{
				DensityMult *= FMath::Lerp(1.0f, 1.0f / FMath::Max(R.DensityMultiplier, 0.001f), W);
			}
			SizeMult *= FMath::Lerp(1.0f, R.ClusterSizeMultiplier, W) * FMath::Lerp(1.0f, R.RockScaleMultiplier, W);
			if (R.Mode == EWDRockArtMode::Replace && R.bOverrideComposition && R.Priority >= ReplacePriority)
			{
				ReplacePriority = R.Priority;
				bHaveReplace = true;
				for (int32 i = 0; i < 4; ++i)
				{
					ReplaceWeights[i] = R.CompositionWeights[i];
				}
			}
		}
	}
}

bool FPCGWDRockScatteredElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGWDRockScatteredElement::Execute);

	const UPCGComponent* ExecComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
	UWorld* World = ExecComponent ? ExecComponent->GetWorld() : nullptr;
	if (!World)
	{
		return true;
	}

	const AWDRockGenerator* Controller = ExecComponent ? Cast<AWDRockGenerator>(ExecComponent->GetOwner()) : nullptr;
	if (!Controller)
	{
		Controller = GetDefault<AWDRockGenerator>();
	}

	const UWDCRockCompositions* Pack = Controller->CompositionAsset.LoadSynchronous();
	const UWDCRockProfiles* Catalog = Controller->ProfileAsset.LoadSynchronous();
	const TSharedPtr<const FIslandTerrainDataProvider> Provider =
		WDTerrain::Resolve(World, Controller->TerrainVolumeActorName, const_cast<UPCGComponent*>(ExecComponent));
	if (!Provider.IsValid())
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("WD-RockScattered: terrain provider invalid")));
		return true;
	}

	double OceanWaterZ = 0.0;
	AIslandOceanActor* Ocean = WDTerrain::ResolveOcean(World, Controller->TerrainVolumeActorName, const_cast<UPCGComponent*>(ExecComponent), OceanWaterZ);
	if (!Ocean && !Controller->bAllowUnderwater)
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("WD-RockScattered: ocean invalid")));
		return true;
	}

	AWDForestGenerator* Forest = Controller->ResolveForestGenerator();

	FWDRockMainSplineInfo MainSpline;
	WDRock::BuildMainSpline(World, MainSpline);
	if (Controller->GenerationMode == EWDRockGenerationMode::WholeIsland)
	{
		MainSpline = FWDRockMainSplineInfo();
	}
	if (Controller->GenerationMode == EWDRockGenerationMode::MainSpline && !MainSpline.bPresent)
	{
		return true;
	}
	if (MainSpline.bPresent && !MainSpline.bValid)
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("WD-RockScattered: main spline invalid")));
		return true;
	}

	TArray<FWDRockArtRegionInfo> ArtRegions;
	WDRock::BuildArtRegions(World, ArtRegions);

	if (!Controller->bEnableScattered)
	{
		return true;
	}

	const float BlockSizeCm = Provider->GetBlockSizeCm();
	const float AvoidTrunk = Controller->AvoidForestTrunkCm;
	const float EmbedDepth = Controller->EmbedDepthCm;

	// 1) Rebuild shared occupancy + instance list from the rock-cluster output (Trees pin).
	FWDSpatialHash Hash(500.0f);
	struct FRockInst { FVector2D XY; float Radius; };
	TArray<FRockInst> Instances;

	{
		const TArray<FPCGTaggedData> TreeInputs = Context->InputData.GetInputsByPin(TEXT("Trees"));
		for (const FPCGTaggedData& Tagged : TreeInputs)
		{
			const UPCGPointData* Data = Cast<UPCGPointData>(Tagged.Data);
			if (!Data)
			{
				continue;
			}
			const UPCGMetadata* Meta = Data->ConstMetadata();
			const auto* RadiusAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Radius")))) : nullptr;
			for (const FPCGPoint& Point : Data->GetPoints())
			{
				const FVector2D XY(Point.Transform.GetLocation().X, Point.Transform.GetLocation().Y);
				float Radius = RadiusAttr ? RadiusAttr->GetValueFromItemKey(Point.MetadataEntry) : 60.0f;
				Radius = FMath::Max(Radius, 1.0f);
				Instances.Add({ XY, Radius });
				FWDOccupancyEntry Entry;
				Entry.XY = XY;
				Entry.TrunkRadiusCm = Radius;
				Entry.CanopyRadiusCm = 0.0f;
				Entry.LayerPriority = 0;
				Hash.Add(Entry);
			}
		}
	}
	const int32 ClusterRockCount = Instances.Num();

	// 2) Scatter over the candidate grid using the dedicated seed.
	TArray<FPCGPoint> OutPoints;
	TArray<FSoftObjectPath> OutMeshes;
	TArray<int32> OutComposition;
	TArray<int32> OutCluster;
	TArray<float> OutRadius;

	const int32 ScatterBudget = FMath::Min(Controller->MaxScatteredRocks, FMath::Max(0, Controller->MaxTotalRocks - ClusterRockCount));
	const int32 CandidateLimit = FMath::Max(1, Controller->CandidateSamples);
	int32 CandidateCount = 0;
	const TArray<FPCGTaggedData> CandidateInputs = Context->InputData.GetInputsByPin(TEXT("Candidates"));
	for (const FPCGTaggedData& Tagged : CandidateInputs)
	{
		const UPCGPointData* Data = Cast<UPCGPointData>(Tagged.Data);
		if (!Data)
		{
			continue;
		}
		const TArray<FPCGPoint>& Points = Data->GetPoints();
		for (const FPCGPoint& Point : Points)
		{
			if (CandidateCount >= CandidateLimit)
			{
				break;
			}
			++CandidateCount;
			if (Instances.Num() - ClusterRockCount >= ScatterBudget)
			{
				break;
			}

			const FVector Loc = Point.Transform.GetLocation();
			const FIntPoint CellLoc(FMath::RoundToInt(Loc.X), FMath::RoundToInt(Loc.Y));
			const FVector2D XY = WDUtilities::JitterInCell(FVector(CellLoc.X, CellLoc.Y, 0.0f), 800, Controller->ScatteredSeed);

			if (MainSpline.bPresent && !WDRegion::Contains(MainSpline.Polygon, XY))
			{
				continue;
			}

			float DensityMult = 1.0f;
			float SizeMult = 1.0f;
			bool bHaveReplace = false;
			float ReplaceWeights[4] = { 0,0,0,0 };
			int32 ReplacePriority = INT_MIN;
			ApplyArtAt(ArtRegions, XY, DensityMult, SizeMult, bHaveReplace, ReplaceWeights, ReplacePriority);

			FWDTerrainSample Sample;
			const FVector Query(XY.X, XY.Y, 0.0f);
			if (!WDTerrain::Sample(*Provider, Query, 260.0f, Sample, Controller->bAllowUnderwater ? TOptional<double>() : TOptional<double>(OceanWaterZ)))
			{
				continue;
			}
			if (!Sample.bLand || !Sample.bValid)
			{
				continue;
			}
			if (Sample.HeightCm < Controller->MinHeightCm || Sample.HeightCm > Controller->MaxHeightCm)
			{
				continue;
			}
			if (Sample.SlopeRatio > Controller->MaxSlopeRatio)
			{
				continue;
			}
			if (!Controller->bAllowUnderwater && !Sample.DryLandOnly())
			{
				continue;
			}

			const float CoastM = Sample.CoastCells * BlockSizeCm * 0.01f;
			const float Noise = WDDistribution::Noise01(XY, 1);
			const float NormDensity = FMath::Clamp(WDDistribution::CoastDensity(CoastM, Sample.HeightCm, Noise) / 0.26f, 0.0f, 1.0f);
			const float Edge = MainSpline.bPresent ? WDRegion::EdgeWeight(MainSpline.Polygon, Controller->SplineFalloffCm, XY) : 1.0f;
			const float Probability = FMath::Clamp(Edge * Controller->ScatteredDensity * (0.25f + 0.75f * NormDensity) * DensityMult * Controller->GlobalDensity, 0.0f, 1.0f);

			FRandomStream ScatterStream = WDCluster::MakeStream(Controller->ScatteredSeed, CellLoc.X, CellLoc.Y);
			if (ScatterStream.FRand() > Probability)
			{
				continue;
			}

			// Pick a small/pebble profile only (scattered layer keeps detail, not landmarks).
			TArray<const FWDRockProfile*> ScatterPool;
			if (Catalog)
			{
				for (const FWDRockProfile& P : Catalog->RockProfiles)
				{
					if (P.Class == EWDRockClass::Small || P.Class == EWDRockClass::Pebble)
					{
						ScatterPool.Add(&P);
					}
				}
			}
			if (ScatterPool.Num() == 0)
			{
				continue;
			}
			const FWDRockProfile* Sel = ScatterPool[ScatterStream.RandHelper(ScatterPool.Num())];

			const float Wt = WDRock::RockWeight(*Sel, CoastM, Sample.HeightCm, Sample.SlopeRatio);
			if (Wt <= 0.0f)
			{
				continue;
			}

			const float Scale = ScatterStream.FRandRange(Sel->ScaleMin, Sel->ScaleMax) * SizeMult * Controller->ScaleMultiplier;
			const float Radius = Sel->RadiusCm * Scale;
			if (Radius < 10.0f)
			{
				continue;
			}

			FVector2D SnapXY = XY;
			if (Controller->bSnapToVoxel)
			{
				const FVector SnapV = (Radius >= 32.0f)
					? WDPlacement::SnapCenter(FVector(XY.X, XY.Y, 0.0f), BlockSizeCm)
					: WDPlacement::SnapCorner(FVector(XY.X, XY.Y, 0.0f), BlockSizeCm);
				SnapXY = FVector2D(SnapV.X, SnapV.Y);
			}

			// Forest trunk avoidance.
			if (Forest)
			{
				FWDInfluenceQuery FQ;
				if (Forest->QueryForest(SnapXY, Radius + AvoidTrunk, 0, FQ))
				{
					bool bConflict = false;
					for (const FWDInfluencePoint& T : FQ.Nearby)
					{
						const FVector2D TLoc(T.TreeTransform.GetLocation().X, T.TreeTransform.GetLocation().Y);
						const float D = FVector2D::Distance(SnapXY, TLoc);
						if (D < T.TreeOccupancy + Radius + AvoidTrunk)
						{
							bConflict = true;
							break;
						}
					}
					if (bConflict)
					{
						continue;
					}
				}
			}

			// Support check.
			const float Spread = WDTerrain::SupportSpread(*Provider, FVector(SnapXY.X, SnapXY.Y, Sample.SurfaceWorldZ()), Radius);
			if (Spread > 250.0f * Controller->SupportMultiplier)
			{
				continue;
			}

			if (Hash.Overlaps(SnapXY, Radius, 0.0f, 1.15f, 0.0f, 2, Controller->ScatteredMinSpacing))
			{
				continue;
			}

			if (!Controller->bAllowUnderwater && Ocean && !WDTerrain::IsDryRoot(*Provider, OceanWaterZ, FVector(SnapXY.X, SnapXY.Y, 0.0f), Radius))
			{
				continue;
			}

			const float Embed = FMath::Max(0.0f, Sel->PivotOffsetCm * Scale) + EmbedDepth;
			const float Z = Sample.SurfaceWorldZ() - Embed;

			FPCGPoint Out;
			Out.Transform = FTransform(FRotator(0.0f, ScatterStream.FRandRange(0.0f, 360.0f), 0.0f),
				FVector(SnapXY.X, SnapXY.Y, Z),
				FVector(Scale, Scale, Scale));
			Out.BoundsMin = FVector(-Radius, -Radius, -Radius);
			Out.BoundsMax = FVector(Radius, Radius, Radius * 2.0f);
			OutPoints.Add(Out);
			OutMeshes.Add(Sel->Mesh);
			OutComposition.Add(0);
			OutCluster.Add(-1);
			OutRadius.Add(Radius);

			FWDOccupancyEntry Entry;
			Entry.XY = SnapXY;
			Entry.TrunkRadiusCm = Radius;
			Entry.CanopyRadiusCm = 0.0f;
			Entry.LayerPriority = 0;
			Hash.Add(Entry);

			if (AWDRockGenerator* MutableController = const_cast<AWDRockGenerator*>(Controller))
			{
				const FIntPoint Key = AWDRockGenerator::RootKey(FVector(SnapXY.X, SnapXY.Y, 0.0f));
				AWDRockGenerator::FRockRecord Rec;
				Rec.Cluster = -1;
				Rec.Composition = 0;
				Rec.Radius = Radius;
				Rec.Pivot = Embed;
				MutableController->RootRecords.Add(Key, Rec);
			}
		}
	}

	// Output only the scattered additions (cluster rocks already pass through the Cluster node's Out).
	UPCGBasePointData* NewBase = FPCGContext::NewPointData_AnyThread(Context);
	UPCGPointData* OutData = Cast<UPCGPointData>(NewBase);
	if (!OutData)
	{
		OutData = NewObject<UPCGPointData>(Context->ExecutionSource.GetObject());
	}
	if (!OutData)
	{
		return true;
	}

	UPCGMetadata* Meta = OutData->MutableMetadata();
	auto* MeshAttr = Meta->FindOrCreateAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))), FSoftObjectPath(), false, true);
	auto* CompAttr = Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))), 0);
	auto* ClusterAttr = Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))), -1);
	auto* RadiusAttr = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Radius"))), 60.0f);

	for (int32 i = 0; i < OutPoints.Num(); ++i)
	{
		const int64 Key = Meta->AddEntry();
		OutPoints[i].MetadataEntry = Key;
		MeshAttr->SetValue(Key, OutMeshes[i]);
		CompAttr->SetValue(Key, OutComposition[i]);
		ClusterAttr->SetValue(Key, OutCluster[i]);
		RadiusAttr->SetValue(Key, OutRadius[i]);
	}

	OutData->SetPoints(OutPoints);

	for (const FPCGTaggedData& Input : Context->InputData.GetAllSpatialInputs())
	{
		FPCGTaggedData& Out = Context->OutputData.TaggedData.Emplace_GetRef(Input);
		Out.Pin = FName(TEXT("Out"));
		Out.Data = OutData;
		break;
	}

	UE_LOG(LogTemp, Warning, TEXT("WD-RockScattered: clusterRocks=%d scattered=%d total=%d"), ClusterRockCount, OutPoints.Num(), ClusterRockCount + OutPoints.Num());
	return true;
}

#undef LOCTEXT_NAMESPACE
