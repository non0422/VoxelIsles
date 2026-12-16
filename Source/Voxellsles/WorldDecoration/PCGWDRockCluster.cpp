#include "PCGWDRockCluster.h"

#include "PCGContext.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGPointData.h"
#include "Helpers/PCGHelpers.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Engine/World.h"
#include "WDRockGeneratorActor.h"
#include "WDRockConfig.h"
#include "WDForestGeneratorActor.h"
#include "Common/WDCluster.h"
#include "Common/WDPlacement.h"
#include "Common/WDSpatial.h"
#include "Common/WDTerrain.h"
#include "WDRockCommon.h"
#include "../Terrain/IslandTerrainData.h"

#define LOCTEXT_NAMESPACE "PCGWDRockCluster"


#if WITH_EDITOR
FName UPCGWDRockClusterSettings::GetDefaultNodeName() const { return FName(TEXT("RockCluster")); }
FText UPCGWDRockClusterSettings::GetDefaultNodeTitle() const { return LOCTEXT("RockClusterTitle", "Rock Cluster"); }
FText UPCGWDRockClusterSettings::GetNodeTooltipText() const { return LOCTEXT("RockClusterTooltip", "Places companion small/medium rocks around each large rock from Rock Large."); }
#endif

TArray<FPCGPinProperties> UPCGWDRockClusterSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(TEXT("In"), EPCGDataType::Point);
	return Pins;
}

TArray<FPCGPinProperties> UPCGWDRockClusterSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(TEXT("Out"), EPCGDataType::Point);
	return Pins;
}

FPCGElementPtr UPCGWDRockClusterSettings::CreateElement() const
{
	return MakeShared<FPCGWDRockClusterElement>();
}

static void ApplyArtAt(const TArray<FWDRockArtRegionInfo>& Regions, const FVector2D& P,
	float& DensityMult, float& SizeMult,
	bool& bHaveReplace, float (&ReplaceWeights)[4], int32& ReplacePriority)
{
	for (const FWDRockArtRegionInfo& R : Regions)
	{
		if (R.Mode == EWDRockArtMode::Exclude || !WDRock::PointInPolygon(R.Polygon, P)) continue;
		const float W = WDRock::ArtRegionWeight(R, P);
		if (W <= 0.0f) continue;
		if (R.Mode == EWDRockArtMode::Add || R.Mode == EWDRockArtMode::Reduce)
		{
			const float D = R.Mode == EWDRockArtMode::Add ? R.DensityMultiplier : (1.0f / FMath::Max(R.DensityMultiplier, 0.001f));
			DensityMult *= FMath::Lerp(1.0f, D, W);
			SizeMult *= FMath::Lerp(1.0f, R.ClusterSizeMultiplier, W) * FMath::Lerp(1.0f, R.RockScaleMultiplier, W);
		}
		else if (R.Mode == EWDRockArtMode::Replace && R.bOverrideComposition && R.Priority >= ReplacePriority)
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

bool FPCGWDRockClusterElement::ExecuteInternal(FPCGContext* Context) const
{
	const UPCGWDRockClusterSettings* Settings = Context->GetInputSettings<UPCGWDRockClusterSettings>();
	check(Settings);

	UPCGComponent* ExecComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
	UWorld* World = ExecComponent ? ExecComponent->GetWorld() : nullptr;
	if (!World) return true;

	const AWDRockGenerator* Controller = ExecComponent ? Cast<AWDRockGenerator>(ExecComponent->GetOwner()) : nullptr;
	if (!Controller) Controller = GetDefault<AWDRockGenerator>();
	if (!Controller) return true;

	const UWDCRockCompositions* Compositions = Controller->CompositionAsset.LoadSynchronous();
	const UWDCRockProfiles* Profiles = Controller->ProfileAsset.LoadSynchronous();
	if (!Compositions || !Profiles || Compositions->Compositions.Num() == 0 || Profiles->RockProfiles.Num() == 0)
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("RockClusterNoCatalog", "RockCluster: missing profiles or compositions."));
		return true;
	}

	const TSharedPtr<const FIslandTerrainDataProvider> Provider =
		WDTerrain::Resolve(World, Controller->TerrainVolumeActorName, ExecComponent);
	if (!Provider.IsValid())
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("RockClusterNoTerrain", "RockCluster: terrain provider invalid."));
		return true;
	}

	double OceanWaterZ = 0.0;
	AIslandOceanActor* Ocean = WDTerrain::ResolveOcean(World, Controller->TerrainVolumeActorName, ExecComponent, OceanWaterZ);
	if (!Ocean && !Controller->bAllowUnderwater)
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("RockClusterNoOcean", "RockCluster: ocean invalid (required for dry-land filtering)."));
		return true;
	}

	FWDRockMainSplineInfo MainSpline;
	if (!WDRock::BuildMainSpline(World, MainSpline))
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("RockClusterBadSpline", "RockCluster: invalid main spline."));
		return true;
	}
	if (Controller->GenerationMode == EWDRockGenerationMode::WholeIsland) MainSpline = FWDRockMainSplineInfo();
	if (Controller->GenerationMode == EWDRockGenerationMode::MainSpline && !MainSpline.bPresent) return true;

	TArray<FWDRockArtRegionInfo> ArtRegions;
	WDRock::BuildArtRegions(World, ArtRegions);

	TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(TEXT("In"));
	if (Inputs.Num() == 0) return true;

	if (!Controller->bEnableClusters)
	{
		// Pass large rocks through unchanged so the graph still resolves a spawner input.
		for (const FPCGTaggedData& Input : Inputs)
		{
			FPCGTaggedData& Out = Context->OutputData.TaggedData.Emplace_GetRef(Input);
			Out.Pin = FName(TEXT("Out"));
			Out.Data = Input.Data;
		}
		return true;
	}

	const float BlockSize = Provider->GetBlockSizeCm();
	const FVector GridMin = Provider->GetGridMinWorld();

	// Reusable workspace.
	FWDSpatialHash Hash(500.0f);
	TArray<FPCGPoint> OutPoints;
	TArray<FSoftObjectPath> OutMeshes;
	TArray<int32> OutComposition;
	TArray<int32> OutCluster;
	TArray<float> OutRadius;

	int32 LargeCount = 0;
	int32 CompanionCount = 0;

	for (const FPCGTaggedData& Input : Inputs)
	{
		const UPCGPointData* Source = Cast<UPCGPointData>(Input.Data);
		if (!Source) continue;
		const TArray<FPCGPoint>& Points = Source->GetPoints();
		const UPCGMetadata* Meta = Source->ConstMetadata();

		const FPCGMetadataAttribute<int32>* ClusterIdAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID")))) : nullptr;
		const FPCGMetadataAttribute<int32>* CompIdAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID")))) : nullptr;
		const FPCGMetadataAttribute<float>* RadiusXAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusX")))) : nullptr;
		const FPCGMetadataAttribute<float>* RadiusYAttr = Meta ? Meta->GetConstTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusY")))) : nullptr;
		const FPCGMetadataAttribute<FSoftObjectPath>* MeshAttrIn = Meta ? Meta->GetConstTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath")))) : nullptr;
		const FPCGMetadataAttribute<int32>* MeshIndexAttr = Meta ? Meta->GetConstTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("MeshIndex")))) : nullptr;

		for (const FPCGPoint& P : Points)
		{
			const int64 Key = P.MetadataEntry;
			const int32 ClusterId = ClusterIdAttr ? ClusterIdAttr->GetValueFromItemKey(Key) : 0;
			const int32 CompositionId = CompIdAttr ? CompIdAttr->GetValueFromItemKey(Key) : 0;
			const float RX = RadiusXAttr ? RadiusXAttr->GetValueFromItemKey(Key) : 60.0f;
			const float RY = RadiusYAttr ? RadiusYAttr->GetValueFromItemKey(Key) : RX;
			FSoftObjectPath ParentMesh;
			if (MeshIndexAttr && Profiles && Profiles->RockProfiles.IsValidIndex(MeshIndexAttr->GetValueFromItemKey(Key)))
			{
				ParentMesh = Profiles->RockProfiles[MeshIndexAttr->GetValueFromItemKey(Key)].Mesh;
			}
			else if (MeshAttrIn)
			{
				ParentMesh = MeshAttrIn->GetValueFromItemKey(Key);
			}

			// (1) The large rock itself occupies and passes through, preserving its MeshPath.
			Hash.Add(FWDOccupancyEntry{ FVector2D(P.Transform.GetLocation()), RX, 0.0f, 0 });
			OutPoints.Add(P);
			OutMeshes.Add(ParentMesh);
			OutComposition.Add(CompositionId);
			OutCluster.Add(ClusterId);
			OutRadius.Add(RX);
			++LargeCount;

			// (2) Companion rocks around the parent.
			const FWDRockComposition* Comp = Compositions->Compositions.IsValidIndex(CompositionId) ? &Compositions->Compositions[CompositionId] : nullptr;
			if (!Comp) continue;

			const FVector2D Center = FVector2D(P.Transform.GetLocation());
			const float Spread = FMath::Max(120.0f, FMath::Max(RX, RY) * 4.0f * Controller->ClusterSizeMultiplier);
			// Reserve every input landmark, including those not yet emitted.
			const int32 Remaining = FMath::Max(0, Controller->MaxTotalRocks - Points.Num() - CompanionCount);
			const int32 Target = FMath::Clamp(Controller->MaxRocksPerCluster, 0, FMath::Min(Remaining, 32));

			// Collect eligible companion profiles (non-Large classes preferred).
			TArray<const FWDRockProfile*> CompanionPool;
			for (const FWDRockProfile& Pr : Profiles->RockProfiles)
			{
				if (Pr.Class >= EWDRockClass::Large) continue; // companions are Medium/Small/Pebble only
				if (Comp->CompanionRocks.Contains(Pr.Name) || Comp->MainRocks.Contains(Pr.Name))
				{
					CompanionPool.Add(&Pr);
				}
			}
			if (CompanionPool.Num() == 0) continue;

			FRandomStream Stream = WDCluster::MakeStream(Controller->RockSeed, ClusterId, 7);

			int32 Placed = 0;
			int32 Attempts = 0;
			while (Placed < Target && Attempts < Target * 16)
			{
				++Attempts;
				// Sample within an ellipse around the parent, biased toward its rim.
				const FVector2D Offset = WDCluster::SampleEllipse(Center, Spread, Spread, 0.0f, Stream);
				const FVector2D XY = Offset;

				if (MainSpline.bPresent && !WDRock::PointInPolygon(MainSpline.Polygon, XY)) continue;

				float ArtDensity = 1.0f, ArtSize = 1.0f;
				bool bHaveReplace = false; float ReplaceWeights[4] = { 1, 1, 1, 1 }; int32 ReplacePriority = -1;
				ApplyArtAt(ArtRegions, XY, ArtDensity, ArtSize, bHaveReplace, ReplaceWeights, ReplacePriority);
				{
					bool bExcluded = false;
					for (const FWDRockArtRegionInfo& R : ArtRegions)
					{
						if (R.Mode == EWDRockArtMode::Exclude && WDRock::PointInPolygon(R.Polygon, XY)) { bExcluded = true; break; }
					}
					if (bExcluded) continue;
				}

				const FIntPoint Grid = Provider->WorldToGrid(FVector(XY, 0.0f));
				if (!Provider->IsInsideGrid(Grid)) continue;
				const float Height = Provider->GetHeightAtLocation(FVector(XY, 0.0f));
				if (Height < Controller->MinHeightCm || Height > Controller->MaxHeightCm) continue;
				const float Slope = WDRock::MacroSlope(*Provider, FVector(XY, 0.0f), 300.0f);
				if (Slope > Controller->MaxSlopeRatio) continue;
				if (!Provider->IsLand(Grid.X, Grid.Y)) continue;

				FWDTerrainSample Sample;
				if (!WDTerrain::Sample(*Provider, FVector(XY, 0.0f), 260.0f, Sample, OceanWaterZ)) continue;
				if (!Controller->bAllowUnderwater && !Sample.DryLandOnly()) continue;

				// Pick a companion profile.
				const FWDRockProfile* Sel = CompanionPool[Stream.RandHelper(CompanionPool.Num())];
				const float CoastM = Sample.CoastCells * BlockSize * 0.01f;
				if (WDRock::RockWeight(*Sel, CoastM, Height, Slope) <= 0.0f) continue;

				const float Scale = Stream.FRandRange(Sel->ScaleMin, Sel->ScaleMax) * ArtSize * Controller->ScaleMultiplier;
				const float Radius = Sel->RadiusCm * Scale;
				if (Radius < 15.0f) continue;

				// Forest avoidance (trunk only; canopy tolerated for small rocks).
				AWDForestGenerator* Forest = const_cast<AWDRockGenerator*>(Controller)->ResolveForestGenerator();
				if (Forest)
				{
					FWDInfluenceQuery FQ;
					if (Forest->QueryForest(XY, Radius + Controller->AvoidForestTrunkCm, 0, FQ))
					{
						bool bConflict = false;
						for (const FWDInfluencePoint& T : FQ.Nearby)
						{
							const float D = FVector2D::Distance(XY, FVector2D(T.TreeTransform.GetLocation()));
							if (D < T.TreeOccupancy + Radius + Controller->AvoidForestTrunkCm) { bConflict = true; break; }
						}
						if (bConflict) continue;
					}
				}

				// Support footprint.
				const float SpreadLocal = WDTerrain::SupportSpread(*Provider, FVector(XY, 0.0f), Radius);
				if (SpreadLocal > 250.0f * Controller->SupportMultiplier) continue;

				// Spacing against parent and other companions.
				if (Hash.Overlaps(XY, Radius, 0.0f, 1.15f, 0.0f, 2, Controller->ClusterMinSpacing)) continue;

				// Voxel alignment + embed.
				FVector2D SnapXY = XY;
				if (Controller->bSnapToVoxel)
				{
					if (Radius >= 32.0f) { const FVector S = WDPlacement::SnapCenter(FVector(SnapXY.X, SnapXY.Y, 0.0f), FMath::Max(1.0f, BlockSize)); SnapXY = FVector2D(S.X, S.Y); }
					else { const FVector S = WDPlacement::SnapCorner(FVector(SnapXY.X, SnapXY.Y, 0.0f), FMath::Max(1.0f, BlockSize)); SnapXY = FVector2D(S.X, S.Y); }
				}
				// Water check: full footprint must stay on dry land.
				if (!Controller->bAllowUnderwater && Ocean && !WDTerrain::IsDryRoot(*Provider, OceanWaterZ, FVector(SnapXY.X, SnapXY.Y, 0.0f), Radius)) continue;

				const float Embed = FMath::Max(0.0f, Sel->PivotOffsetCm * Scale) + Controller->EmbedDepthCm;
				const float Z = Sample.SurfaceWorldZ() - Embed;

				FTransform T(FQuat::Identity, FVector(SnapXY.X, SnapXY.Y, Z), FVector(Scale));
				T.SetRotation(FQuat(FRotator(0.0f, Stream.FRandRange(0.0f, 360.0f), 0.0f)));

				Hash.Add(FWDOccupancyEntry{ SnapXY, Radius, 0.0f, 0 });

				OutPoints.Add(FPCGPoint(T, 1.0f, 0));
				OutMeshes.Add(FSoftObjectPath(Sel->Mesh));
				OutComposition.Add(CompositionId);
				OutCluster.Add(ClusterId);
				OutRadius.Add(Radius);

				// Record root for publication.
				const AWDRockGenerator* MutableController = const_cast<AWDRockGenerator*>(Controller);
				MutableController->RootRecords.Add(
					AWDRockGenerator::RootKey(FVector(SnapXY.X, SnapXY.Y, Z)),
					AWDRockGenerator::FRockRecord{ ClusterId, CompositionId, Radius, Embed });
				++Placed;
				++CompanionCount;
			}
		}
		break; // Single input source.
	}

	// Build output point data.
	UPCGBasePointData* NewBase = FPCGContext::NewPointData_AnyThread(Context);
	UPCGPointData* OutData = Cast<UPCGPointData>(NewBase);
	if (!OutData) OutData = NewObject<UPCGPointData>(Context->ExecutionSource.GetObject());

	const TArray<FPCGTaggedData>& InitInputs = Context->InputData.GetInputsByPin(FName(TEXT("In")));
	const UPCGPointData* InitSource = InitInputs.Num() > 0 ? Cast<UPCGPointData>(InitInputs[0].Data) : nullptr;
	FPCGInitializeFromDataParams InitParams(InitSource);
	InitParams.bInheritSpatialData = false;
	InitParams.bInheritMetadata = false;
	InitParams.bInheritAttributes = false;
	OutData->InitializeFromDataWithParams(InitParams);
	OutData->SetNumPoints(OutPoints.Num(), false);
	OutData->AllocateProperties(EPCGPointNativeProperties::All);
	UPCGMetadata* Meta = OutData->MutableMetadata();
	Meta->FindOrCreateAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))), FSoftObjectPath(), false, true);
	Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))), 0);
	Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))), 0);
	Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Radius"))), 0.0f);

	// FindOrCreateAttribute can reallocate the metadata attribute array; re-fetch pointers before writing.
	auto* MeshAttr = Meta->GetMutableTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))));
	auto* CompAttr = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))));
	auto* ClusterAttr = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))));
	auto* RadiusAttr = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Radius"))));

	TArray<int64> EntryKeys;
	EntryKeys.Reserve(OutPoints.Num());
	for (int32 i = 0; i < OutPoints.Num(); ++i)
	{
		const int64 Entry = Meta->AddEntry();
		OutPoints[i].MetadataEntry = Entry;
		EntryKeys.Add(Entry);
	}

	// AddEntry can reallocate attribute storage; re-fetch once and write.
	MeshAttr = Meta->GetMutableTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))));
	CompAttr = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))));
	ClusterAttr = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))));
	RadiusAttr = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Radius"))));

	for (int32 i = 0; i < OutPoints.Num(); ++i)
	{
		const int64 Entry = EntryKeys[i];
		MeshAttr->SetValue(Entry, OutMeshes[i]);
		CompAttr->SetValue(Entry, OutComposition[i]);
		ClusterAttr->SetValue(Entry, OutCluster[i]);
		RadiusAttr->SetValue(Entry, OutRadius[i]);
	}
	OutData->SetPoints(OutPoints);

	for (const FPCGTaggedData& Input : Inputs)
	{
		FPCGTaggedData& Out = Context->OutputData.TaggedData.Emplace_GetRef(Input);
		Out.Pin = FName(TEXT("Out"));
		Out.Data = OutData;
		break;
	}

	UE_LOG(LogTemp, Warning, TEXT("WD-RockCluster: large=%d companions=%d total=%d"),
		LargeCount, CompanionCount, OutPoints.Num());

	return true;
}

#undef LOCTEXT_NAMESPACE
