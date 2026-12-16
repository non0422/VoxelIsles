#include "PCGWDForestClusters.h"

#include "PCGContext.h"
#include "WDForestGeneratorActor.h"
#include "WDForestConfig.h"
#include "Common/WDCluster.h"
#include "Common/WDRegion.h"
#include "Common/WDPlacement.h"
#include "Common/WDSpatial.h"
#include "Common/WDTerrain.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Data/PCGPointData.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Engine/World.h"
#include "../Terrain/IslandTerrainData.h"

#define LOCTEXT_NAMESPACE "WD005ForestClusters"


#if WITH_EDITOR
FName UPCGWDForestClustersSettings::GetDefaultNodeName() const { return FName(TEXT("ForestClusters")); }
FText UPCGWDForestClustersSettings::GetDefaultNodeTitle() const { return LOCTEXT("NodeTitle", "Forest Clusters"); }
FText UPCGWDForestClustersSettings::GetNodeTooltipText() const { return LOCTEXT("NodeTooltip", "Turns terrain-valid candidate points into elliptical forest cluster areas."); }
#endif

TArray<FPCGPinProperties> UPCGWDForestClustersSettings::InputPinProperties() const
{
    TArray<FPCGPinProperties> Pins;
    Pins.Emplace(FName(TEXT("In")), EPCGDataType::Point);
    return Pins;
}

TArray<FPCGPinProperties> UPCGWDForestClustersSettings::OutputPinProperties() const
{
    TArray<FPCGPinProperties> Pins;
    Pins.Emplace(FName(TEXT("Out")), EPCGDataType::Point);
    return Pins;
}

FPCGElementPtr UPCGWDForestClustersSettings::CreateElement() const
{
    return MakeShared<FPCGWDForestClustersElement>();
}

namespace
{
    static void ApplyArtAt(const TArray<FWDArtRegionInfo>& Regions, const FVector2D& P,
        float& DensityMult, float& SizeMult, bool& bHaveReplace, float* ReplaceWeights, int32& ReplacePriority)
    {
        bHaveReplace = false; ReplacePriority = MIN_int32;
        for (const FWDArtRegionInfo& R : Regions)
        {
            if (R.Mode == EWDForestArtMode::Exclude || !WDForest::PointInPolygon(R.Polygon, P)) continue;
            const float W = WDForest::ArtRegionWeight(R, P);
            if (W <= 0.0f) continue;
            if (R.Mode == EWDForestArtMode::Add || R.Mode == EWDForestArtMode::Reduce)
            {
                DensityMult *= FMath::Lerp(1.0f, R.DensityMultiplier, W);
                SizeMult *= FMath::Lerp(1.0f, R.ClusterSizeMultiplier, W);
            }
            else if (R.Mode == EWDForestArtMode::Replace && R.bOverrideComposition && R.Priority >= ReplacePriority)
            {
                bHaveReplace = true; ReplacePriority = R.Priority;
                for (int32 i = 0; i < 4; ++i) ReplaceWeights[i] = R.CompositionWeights[i];
            }
        }
    }
}

bool FPCGWDForestClustersElement::ExecuteInternal(FPCGContext* Context) const
{
    const UPCGWDForestClustersSettings* Settings = Context->GetInputSettings<UPCGWDForestClustersSettings>();
    check(Settings);

    UPCGComponent* ExecComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
    UWorld* World = ExecComponent ? ExecComponent->GetWorld() : nullptr;
	const AWDForestGenerator* Controller = ExecComponent ? Cast<AWDForestGenerator>(ExecComponent->GetOwner()) : nullptr;
	if (!Controller) Controller = GetDefault<AWDForestGenerator>();
	const auto* Pack = Controller->CompositionAsset.LoadSynchronous();
	if (!Pack || Pack->Compositions.Num() != 4) return true;
	const auto Provider = WDTerrain::Resolve(World, Controller->TerrainVolumeActorName, ExecComponent);
    if (!Provider.IsValid())
    {
        PCGE_LOG(Error, GraphAndLog, LOCTEXT("NoProvider", "Forest Clusters: terrain provider not found."));
        return true;
    }

    FWDMainSplineInfo MainSpline;
    WDForest::BuildMainSpline(World, MainSpline);
    if (Controller->GenerationMode == EWDGenerationMode::WholeIsland) MainSpline = {};
    if (Controller->GenerationMode == EWDGenerationMode::MainSpline && !MainSpline.bPresent) return true;
    if (MainSpline.bPresent && !MainSpline.bValid)
    {
        PCGE_LOG(Error, GraphAndLog, FText::Format(LOCTEXT("BadSpline", "Forest Clusters: main spline invalid: {0}"), FText::FromString(MainSpline.Error)));
        return true;
    }

    TArray<FWDArtRegionInfo> ArtRegions;
    WDForest::BuildArtRegions(World, ArtRegions);

    TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(FName(TEXT("In")));
    if (Inputs.Num() == 0) return true;

    TArray<FVector2D> AcceptedCenters;
    TArray<float> AcceptedRadii;
    TArray<FPCGPoint> OutPoints;
    TArray<int32> OutClusterIds;
    TArray<int32> OutCompositionIds;
    TArray<float> OutRadiusX;
    TArray<float> OutRadiusY;
    TArray<float> OutRotation;
    TArray<float> OutDensity;
    TArray<float> OutFalloff;
    TArray<int32> OutSeeds;

    const int32 MaxClusters = FMath::Max(0, FMath::Min(Controller->MaxClusterCount, Controller->ClusterCount));
    if (!Controller->bEnableClusters)
    {
        PCGE_LOG(Warning, GraphAndLog, FText::FromString(TEXT("ForestClusters: disabled by parameter.")));
        return true;
    }
    int32 TotalInput = 0;
    for (const FPCGTaggedData& Input : Inputs)
    {
        const UPCGPointData* InData = Cast<UPCGPointData>(Input.Data);
        if (!InData) continue;
        TArray<FPCGPoint> Points = InData->GetPoints();
        Points.Sort([](const FPCGPoint& A, const FPCGPoint& B)
        {
            const FVector L = A.Transform.GetLocation(), R = B.Transform.GetLocation();
            return L.Y == R.Y ? L.X < R.X : L.Y < R.Y;
        });
        TotalInput += Points.Num();
        for (int32 Index = 0; Index < Points.Num() && OutPoints.Num() < MaxClusters; ++Index)
        {
            const FVector Loc = Points[Index].Transform.GetLocation();
            const FVector2D P(Loc.X, Loc.Y);

            if (MainSpline.bPresent && !WDForest::PointInPolygon(MainSpline.Polygon, P)) continue;
            // Reserve the same centers across local edits. Exclusion applies to final roots.

            if (!Provider->IsInsideGrid(Loc)) continue;
            const float H = Provider->GetHeightAtLocation(Loc);
            if (H < Controller->MinHeightCm || H > Controller->MaxHeightCm) continue;
            const float Slope = WDForest::MacroSlope(*Provider, Loc, 300.0f);
            if (Slope > Controller->MaxSlopeRatio) continue;
            const FIntPoint Grid = Provider->WorldToGrid(Loc);
            const float CoastM = Provider->GetDistanceToCoast(Grid.X, Grid.Y) * Provider->GetBlockSizeCm() * 0.01f;

            const float Noise = 0.5f + 0.5f * FMath::Sin(P.X * 0.00023f + 1.1f) * FMath::Cos(P.Y * 0.00019f - 0.4f);
            const float DensityBase = WDForest::ClusterDensity(CoastM, H, Noise);
            float DensityMult = 1.0f, SizeMult = 1.0f, ReplaceW[4] = { 0,0,0,0 };
            bool bReplace = false; int32 ReplacePriority = MIN_int32;
            ApplyArtAt(ArtRegions, P, DensityMult, SizeMult, bReplace, ReplaceW, ReplacePriority);

            FRandomStream Stream(Controller->ForestSeed + Index * 7919 + Grid.X * 31 + Grid.Y * 17);
            const float Edge = MainSpline.bPresent ? WDRegion::EdgeWeight(MainSpline.Polygon, Controller->SplineFalloff, P) : 1.f;
            const float Probability = Edge * FMath::Clamp(DensityBase / 0.26f, 0.0f, 1.0f) * Settings->ClusterChance * Controller->GlobalDensity;
            if (Stream.FRand() > Probability) continue;

            float W[4];
            if (bReplace)
            {
                for (int32 i = 0; i < 4; ++i) W[i] = ReplaceW[i];
            }
            else
            {
                WDForest::CompositionWeights(CoastM, H, Slope, W);
                for (int32 i=0; i<4; ++i) W[i] *= FMath::Max(0., Controller->CompositionWeights[i]);
            }
			for (const auto& Item : Pack->Compositions) W[int32(Item.Composition)] *= FMath::Max(0.f, Item.Weight);
			const int32 Comp = WDForest::PickWeighted(W, 4, Stream);
            if (Comp < 0) continue;

            float Radius = Stream.FRandRange(Controller->ClusterRadiusMin, Controller->ClusterRadiusMax) * SizeMult * Controller->ClusterSizeMultiplier * Pack->Compositions[Comp].ClusterSizeMultiplier;
            Radius = FMath::Clamp(Radius, 300.0f, 3000.0f);
            const float AxisRatio = Stream.FRandRange(Settings->AxisRatioMin, 1.0f);
            const float RX = Radius;
            const float RY = Radius * AxisRatio;
            const float Yaw = Stream.FRandRange(0.0f, 360.0f);

            // spacing between cluster centers: explicit artist control plus radius-based overlap guard
            bool bTooClose = false;
            const float Variation = Stream.FRandRange(1.0f, 1.0f + Controller->ClusterSpacingVariation);
            const float RequestedSpacing = FMath::Max(0.0f, Controller->ClusterMinSpacing) * Variation;
            const float MinCenterDist = FMath::Max(RequestedSpacing, Radius * Settings->CenterSpacingFactor);
            for (int32 k = 0; k < AcceptedCenters.Num(); ++k)
            {
                if (FVector2D::Distance(P, AcceptedCenters[k]) < MinCenterDist + AcceptedRadii[k] * Settings->CenterSpacingFactor)
                {
                    bTooClose = true; break;
                }
            }
            if (bTooClose) continue;

            // validate whole footprint: center + 12 perimeter samples
            const float Rad = FMath::DegreesToRadians(Yaw);
            const float CosR = FMath::Cos(Rad), SinR = FMath::Sin(Rad);
            int32 Valid = 0; const int32 Samples = 12;
            bool bFootprintOK = true;
            for (int32 s = 0; s < Samples; ++s)
            {
                const float A = 2.0f * PI * s / Samples;
                const float LX = RX * FMath::Cos(A), LY = RY * FMath::Sin(A);
                const FVector2D Q(P.X + LX * CosR - LY * SinR, P.Y + LX * SinR + LY * CosR);
                if (MainSpline.bPresent && !WDForest::PointInPolygon(MainSpline.Polygon, Q)) { bFootprintOK = false; break; }
                const FVector Q3(Q.X, Q.Y, Loc.Z);
                if (!Provider->IsInsideGrid(Q3)) { bFootprintOK = false; break; }
                const float QH = Provider->GetHeightAtLocation(Q3);
                const float QS = WDForest::MacroSlope(*Provider, Q3, 300.0f);
                if (QH < 80.0f || QS > 0.55f) { bFootprintOK = false; break; }
                ++Valid;
            }
            if (!bFootprintOK || Valid < Settings->MinValidPerimeter) continue;

            const float CenterZ = Provider->GetSeaLevelWorldZ() + H;
            FPCGPoint NewPoint;
            NewPoint.Transform = FTransform(FRotator(0.0f, Yaw, 0.0f), FVector(P.X, P.Y, CenterZ), FVector(1.0f));
            NewPoint.Density = 1.0f;
            NewPoint.Seed = Stream.GetCurrentSeed();
            NewPoint.BoundsMin = FVector(-RX, -RY, -200.0f);
            NewPoint.BoundsMax = FVector(RX, RY, 400.0f);
            NewPoint.Steepness = 0.0f;
            OutPoints.Add(NewPoint);
            AcceptedCenters.Add(P);
            AcceptedRadii.Add(Radius);
			OutClusterIds.Add(Index);
            OutCompositionIds.Add(Comp);
            OutRadiusX.Add(RX);
            OutRadiusY.Add(RY);
            OutRotation.Add(Yaw);
            OutDensity.Add(DensityBase * DensityMult);
            OutFalloff.Add(Radius * Settings->EdgeFalloffRatio);
            OutSeeds.Add(Stream.GetCurrentSeed());
        }
    }

    UE_LOG(LogTemp, Warning, TEXT("WD005 ForestClusters: input=%d clusters=%d terrainVersion=%lld"),
        TotalInput, OutPoints.Num(), (long long)Provider->GetVersion());
    if (OutPoints.Num() == 0)
    {
        PCGE_LOG(Warning, GraphAndLog, LOCTEXT("NoClusters", "Forest Clusters: no valid cluster areas."));
        return true;
    }

    UPCGBasePointData* NewBase = FPCGContext::NewPointData_AnyThread(Context);
    UPCGPointData* OutData = Cast<UPCGPointData>(NewBase);
    if (!OutData)
    {
        OutData = NewObject<UPCGPointData>(Context->ExecutionSource.GetObject());
    }
    PCGE_LOG(Warning, GraphAndLog, FText::FromString(FString::Printf(
        TEXT("ForestClusters: newbase=%s outdata=%s"), NewBase ? *NewBase->GetClass()->GetName() : TEXT("null"),
        OutData ? TEXT("ok") : TEXT("null"))));
    if (!OutData) return true;
    UPCGMetadata* Meta = OutData->MutableMetadata();
    check(Meta);
    auto* AttrCluster = Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterID"))), 0);
    auto* AttrComp = Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("CompositionID"))), 0);
    auto* AttrRX = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusX"))), 600.0f);
    auto* AttrRY = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("RadiusY"))), 600.0f);
    auto* AttrRot = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("Rotation"))), 0.0f);
    auto* AttrDensity = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("ClusterDensity"))), 0.05f);
    auto* AttrFalloff = Meta->FindOrCreateAttribute<float>(FPCGAttributeIdentifier(FName(TEXT("EdgeFalloff"))), 400.0f);
    auto* AttrSeed = Meta->FindOrCreateAttribute<int32>(FPCGAttributeIdentifier(FName(TEXT("ClusterSeed"))), 0);
    for (int32 i = 0; i < OutPoints.Num(); ++i)
    {
        const int64 Key = Meta->AddEntry();
        OutPoints[i].MetadataEntry = Key;
        AttrCluster->SetValue(Key, OutClusterIds[i]);
        AttrComp->SetValue(Key, OutCompositionIds[i]);
        AttrRX->SetValue(Key, OutRadiusX[i]);
        AttrRY->SetValue(Key, OutRadiusY[i]);
        AttrRot->SetValue(Key, OutRotation[i]);
        AttrDensity->SetValue(Key, OutDensity[i]);
        AttrFalloff->SetValue(Key, OutFalloff[i]);
        AttrSeed->SetValue(Key, OutSeeds[i]);
    }
    OutData->SetPoints(OutPoints);
    PCGE_LOG(Warning, GraphAndLog, FText::FromString(FString::Printf(
        TEXT("ForestClusters: wrote %d points (%d)"), OutData->GetNumPoints(), OutData->GetPoints().Num())));

    for (const FPCGTaggedData& Input : Inputs)
    {
        FPCGTaggedData& Out = Context->OutputData.TaggedData.Emplace_GetRef(Input);
        Out.Pin = FName(TEXT("Out"));
        Out.Data = OutData;
        break;
    }
    return true;
}

#undef LOCTEXT_NAMESPACE
