// Copyright Voxellsles. All Rights Reserved.

#include "PCGWDRockLarge.h"

#include "PCGContext.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Data/PCGPointData.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Engine/World.h"

#include "WDRockGeneratorActor.h"
#include "WDRockConfig.h"
#include "WDForestGeneratorActor.h"
#include "Common/WDCluster.h"
#include "Common/WDRegion.h"
#include "Common/WDPlacement.h"
#include "Common/WDSpatial.h"
#include "Common/WDTerrain.h"
#include "../Terrain/IslandTerrainData.h"

#define LOCTEXT_NAMESPACE "WDRockLarge"


#if WITH_EDITOR
FName UPCGWDRockLargeSettings::GetDefaultNodeName() const { return FName(TEXT("RockLarge")); }
FText UPCGWDRockLargeSettings::GetDefaultNodeTitle() const { return LOCTEXT("RockLargeTitle", "Rock Large"); }
FText UPCGWDRockLargeSettings::GetNodeTooltipText() const { return LOCTEXT("RockLargeTip", "Selects large landmark rocks from a candidate grid using terrain, forest and density rules."); }
#endif

TArray<FPCGPinProperties> UPCGWDRockLargeSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(FName(TEXT("In")), EPCGDataType::Point);
	return Pins;
}

TArray<FPCGPinProperties> UPCGWDRockLargeSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(FName(TEXT("Out")), EPCGDataType::Point);
	return Pins;
}

static void ApplyArtAt(const TArray<FWDRockArtRegionInfo>& Regions, const FVector2D& P,
	float& DensityMult, float& SizeMult, bool& bHaveReplace, float ReplaceWeights[4], int32& ReplacePriority)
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
		if (R.Mode == EWDRockArtMode::Add || R.Mode == EWDRockArtMode::Reduce)
		{
			DensityMult *= FMath::Lerp(1.0f, R.DensityMultiplier, W);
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

class FPCGWDRockLargeElement : public IPCGElement
{
public:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }

	virtual bool ExecuteInternal(FPCGContext* Context) const override
	{
		const UPCGWDRockLargeSettings* Settings = Context->GetInputSettings<UPCGWDRockLargeSettings>();
		UPCGComponent* ExecComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
		if (!ExecComponent)
		{
			return true;
		}
		UWorld* World = ExecComponent->GetWorld();
		const AWDRockGenerator* Controller = ExecComponent ? Cast<AWDRockGenerator>(ExecComponent->GetOwner()) : nullptr;
		if (!Controller)
		{
			Controller = GetDefault<AWDRockGenerator>();
		}

		UWDCRockCompositions* Compositions = Controller->CompositionAsset.LoadSynchronous();
		UWDCRockProfiles* Profiles = Controller->ProfileAsset.LoadSynchronous();
		if (!Compositions || !Profiles)
		{
			return true;
		}

		TSharedPtr<const FIslandTerrainDataProvider> Provider = WDTerrain::Resolve(World, Controller->TerrainVolumeActorName, ExecComponent);
		if (!Provider.IsValid())
		{
			PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("RockLarge: terrain provider invalid.")));
			return true;
		}
		double OceanZ = 0.0;
		AIslandOceanActor* Ocean = WDTerrain::ResolveOcean(World, Controller->TerrainVolumeActorName, ExecComponent, OceanZ);
		if (!Ocean && !Controller->bAllowUnderwater)
		{
			PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("RockLarge: ocean invalid.")));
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
			PCGE_LOG(Error, GraphAndLog, FText::FromString(TEXT("RockLarge: main spline invalid.")));
			return true;
		}
		TArray<FWDRockArtRegionInfo> ArtRegions;
		WDRock::BuildArtRegions(World, ArtRegions);

		TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(FName(TEXT("In")));
		if (Inputs.IsEmpty())
		{
			return true;
		}

		TArray<FPCGPoint> OutPoints;
		TArray<int32> OutClusterIds, OutCompositionIds;
		TArray<float> OutRadiusX, OutRadiusY, OutRotation, OutDensity;
		TArray<int32> OutClass;
		TArray<FSoftObjectPath> OutMesh;
		TArray<int32> OutMeshIndices;

		const int32 MaxClusters = FMath::Min(FMath::Max(0, FMath::Min(Controller->LargeRockCount, 400)), Controller->MaxTotalRocks);
		if (MaxClusters <= 0)
		{
			return true;
		}

		TArray<FVector2D> AcceptedCenters;
		TArray<float> AcceptedRadii;
		const float AvoidTrunk = Controller->AvoidForestTrunkCm;
		const int32 GiantBudget = FMath::Max(0, Controller->GiantRockCount);
		int32 GiantPlaced = 0;
		int32 TotalInput = 0;

		for (const FPCGTaggedData& Input : Inputs)
		{
			const UPCGPointData* InData = Cast<UPCGPointData>(Input.Data);
			if (!InData)
			{
				continue;
			}
			TArray<FPCGPoint> Points = InData->GetPoints();
			TotalInput += Points.Num();
			Points.Sort([](const FPCGPoint& A, const FPCGPoint& B)
			{
				if (A.Transform.GetLocation().Y != B.Transform.GetLocation().Y)
				{
					return A.Transform.GetLocation().Y < B.Transform.GetLocation().Y;
				}
				return A.Transform.GetLocation().X < B.Transform.GetLocation().X;
			});

			const int32 CandidateLimit = FMath::Min(Points.Num(), FMath::Max(1, Controller->CandidateSamples));
			for (int32 Index = 0; Index < CandidateLimit; ++Index)
			{
				if (OutPoints.Num() >= MaxClusters)
				{
					break;
				}
				const FPCGPoint& Pt = Points[Index];
				const FVector L = Pt.Transform.GetLocation();
				const FVector2D P(L.X, L.Y);
				const FIntPoint Grid(FMath::FloorToInt(L.X), FMath::FloorToInt(L.Y));

				if (MainSpline.bPresent && !WDRock::PointInPolygon(MainSpline.Polygon, P))
				{
					continue;
				}
				if (!Provider->IsInsideGrid(L))
				{
					continue;
				}

				FWDTerrainSample Sample;
				if (!WDTerrain::Sample(*Provider, L, 300.0f, Sample, OceanZ))
				{
					continue;
				}
				if (Sample.HeightCm < Controller->MinHeightCm || Sample.HeightCm > Controller->MaxHeightCm)
				{
					continue;
				}
				if (WDRock::MacroSlope(*Provider, L, 300.0f) > Controller->MaxSlopeRatio)
				{
					continue;
				}
				if (Ocean && !Controller->bAllowUnderwater && !Sample.DryLandOnly())
				{
					continue;
				}

				const float Noise = 0.5f + 0.5f * FMath::Sin(L.X * 0.00023f + 1.1f) * FMath::Cos(L.Y * 0.00019f - 0.4f);
				float DensityBase = WDRock::RockDensity(Sample.CoastCells, Sample.HeightCm, Noise);

				float DensityMult = 1.0f, SizeMult = 1.0f;
				bool bHaveReplace = false;
				float ReplaceWeights[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
				int32 ReplacePriority = INT_MIN;
				ApplyArtAt(ArtRegions, P, DensityMult, SizeMult, bHaveReplace, ReplaceWeights, ReplacePriority);

				FRandomStream Stream(FMath::Abs(Controller->RockSeed) + Index * 7919 + Grid.X * 31 + Grid.Y * 17);
				const float Edge = MainSpline.bPresent ? WDRegion::EdgeWeight(MainSpline.Polygon, Controller->SplineFalloffCm, P) : 1.0f;
				float Probability = Edge * FMath::Clamp(DensityBase / 0.26f, 0.0f, 1.0f) * Controller->LargeRockChance * Controller->GlobalDensity;
				if (Stream.FRand() > Probability)
				{
					continue;
				}

				// Composition selection (0=Boulder 1=Spire 2=Flat 3=Coast).
				float Weights[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
				WDRock::RockCompositionWeights(Sample.CoastCells, Sample.HeightCm, Sample.SlopeRatio, Weights);
				for (int32 i = 0; i < 4; ++i)
				{
					Weights[i] *= Compositions->Compositions[i].Weight;
					if (bHaveReplace)
					{
						Weights[i] *= ReplaceWeights[i];
					}
				}
				const int32 CompositionId = WDRock::PickWeighted(Weights, 4, Stream);
				const FWDRockComposition& Comp = Compositions->Compositions[CompositionId];

				// Decide whether this landmark may be a Giant (only in a wide, open area with remaining budget).
				bool bGiant = false;
				if (GiantPlaced < GiantBudget)
				{
					bool bHasGiantMain = false;
					for (const FString& M : Comp.MainRocks)
					{
						const FWDRockProfile* MP = Profiles->Find(M);
						if (MP && MP->Class == EWDRockClass::Giant)
						{
							bHasGiantMain = true;
							break;
						}
					}
					if (bHasGiantMain)
					{
						if (Forest)
						{
							FWDInfluenceQuery FQ;
							if (Forest->QueryForest(P, Controller->GiantMinOpenAreaCm, 0, FQ))
							{
								bGiant = (FQ.Nearby.Num() == 0 && !FQ.CanopyCoverage);
							}
							else
							{
								bGiant = true; // forest not yet published: treat as open
							}
						}
						else
						{
							bGiant = true;
						}
					}
				}

				// Pick a main rock of the target class (fall back to any main rock).
				const EWDRockClass TargetClass = bGiant ? EWDRockClass::Giant : EWDRockClass::Large;
				const FWDRockProfile* Profile = nullptr;
				for (int32 Attempt = 0; Attempt < 8 && !Profile; ++Attempt)
				{
					const int32 Pick = Stream.RandRange(0, Comp.MainRocks.Num() - 1);
					Profile = Profiles->Find(Comp.MainRocks[Pick]);
					if (Profile && Profile->Class != TargetClass)
					{
						Profile = nullptr;
					}
				}
				if (!Profile)
				{
					for (int32 Attempt = 0; Attempt < 8 && !Profile; ++Attempt)
					{
						const int32 Pick = Stream.RandRange(0, Comp.MainRocks.Num() - 1);
						Profile = Profiles->Find(Comp.MainRocks[Pick]);
					}
				}
				if (!Profile)
				{
					continue;
				}

				const float ExtraScale = bGiant ? Controller->GiantScaleMultiplier : 1.0f;
				const float Scale = Stream.FRandRange(Profile->ScaleMin, Profile->ScaleMax) * SizeMult * Controller->ScaleMultiplier * ExtraScale;
				const float Radius = Profile->RadiusCm * Scale;
				if (Radius < 60.0f)
				{
					continue;
				}

				// Spacing between landmark rocks.
				const float RequestedSpacing = Controller->LargeRockMinSpacing * Stream.FRandRange(1.0f, 1.0f + Controller->LargeRockSpacingVariation);
				const float MinCenterDist = FMath::Max(RequestedSpacing, Radius * 2.0f);
				bool bTooClose = false;
				for (int32 i = 0; i < AcceptedCenters.Num(); ++i)
				{
					const float D = FVector2D::Distance(P, AcceptedCenters[i]);
					if (D < MinCenterDist + AcceptedRadii[i])
					{
						bTooClose = true;
						break;
					}
				}
				if (bTooClose)
				{
					continue;
				}

				// Forest avoidance: no trunk inside footprint; under canopy is discouraged for landmarks.
				bool bTrunkConflict = false;
				bool bUnderCanopy = false;
				if (Forest)
				{
					FWDInfluenceQuery FQ;
					if (Forest->QueryForest(P, Radius + AvoidTrunk, 0, FQ))
					{
						bUnderCanopy = FQ.CanopyCoverage;
						for (const FWDInfluencePoint& T : FQ.Nearby)
						{
							const FVector2D TP(T.TreeTransform.GetLocation().X, T.TreeTransform.GetLocation().Y);
							if (FVector2D::Distance(P, TP) < T.TreeOccupancy + Radius + AvoidTrunk)
							{
								bTrunkConflict = true;
								break;
							}
						}
					}
				}
				if (bTrunkConflict || bUnderCanopy)
				{
					continue;
				}

				// Support check: footprint should not span an excessive height range.
				const float Spread = WDTerrain::SupportSpread(*Provider, L, Radius);
				if (Spread > 250.0f * Controller->SupportMultiplier)
				{
					continue;
				}

				// Water check: full footprint must stay on dry land.
				if (!Controller->bAllowUnderwater && Ocean && !WDTerrain::IsDryRoot(*Provider, OceanZ, FVector(L.X, L.Y, 0.0f), Radius))
				{
					continue;
				}

				FVector SnapLoc = L;
				SnapLoc.Z = Sample.SurfaceWorldZ() - (FMath::Max(0.0f, Profile->PivotOffsetCm * Scale) + Controller->EmbedDepthCm);

				FPCGPoint Out;
				Out.Transform = FTransform(FRotator(0.0f, Stream.FRandRange(0.0f, 360.0f), 0.0f), SnapLoc, FVector(Scale));
				Out.BoundsMin = FVector(-Radius, -Radius, -Radius);
				Out.BoundsMax = FVector(Radius, Radius, Radius * 2.0f);
				OutPoints.Add(Out);
				OutClusterIds.Add(Index);
				OutCompositionIds.Add(CompositionId);
				OutRadiusX.Add(Radius);
				OutRadiusY.Add(Radius);
				OutRotation.Add(Out.Transform.GetRotation().Rotator().Yaw);
				OutDensity.Add(DensityBase);
				OutClass.Add((int32)Profile->Class);
				OutMesh.Add(Profile->Mesh);
				{
					int32 ProfileIndex = 0;
					for (int32 Pi = 0; Pi < Profiles->RockProfiles.Num(); ++Pi)
					{
						if (Profiles->RockProfiles[Pi].Name == Profile->Name)
						{
							ProfileIndex = Pi;
							break;
						}
					}
					OutMeshIndices.Add(ProfileIndex);
				}
				Controller->RootRecords.Add(
					AWDRockGenerator::RootKey(SnapLoc),
					AWDRockGenerator::FRockRecord{ Index, CompositionId, Radius, FMath::Max(0.0f, Profile->PivotOffsetCm * Scale) + Controller->EmbedDepthCm });

				AcceptedCenters.Add(P);
				AcceptedRadii.Add(Radius);
				if (bGiant)
				{
					++GiantPlaced;
				}
			}
			break; // single input
		}

		// Write output.
		UPCGBasePointData* NewBase = FPCGContext::NewPointData_AnyThread(Context);
		UPCGPointData* OutData = Cast<UPCGPointData>(NewBase);
		if (!OutData)
		{
			OutData = NewObject<UPCGPointData>(Context->ExecutionSource.GetObject());
		}
		// Initialize fresh metadata (no parent inheritance) so entry keys stay stable across nodes.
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
		Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusX"))), 0.0f);
		Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusY"))), 0.0f);
		Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Rotation"))), 0.0f);
		Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RockDensity"))), 0.0f);
		Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("RockClass"))), 0);
		Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("MeshIndex"))), 0);

		// FindOrCreateAttribute can reallocate the metadata attribute array; re-fetch pointers before writing.
		auto* AttrMesh = Meta->GetMutableTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))));
		auto* AttrComp = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))));
		auto* AttrCluster = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))));
		auto* AttrRX = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusX"))));
		auto* AttrRY = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusY"))));
		auto* AttrRot = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Rotation"))));
		auto* AttrDen = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RockDensity"))));
		auto* AttrClass = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("RockClass"))));
		auto* AttrMeshIndex = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("MeshIndex"))));

		TArray<int64> EntryKeys;
		EntryKeys.Reserve(OutPoints.Num());
		for (int32 i = 0; i < OutPoints.Num(); ++i)
		{
			const int64 Key = Meta->AddEntry();
			OutPoints[i].MetadataEntry = Key;
			EntryKeys.Add(Key);
		}

		// AddEntry can reallocate attribute storage; re-fetch once and write.
		AttrMesh = Meta->GetMutableTypedAttribute<FSoftObjectPath>(FPCGAttributeIdentifier(FName(TEXT("MeshPath"))));
		AttrComp = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))));
		AttrCluster = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))));
		AttrRX = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusX"))));
		AttrRY = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusY"))));
		AttrRot = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Rotation"))));
		AttrDen = Meta->GetMutableTypedAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RockDensity"))));
		AttrClass = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("RockClass"))));
		AttrMeshIndex = Meta->GetMutableTypedAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("MeshIndex"))));

		for (int32 i = 0; i < OutPoints.Num(); ++i)
		{
			const int64 Key = EntryKeys[i];
			AttrMesh->SetValue(Key, OutMesh[i]);
			AttrComp->SetValue(Key, OutCompositionIds[i]);
			AttrCluster->SetValue(Key, OutClusterIds[i]);
			AttrRX->SetValue(Key, OutRadiusX[i]);
			AttrRY->SetValue(Key, OutRadiusY[i]);
			AttrRot->SetValue(Key, OutRotation[i]);
			AttrDen->SetValue(Key, OutDensity[i]);
			AttrClass->SetValue(Key, OutClass[i]);
			AttrMeshIndex->SetValue(Key, OutMeshIndices[i]);
		}
		OutData->SetPoints(OutPoints);

		for (const FPCGTaggedData& Input : Inputs)
		{
			FPCGTaggedData& Out = Context->OutputData.TaggedData.Emplace_GetRef(Input);
			Out.Pin = FName(TEXT("Out"));
			Out.Data = OutData;
			break;
		}

		UE_LOG(LogTemp, Warning, TEXT("WD-RockLarge: input=%d large=%d"), TotalInput, OutPoints.Num());
		return true;
	}
};

FPCGElementPtr UPCGWDRockLargeSettings::CreateElement() const
{
	return MakeShared<FPCGWDRockLargeElement>();
}

#undef LOCTEXT_NAMESPACE
