#include "PCGWDForestClusterTrees.h"

#include "PCGContext.h"
#include "WDForestGeneratorActor.h"
#include "WDForestPolicy.h"
#include "WDForestConfig.h"
#include "Common/WDCluster.h"
#include "Common/WDPlacement.h"
#include "Common/WDSpatial.h"
#include "Common/WDTerrain.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGPointData.h"
#include "Helpers/PCGHelpers.h"
#include "Data/PCGSpatialData.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "WDForestCommon.h"
#include "Common/WDTerrain.h"
#include "../Terrain/IslandTerrainData.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGWDForestClusterTrees)

namespace
{
	struct FWDTreeCandidate
	{
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float Scale = 1.0f;
		float Trunk = 0.0f;
		float Canopy = 0.0f;
		float Height = 0.0f;
		int32 ProfileIndex = INDEX_NONE;
		int32 CompositionId = 0;
		int32 ClusterId = 0;
	};

}


#if WITH_EDITOR
FName UPCGWDForestClusterTreesSettings::GetDefaultNodeName() const { return FName(TEXT("ForestClusterTrees")); }
FText UPCGWDForestClusterTreesSettings::GetDefaultNodeTitle() const { return FText::FromString(TEXT("Forest Cluster Trees")); }
FText UPCGWDForestClusterTreesSettings::GetNodeTooltipText() const { return FText::FromString(TEXT("Expands cluster areas into layered tree instances with terrain, support and spatial checks.")); }
#endif

TArray<FPCGPinProperties> UPCGWDForestClusterTreesSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(FName(TEXT("In")), EPCGDataType::Point).SetAllowMultipleConnections(false);
	return Pins;
}

TArray<FPCGPinProperties> UPCGWDForestClusterTreesSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(FName(TEXT("Out")), EPCGDataType::Point);
	return Pins;
}

FPCGElementPtr UPCGWDForestClusterTreesSettings::CreateElement() const
{
	return MakeShared<FPCGWDForestClusterTreesElement>();
}

bool FPCGWDForestClusterTreesElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGWDForestClusterTreesElement::Execute);

	const UPCGWDForestClusterTreesSettings* Settings = Context->GetInputSettings<UPCGWDForestClusterTreesSettings>();
	if (!Settings)
	{
		return true;
	}

	UPCGComponent* ExecComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
	const AWDForestGenerator* Controller = ExecComponent ? Cast<AWDForestGenerator>(ExecComponent->GetOwner()) : nullptr;
	if (!Controller) return true;
	const auto* Pack = Controller->CompositionAsset.LoadSynchronous();
	if (!Pack || Pack->Compositions.Num() != 4) return true;
	const auto* Catalog = Controller->ProfileAsset.LoadSynchronous();
	if (!Catalog || Catalog->TreeProfiles.IsEmpty()) return true;
	const auto& Profiles = Catalog->TreeProfiles;
	UWorld* TreeWorld = ExecComponent ? ExecComponent->GetWorld() : nullptr;
	const auto Provider = WDTerrain::Resolve(TreeWorld, Controller->TerrainVolumeActorName, ExecComponent);
	if (!Provider.IsValid())
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("ForestTrees: terrain source is not valid. Bind TerrainSourceVolume or TerrainSourceComponent.")));
		return true;
	}

	double OceanWaterZ = 0.0;
	AIslandOceanActor* Ocean = WDTerrain::ResolveOcean(TreeWorld, Controller->TerrainVolumeActorName, ExecComponent, OceanWaterZ);
	if (!Ocean)
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("ForestTrees: no valid ocean bound to the terrain source; refusing to place trees on unverified ground.")));
		return true;
	}

	FWDMainSplineInfo MainSpline;
	WDForest::BuildMainSpline((ExecComponent ? ExecComponent->GetWorld() : nullptr), MainSpline);
	if (Controller->GenerationMode == EWDGenerationMode::WholeIsland) MainSpline = {};
	if (Controller->GenerationMode == EWDGenerationMode::MainSpline && !MainSpline.bPresent) return true;
	if (MainSpline.bPresent && !MainSpline.bValid)
	{
		PCGE_LOG(Error, GraphAndLog, FText::FromString(FString::Printf(TEXT("ForestTrees: %s"), *MainSpline.Error)));
		return true;
	}

	TArray<FWDArtRegionInfo> ArtRegions;
	WDForest::BuildArtRegions((ExecComponent ? ExecComponent->GetWorld() : nullptr), ArtRegions);

	TMap<FString, int32> ProfileByName;
	for (int32 i = 0; i < Profiles.Num(); ++i)
	{
		ProfileByName.Add(Profiles[i].Species, i);
	}
	TMap<int32, const FWDForestComposition*> CompositionById;
	for (const FWDForestComposition& C : Pack->Compositions)
	{
		CompositionById.Add(static_cast<int32>(C.Composition), &C);
	}

	FWDSpatialHash GlobalHash;
	TArray<FWDTreeCandidate> Accepted;
	Accepted.Reserve(Controller->MaxTotalTrees);

	const float SeaLevelZ = Provider->GetSeaLevelWorldZ();
	const float BlockSize = FMath::Max(1.0f, Provider->GetBlockSizeCm());
	int32 ClustersProcessed = 0;
	int32 RejectedTerrain = 0;
	int32 RejectedSupport = 0;
	int32 RejectedSpace = 0;
	int32 RejectedSpecies = 0;
	int32 RejectedWater = 0;
	int32 TotalClusterPoints = 0;

	for (const FPCGTaggedData& InputTagged : Context->InputData.GetInputsByPin(FName(TEXT("In"))))
	{
		const UPCGBasePointData* Source = Cast<UPCGBasePointData>(InputTagged.Data);
		if (!Source)
		{
			continue;
		}

		const UPCGPointData* SourcePointData = Cast<UPCGPointData>(InputTagged.Data);
    const TArray<FPCGPoint>& Clusters = SourcePointData->GetPoints();
		const UPCGMetadata* Meta = Source->ConstMetadata();
		const auto* ClusterIdAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID")))) : nullptr;
		const auto* CompositionAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID")))) : nullptr;
		const auto* RadiusXAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusX")))) : nullptr;
		const auto* RadiusYAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusY")))) : nullptr;
		const auto* DensityAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("ClusterDensity")))) : nullptr;
		const auto* SeedAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterSeed")))) : nullptr;
		if (!ClusterIdAttr || !CompositionAttr || !RadiusXAttr || !RadiusYAttr)
		{
			PCGE_LOG(Warning, GraphAndLog, FText::FromString(TEXT("ForestTrees: input lacks ClusterID/CompositionID/RadiusX/RadiusY; not a cluster point set.")));
			continue;
		}

		for (const FPCGPoint& ClusterPoint : Clusters)
		{
			TotalClusterPoints++;
			if (Accepted.Num() >= Controller->MaxTotalTrees)
			{
				break;
			}

			const int64 Key = ClusterPoint.MetadataEntry;
			// Each attribute has its own deduplicated value table. Point keys index entries.
			const int32 ClusterId = ClusterIdAttr->GetValueFromItemKey(Key);
			const int32 CompositionId = FMath::Clamp(CompositionAttr->GetValueFromItemKey(Key), 0, 3);
			const float RX = FMath::Clamp(RadiusXAttr->GetValueFromItemKey(Key), 300.0f, 3000.0f);
			const float RY = FMath::Clamp(RadiusYAttr->GetValueFromItemKey(Key), 300.0f, 3000.0f);
			const float ClusterDensity = DensityAttr ? FMath::Clamp(DensityAttr->GetValueFromItemKey(Key), 0.02f, 1.0f) : 0.15f;
			const int32 ClusterSeed = (SeedAttr ? SeedAttr->GetValueFromItemKey(Key) : ClusterId) + Settings->Seed;

			const FWDForestComposition* const* CompositionPtr = CompositionById.Find(CompositionId);
			if (!CompositionPtr || !*CompositionPtr)
			{
				continue;
			}
			const FWDForestComposition& Composition = **CompositionPtr;

			const FVector Center = ClusterPoint.Transform.GetLocation();
			const float Yaw = ClusterPoint.Transform.Rotator().Yaw;
			const float AreaM2 = PI * (RX / 100.0f) * (RY / 100.0f);
			if (Controller->ClusterDensity <= 0 || Composition.BaseDensity <= 0) continue;
			const int32 Target = WDCluster::TargetCount(AreaM2, Composition.BaseDensity, ClusterDensity, Controller->ClusterDensity, 3, Settings->MaxTreesPerCluster);

			if (TotalClusterPoints <= 8)
			{
				UE_LOG(LogTemp, Warning, TEXT("WD-Forest cluster %d: comp=%d rx=%.0f ry=%.0f dens=%.3f target=%d center=(%.0f,%.0f)"),
					ClusterId, CompositionId, RX, RY, ClusterDensity, Target, Center.X, Center.Y);
			}

			FRandomStream Rng(ClusterSeed * 7919 + ClusterId * 131 + 17);
			int32 ClusterAccepted = 0;
			Controller->PendingRegions.Add({FVector2D(Center), RX, RY, Yaw, ClusterDensity * Controller->ClusterDensity});

			auto TryLayer = [&](bool bMainLayer, bool bSupportLayer, int32 LayerCount)
			{
				int32 Placed = 0;
				const int32 LayerAttempts = FMath::Min(Controller->AttemptsPerLayer, FMath::Max(24, LayerCount * 10));
				for (int32 Attempt = 0; Attempt < LayerAttempts && Placed < LayerCount; ++Attempt)
				{
					if (Accepted.Num() >= Controller->MaxTotalTrees || ClusterAccepted >= Settings->MaxTreesPerCluster)
					{
						break;
					}

					const float U = Rng.FRand();
					const float V = Rng.FRand();
					const float R = FMath::Sqrt(U);
					const float Theta = V * 2.0f * PI;
					const FVector2D Local(FMath::Cos(Theta) * R * RX, FMath::Sin(Theta) * R * RY);
					const float Rad = FMath::DegreesToRadians(Yaw);
					const FVector2D WorldXY(
						Center.X + Local.X * FMath::Cos(Rad) - Local.Y * FMath::Sin(Rad),
						Center.Y + Local.X * FMath::Sin(Rad) + Local.Y * FMath::Cos(Rad));

					if (MainSpline.bPresent && !WDForest::PointInPolygon(MainSpline.Polygon, WorldXY))
					{
						continue;
					}

					bool bExcluded = false;
					float ArtDensity = 1.0f;
					float ArtScale = 1.0f;
					float Weights[4] = { 0.25f, 0.25f, 0.25f, 0.25f };
					bool bOverrideWeights = false;
					for (const FWDArtRegionInfo& Region : ArtRegions)
					{
						if (!WDForest::PointInPolygon(Region.Polygon, WorldXY))
						{
							continue;
						}
						if (Region.Mode == EWDForestArtMode::Exclude)
						{
							bExcluded = true;
							break;
						}
						const float W = WDForest::ArtRegionWeight(Region, WorldXY);
						if (W <= 0.0f)
						{
							continue;
						}
						if (Region.Mode == EWDForestArtMode::Add)
						{
							ArtDensity *= FMath::Lerp(1.0f, FMath::Max(0.0f, Region.DensityMultiplier), W);
						}
						else if (Region.Mode == EWDForestArtMode::Reduce)
						{
							ArtDensity *= FMath::Lerp(1.0f, FMath::Clamp(Region.DensityMultiplier, 0.0f, 1.0f), W);
						}
						ArtScale *= FMath::Lerp(1.0f, FMath::Max(0.0f, Region.TreeScaleMultiplier), W);
						if (Region.bOverrideComposition)
						{
							for (int32 k = 0; k < 4; ++k)
							{
								Weights[k] = FMath::Lerp(Weights[k], Region.CompositionWeights[k], W);
							}
							bOverrideWeights = true;
						}
					}
					if (bExcluded)
					{
						continue;
					}
					if (!bOverrideWeights && Rng.FRand() > ArtDensity)
					{
						continue;
					}

					const FIntPoint Grid = Provider->WorldToGrid(FVector(WorldXY.X, WorldXY.Y, 0.0));
					if (!Provider->IsInsideGrid(Grid))
					{
						continue;
					}
					const float Height = Provider->GetHeightAtLocation(FVector(WorldXY.X, WorldXY.Y, 0.0));
					const float Slope = WDForest::MacroSlope(*Provider, FVector(WorldXY.X, WorldXY.Y, 0.0), 250.0f);
					if (!Provider->IsLand(Grid.X, Grid.Y) || Height < 80.0f || Slope > 0.60f)
					{
						++RejectedTerrain;
						continue;
					}
					const float CoastCells = static_cast<float>(Provider->GetDistanceToCoast(Grid.X, Grid.Y));

					TArray<FString> LayerSpecies;
					if (bMainLayer)
					{
						LayerSpecies = Composition.MainSpecies;
					}
					else if (bSupportLayer)
					{
						LayerSpecies = Composition.SupportSpecies;
					}
					else
					{
						LayerSpecies = Composition.MainSpecies;
						LayerSpecies.Append(Composition.SupportSpecies);
					}
					if (LayerSpecies.Num() == 0)
					{
						continue;
					}

					float LayerWeights[32];
					int32 ProfileIndices[32];
					int32 NumChoices = 0;
					for (const FString& SpeciesName : LayerSpecies)
					{
						if (NumChoices >= 32)
						{
							break;
						}
						const int32* ProfileIndex = ProfileByName.Find(SpeciesName);
						if (!ProfileIndex)
						{
							continue;
						}
						ProfileIndices[NumChoices] = *ProfileIndex;
						LayerWeights[NumChoices] = FMath::Max(0.001f, Profiles[*ProfileIndex].Weight);
						++NumChoices;
					}
					if (NumChoices == 0)
					{
						continue;
					}
					const int32 Choice = WDForest::PickWeighted(LayerWeights, NumChoices, Rng);
					const int32 ProfileIndex = ProfileIndices[FMath::Clamp(Choice, 0, NumChoices - 1)];
					const FWDTreeProfile& Profile = Profiles[ProfileIndex];

					if (CoastCells < Profile.MinCoastCells || CoastCells > Profile.MaxCoastCells ||
						Height < Profile.MinHeightCm || Height > Profile.MaxHeightCm || Slope > Profile.MaxSlopeRatio)
					{
						++RejectedSpecies;
						continue;
					}
					if (bMainLayer && !bSupportLayer && CompositionId == static_cast<int32>(EWDForestComposition::Conifer) && CoastCells < 26.0f)
					{
						continue;
					}

					const float Scale = Rng.FRandRange(Profile.ScaleMin, Profile.ScaleMax) * FMath::Max(0.5f, ArtScale) * Controller->ScaleMultiplier;
					const float Trunk = FMath::Max(Profile.TrunkRadiusCm * Scale, 10.0f);
					const float Canopy = FMath::Clamp(Profile.CanopyRadiusCm * Scale, 30.0f, 650.0f);

					// Voxel-friendly alignment: large trunks center in block, small ones may sit on a corner jitter.
					const FVector Origin = Provider->GetGridMinWorld();
					FVector Snapped = FVector(WorldXY.X, WorldXY.Y, 0.0) - Origin;
					Snapped = (Trunk >= 32.0f) ? WDForest::SnapToVoxelCenter(Snapped, BlockSize)
						: WDForest::SnapToVoxelCorner(Snapped, BlockSize);
					Snapped += Origin;
					if (MainSpline.bPresent && !WDForest::PointInPolygon(MainSpline.Polygon, FVector2D(Snapped.X, Snapped.Y)))
					{
						continue;
					}

					const FIntPoint RootCell = Provider->WorldToGrid(Snapped);
					if (!Provider->IsInsideGrid(RootCell)) continue;
					const bool Beach = Provider->GetTerrainType(RootCell.X, RootCell.Y) == EIslandBlockType::Sand;
					if (!WDTreePolicy::AcceptSurface(Beach, Profile.Mesh == Controller->BeachTreeMesh.ToSoftObjectPath())) continue;
					const float Requested = FMath::Max(Composition.MinSpacingCm, BlockSize * (3.f + R)) * Controller->TreeSpacing;
					if (GlobalHash.Overlaps(FVector2D(Snapped.X, Snapped.Y), Trunk, Canopy,
						FMath::Max(1.f, Settings->TrunkClearanceFactor), Settings->CanopyClearanceFactor, 2,
						WDTreePolicy::RootSpacing(BlockSize, Requested, Beach)))
					{
						++RejectedSpace;
						continue;
					}

					// Avoid five terrain queries for already occupied positions.
					if (!WDTerrain::IsDryRoot(*Provider, OceanWaterZ, Snapped, Trunk))
					{
						++RejectedWater;
						continue;
					}
					FWDTerrainSample FinalSample;
					if (!WDTerrain::Sample(*Provider, Snapped, 250.f, FinalSample, OceanWaterZ) ||
						!FinalSample.DryLandOnly() || FinalSample.CoastCells < Controller->MinCoastCells || FinalSample.HeightCm < Controller->MinHeightCm ||
						FinalSample.HeightCm > Controller->MaxHeightCm || FinalSample.SlopeRatio > Controller->MaxSlopeRatio ||
						WDForest::SpeciesWeight(Profile, FinalSample.CoastCells, FinalSample.HeightCm, FinalSample.SlopeRatio) <= 0)
					{ ++RejectedTerrain; continue; }
					int32 FinalComposition = CompositionId;
					if (!Pack->Allows(ArtRegions, FVector2D(Snapped), Profile.Species, FinalComposition))
					{ ++RejectedSpecies; continue; }
					const float MinH = WDPlacement::GroundZ(*Provider, Snapped, Trunk, 0.f, 0.f) - SeaLevelZ;
					const float MaxH = MinH + WDTerrain::SupportSpread(*Provider, Snapped, Trunk);
					if (SeaLevelZ + MinH - 3.f < OceanWaterZ) { ++RejectedWater; continue; }
					const float Tolerance = Controller->SupportMultiplier * ((Trunk >= 32.0f) ? Settings->SupportToleranceLargeCm : Settings->SupportToleranceSmallCm);
					if (MaxH - MinH > Tolerance)
					{
						++RejectedSupport;
						continue;
					}

					FWDTreeCandidate Candidate;
					Candidate.Location = FVector(Snapped.X, Snapped.Y, SeaLevelZ + MinH + Profile.PivotOffsetCm * Scale - 3.0f);
					// Voxel style: 90 degree yaw steps, slight deterministic variation only.
					const int32 YawStep = Rng.RandRange(0, 3);
					Candidate.Rotation = FRotator(0.0f, YawStep * 90.0f, 0.0f);
					Candidate.Scale = Scale;
					Candidate.Trunk = Trunk;
					Candidate.Canopy = Canopy;
					Candidate.Height = Profile.Mesh.IsValid() ? 0.0f : 0.0f;
					Candidate.ProfileIndex = ProfileIndex;
					Candidate.CompositionId = FinalComposition;
					Candidate.ClusterId = ClusterId;
					Accepted.Add(Candidate);
					Controller->RootRecords.Add(Controller->RootKey(Candidate.Location), AWDForestGenerator::FRootRecord{ClusterId, FinalComposition, Trunk, Profile.PivotOffsetCm * Scale, Canopy});

					GlobalHash.Add({FVector2D(Snapped), Trunk, Canopy, 0});

					++ClusterAccepted;
				}
			};

			const int32 MainCount = FMath::Max(1, FMath::RoundToInt(Target * Settings->MainLayerFraction));
			const int32 SupportCount = FMath::Max(1, FMath::RoundToInt(Target * Settings->SupportLayerFraction));
			const int32 NormalCount = FMath::Max(0, Target - MainCount - SupportCount);
			TryLayer(true, false, MainCount);
			TryLayer(false, false, NormalCount);
			TryLayer(false, true, SupportCount);
			++ClustersProcessed;
		}
	}

	if (Accepted.Num() == 0)
	{
		PCGE_LOG(Warning, GraphAndLog, FText::FromString(TEXT("ForestTrees: no valid trees produced.")));
	}
	PCGE_LOG(Warning, GraphAndLog, FText::FromString(FString::Printf(
		TEXT("ForestTrees: clusterPoints=%d accepted=%d terrain=%d water=%d species=%d support=%d space=%d"),
		TotalClusterPoints, Accepted.Num(), RejectedTerrain, RejectedWater, RejectedSpecies, RejectedSupport, RejectedSpace)));

	UPCGBasePointData* TreeNewBase = FPCGContext::NewPointData_AnyThread(Context);
	UPCGPointData* OutputData = Cast<UPCGPointData>(TreeNewBase);
	if (!OutputData)
	{
		OutputData = NewObject<UPCGPointData>(Context->ExecutionSource.GetObject());
	}
	PCGE_LOG(Warning, GraphAndLog, FText::FromString(FString::Printf(
		TEXT("ForestTrees: newbase=%s outdata=%s"), TreeNewBase ? *TreeNewBase->GetClass()->GetName() : TEXT("null"),
		OutputData ? TEXT("ok") : TEXT("null"))));
	if (!OutputData)
	{
		return true;
	}
	const TArray<FPCGTaggedData>& InitInputs = Context->InputData.GetInputsByPin(FName(TEXT("In")));
	const UPCGPointData* InitSource = InitInputs.Num() > 0 ? Cast<UPCGPointData>(InitInputs[0].Data) : nullptr;
	FPCGInitializeFromDataParams InitParams(InitSource);
	InitParams.bInheritSpatialData = false;
	InitParams.bInheritMetadata = false;
	InitParams.bInheritAttributes = false;
	OutputData->InitializeFromDataWithParams(InitParams);
	OutputData->SetNumPoints(Accepted.Num(), false);
	OutputData->AllocateProperties(EPCGPointNativeProperties::All);
	PCGE_LOG(Warning, GraphAndLog, FText::FromString(FString::Printf(
		TEXT("ForestTrees: outputData=%s points=%d accepted=%d"), OutputData ? *OutputData->GetClass()->GetName() : TEXT("null"),
		OutputData ? OutputData->GetNumPoints() : -1, Accepted.Num())));

	UPCGMetadata* OutMeta = OutputData->MutableMetadata();
	auto* MeshAttr = OutMeta->FindOrCreateAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))), FSoftObjectPath(), false, true);
	auto* SpeciesAttr = OutMeta->FindOrCreateAttribute<FString>(FPCGAttributeIdentifier(FName(TEXT("Species"))), FString(), false, true);
	auto* CompAttr = OutMeta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))), 0, false, true);
	auto* ClusterAttr = OutMeta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))), 0, false, true);
	auto* TrunkAttr = OutMeta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("TrunkRadius"))), 0.0f, false, true);
	auto* CanopyAttr = OutMeta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("CanopyRadius"))), 0.0f, false, true);
	auto* HeightAttr = OutMeta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Height"))), 0.0f, false, true);
	auto* VersionAttr = OutMeta->FindOrCreateAttribute<int64>(FPCGAttributeIdentifier(FName(TEXT("TerrainVersion"))), 0, false, true);

	// FindOrCreateAttribute can reallocate the metadata attribute array; re-fetch pointers before writing.
	MeshAttr = OutMeta->GetMutableTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))));
	SpeciesAttr = OutMeta->GetMutableTypedAttribute<FString>(FPCGAttributeIdentifier(FName(TEXT("Species"))));
	CompAttr = OutMeta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))));
	ClusterAttr = OutMeta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))));
	TrunkAttr = OutMeta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("TrunkRadius"))));
	CanopyAttr = OutMeta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("CanopyRadius"))));
	HeightAttr = OutMeta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Height"))));
	VersionAttr = OutMeta->GetMutableTypedAttribute<int64>(FPCGAttributeIdentifier(FName(TEXT("TerrainVersion"))));

	TArray<FPCGPoint> OutPoints;
	TArray<int64> Keys;
	OutPoints.Reserve(Accepted.Num());
	Keys.Reserve(Accepted.Num());
	for (int32 i = 0; i < Accepted.Num(); ++i)
	{
		const FWDTreeCandidate& Tree = Accepted[i];
		FPCGPoint Point;
		Point.Transform = FTransform(Tree.Rotation, Tree.Location, FVector(Tree.Scale));
		Point.Density = 1.0f;
		Point.Seed = HashCombineFast(GetTypeHash(FVector2D(Tree.Location)), GetTypeHash(Controller->ForestSeed));
		Point.MetadataEntry = OutMeta->AddEntry();
		Keys.Add(Point.MetadataEntry);
		OutPoints.Add(Point);
	}

	// AddEntry can reallocate attribute storage, so re-fetch once and write in bulk.
	MeshAttr = OutMeta->GetMutableTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))));
	SpeciesAttr = OutMeta->GetMutableTypedAttribute<FString>(FPCGAttributeIdentifier(FName(TEXT("Species"))));
	CompAttr = OutMeta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))));
	ClusterAttr = OutMeta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))));
	TrunkAttr = OutMeta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("TrunkRadius"))));
	CanopyAttr = OutMeta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("CanopyRadius"))));
	HeightAttr = OutMeta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Height"))));
	VersionAttr = OutMeta->GetMutableTypedAttribute<int64>(FPCGAttributeIdentifier(FName(TEXT("TerrainVersion"))));

	TArray<FSoftObjectPath> MeshValues; TArray<FString> SpeciesValues;
	TArray<int32> CompValues; TArray<int32> ClusterValues;
	TArray<float> TrunkValues; TArray<float> CanopyValues; TArray<float> HeightValues;
	TArray<int64> VersionValues;
	MeshValues.Reserve(Accepted.Num()); SpeciesValues.Reserve(Accepted.Num());
	CompValues.Reserve(Accepted.Num()); ClusterValues.Reserve(Accepted.Num());
	TrunkValues.Reserve(Accepted.Num()); CanopyValues.Reserve(Accepted.Num());
	HeightValues.Reserve(Accepted.Num()); VersionValues.Reserve(Accepted.Num());
	for (const FWDTreeCandidate& Tree : Accepted)
	{
		const FWDTreeProfile& Profile = Profiles[Tree.ProfileIndex];
		MeshValues.Add(Profile.Mesh);
		SpeciesValues.Add(Profile.Species);
		CompValues.Add(Tree.CompositionId);
		ClusterValues.Add(Tree.ClusterId);
		TrunkValues.Add(Tree.Trunk);
		CanopyValues.Add(Tree.Canopy);
		HeightValues.Add(Tree.Location.Z - SeaLevelZ);
		VersionValues.Add(static_cast<int64>(Provider->GetVersion()));
	}
	const TArrayView<const PCGMetadataEntryKey> KeyView = MakeArrayView(Keys);
	MeshAttr->SetValues(KeyView, MakeArrayView(MeshValues));
	SpeciesAttr->SetValues(KeyView, MakeArrayView(SpeciesValues));
	for (int32 i = 0; i < Keys.Num(); ++i)
	{
		CompAttr->SetValue(Keys[i], CompValues[i]);
		ClusterAttr->SetValue(Keys[i], ClusterValues[i]);
		TrunkAttr->SetValue(Keys[i], TrunkValues[i]);
		CanopyAttr->SetValue(Keys[i], CanopyValues[i]);
		HeightAttr->SetValue(Keys[i], HeightValues[i]);
		VersionAttr->SetValue(Keys[i], VersionValues[i]);
	}
	OutputData->SetPoints(OutPoints);

	FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef();
	Output.Data = OutputData;
	Output.Pin = FName(TEXT("Out"));

	if (Accepted.Num() > 0)
	{
		int32 NonEmpty = 0;
		for (const FPCGPoint& P : OutPoints)
		{
			if (!MeshAttr->GetValueFromItemKey(P.MetadataEntry).ToString().IsEmpty()) ++NonEmpty;
		}
		UE_LOG(LogTemp, Warning, TEXT("WD-Forest tree writeback: mesh='%s' species='%s' metaItems=%d meshEntries=%d nonEmpty=%d key0=%lld key1=%lld keyLast=%lld uniqueKeys=%d"),
			*MeshAttr->GetValueFromItemKey(OutPoints[0].MetadataEntry).ToString(), *SpeciesAttr->GetValueFromItemKey(OutPoints[0].MetadataEntry),
			OutMeta->GetItemCountForChild(), MeshAttr->GetNumberOfEntries(), NonEmpty,
			(long long)Keys[0], Keys.Num() > 1 ? (long long)Keys[1] : -1LL, (long long)Keys.Last(), TSet<int64>(Keys).Num());
	}

	UE_LOG(LogTemp, Warning, TEXT("WD-Forest trees: clusterPoints=%d processed=%d accepted=%d rejectedTerrain=%d rejectedWater=%d rejectedSpecies=%d rejectedSupport=%d rejectedSpace=%d version=%lld"),
		TotalClusterPoints, ClustersProcessed, Accepted.Num(), RejectedTerrain, RejectedWater, RejectedSpecies, RejectedSupport, RejectedSpace, Provider->GetVersion());
	PCGE_LOG(Warning, GraphAndLog, FText::FromString(FString::Printf(
		TEXT("ForestTrees: clusterPoints=%d accepted=%d terrain=%d water=%d species=%d support=%d space=%d"),
		TotalClusterPoints, Accepted.Num(), RejectedTerrain, RejectedWater, RejectedSpecies, RejectedSupport, RejectedSpace)));
	return true;
}
