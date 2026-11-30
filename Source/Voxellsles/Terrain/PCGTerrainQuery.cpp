// Copyright VoxelIsles. All Rights Reserved.

#include "PCGTerrainQuery.h"

#include "IslandHeightfield.h"
#include "IslandTerrainData.h"

#include "PCGContext.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Data/PCGBasePointData.h"
#include "Helpers/PCGHelpers.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Ocean/IslandOceanActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGTerrainQuery)

#define LOCTEXT_NAMESPACE "PCGTerrainQueryElement"

DEFINE_LOG_CATEGORY_STATIC(LogTerrainQuery, Log, All);

namespace PCGTerrainQueryConstants
{
	const FName HeightAttributeName = TEXT("Height");
	const FName SlopeAttributeName = TEXT("Slope");
	const FName NormalAttributeName = TEXT("Normal");
	const FName TerrainTypeAttributeName = TEXT("TerrainType");
	const FName DistanceToCoastAttributeName = TEXT("DistanceToCoast");
	const FName IsLandAttributeName = TEXT("IsLand");
}

UPCGTerrainQuerySettings::UPCGTerrainQuerySettings()
{
}

TArray<FPCGPinProperties> UPCGTerrainQuerySettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(FName(TEXT("In")), FPCGDataTypeIdentifier{ EPCGDataType::Point });
	return PinProperties;
}

TArray<FPCGPinProperties> UPCGTerrainQuerySettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(FName(TEXT("Out")), FPCGDataTypeIdentifier{ EPCGDataType::Point });
	return PinProperties;
}

FPCGElementPtr UPCGTerrainQuerySettings::CreateElement() const
{
	return MakeShared<FPCGTerrainQueryElement>();
}

bool FPCGTerrainQueryElement::IsCacheable(const UPCGSettings* InSettings) const
{
	// Never cache: the terrain depends on the live PCG volume bounds and the current
	// settings, which are not fully captured by the cache key (the volume can move or
	// change size between generations).
	return false;
}

bool FPCGTerrainQueryElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGTerrainQueryElement::Execute);
	check(Context);

	const UPCGTerrainQuerySettings* Settings = Context->GetInputSettings<UPCGTerrainQuerySettings>();
	check(Settings);

	const TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(FName(TEXT("In")));
	if (Inputs.IsEmpty())
	{
		return true;
	}

	// The terrain frame (world origin, grid size) derives from the owning PCG volume
	// bounds, exactly like the C5IslandGenerator node.
	if (!Context->ExecutionSource.IsValid())
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("NoExecutionSource", "TerrainQuery requires a valid execution source (PCG volume)."));
		return true;
	}

	const UPCGComponent* SourceComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
	if (!SourceComponent)
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("NoComponent", "TerrainQuery could not resolve the owning PCG component."));
		return true;
	}

	if (Settings->TargetVolumeName != NAME_None)
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("NamedTarget", "Clear legacy TargetVolumeName and specify a terrain component or volume reference."));
		return true;
	}
	const UPCGComponent* TargetComponent = SourceComponent;
	if (!Settings->TerrainSourceVolume.IsNull())
	{
		if (!Settings->TerrainSourceComponent.IsNull())
		{
			PCGE_LOG(Error, GraphAndLog, LOCTEXT("AmbiguousTerrain", "Specify one terrain component or volume, not both."));
			return true;
		}
		const APCGVolume* Volume = Settings->TerrainSourceVolume.Get();
		TargetComponent = Volume ? Volume->PCGComponent.Get() : nullptr;
	}
	else if (!Settings->TerrainSourceComponent.IsNull())
	{
		TargetComponent = Settings->TerrainSourceComponent.Get();
	}
	if (!IsValid(TargetComponent) || !SourceComponent->GetWorld() || TargetComponent->GetWorld() != SourceComponent->GetWorld())
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("WrongWorld", "Terrain source must resolve to a live component in the executing world."));
		return true;
	}

	// Read the shared heightfield from the registry. We never re-run GenerateC5 here:
	// the C5IslandGenerator publishes the canonical data for each PCG component.
	const auto Provider = FIslandTerrainRegistry::Get().Find(TargetComponent);
	const bool bHasTerrain = Provider && Provider->IsValid();
	double WaterLevel = 0;
	const AIslandOceanActor* Ocean = Settings->OceanSource.Get();
	const bool bHasWater = Ocean && Ocean->GetWorld() == SourceComponent->GetWorld()
		&& Ocean->GetTerrainSourceComponent() == TargetComponent && Ocean->GetWaterLevelWorldZ(WaterLevel);
	if (!Settings->OceanSource.IsNull() && !bHasWater)
	{
		PCGE_LOG(Warning, GraphAndLog, LOCTEXT("InvalidOcean", "Ocean reference is unresolved, has no water level, or is bound to a different terrain/world."));
	}

	for (const FPCGTaggedData& Input : Inputs)
	{
		const UPCGBasePointData* SourcePointData = Cast<UPCGBasePointData>(Input.Data.Get());
		if (!SourcePointData)
		{
			continue;
		}

		const int32 NumPoints = SourcePointData->GetNumPoints();
		if (NumPoints <= 0)
		{
			continue;
		}

		UPCGBasePointData* OutputData = FPCGContext::NewPointData_AnyThread(Context);
		check(OutputData);
		OutputData->SetNumPoints(NumPoints, /*bInitializeValues=*/false);

		UPCGMetadata* OutputMetadata = OutputData->MutableMetadata();
		check(OutputMetadata);

		FPCGMetadataAttribute<float>* HeightAttr = OutputMetadata->FindOrCreateAttribute<float>(PCGTerrainQueryConstants::HeightAttributeName, 0.0f, true, true);
		FPCGMetadataAttribute<float>* SlopeAttr = OutputMetadata->FindOrCreateAttribute<float>(PCGTerrainQueryConstants::SlopeAttributeName, 0.0f, true, true);
		FPCGMetadataAttribute<FVector>* NormalAttr = OutputMetadata->FindOrCreateAttribute<FVector>(PCGTerrainQueryConstants::NormalAttributeName, FVector::UpVector, true, true);
		FPCGMetadataAttribute<int32>* TypeAttr = OutputMetadata->FindOrCreateAttribute<int32>(PCGTerrainQueryConstants::TerrainTypeAttributeName, 0, false, true);
		FPCGMetadataAttribute<float>* CoastAttr = OutputMetadata->FindOrCreateAttribute<float>(PCGTerrainQueryConstants::DistanceToCoastAttributeName, 0.0f, true, true);
		FPCGMetadataAttribute<bool>* LandAttr = OutputMetadata->FindOrCreateAttribute<bool>(PCGTerrainQueryConstants::IsLandAttributeName, false, false, true);

		auto* Version = OutputMetadata->FindOrCreateAttribute<int64>(TEXT("TerrainVersion"), 0, false, true);
		auto* TerrainValid = OutputMetadata->FindOrCreateAttribute<bool>(TEXT("TerrainValid"), false, false, true);
		auto* WaterValid = OutputMetadata->FindOrCreateAttribute<bool>(TEXT("WaterValid"), false, false, true);
		auto* Level = OutputMetadata->FindOrCreateAttribute<double>(TEXT("WaterLevelWorldZ"), 0, false, true);
		auto* Depth = OutputMetadata->FindOrCreateAttribute<double>(TEXT("WaterDepth"), 0, false, true);
		auto* PointSubmerged = OutputMetadata->FindOrCreateAttribute<bool>(TEXT("IsPointSubmerged"), false, false, true);
		auto* SurfaceSubmerged = OutputMetadata->FindOrCreateAttribute<bool>(TEXT("IsTerrainSurfaceSubmerged"), false, false, true);
		if (!HeightAttr || !SlopeAttr || !NormalAttr || !TypeAttr || !CoastAttr || !LandAttr ||
			!Version || !TerrainValid || !WaterValid || !Level || !Depth || !PointSubmerged || !SurfaceSubmerged)
		{
			PCGE_LOG(Error, GraphAndLog, LOCTEXT("AttributeCreationFailed", "TerrainQuery: failed to create one or more terrain attributes."));
			continue;
		}

		// Copy all native point properties (Transform, Density, Color, Steepness, Bounds,
		// Seed). This also allocates the properties (including MetadataEntry) on the output.
		SourcePointData->CopyPointsTo(OutputData, 0, 0, NumPoints);

		TPCGValueRange<int64> MetadataEntryRange = OutputData->GetMetadataEntryValueRange(/*bAllocate=*/true);
		TConstPCGValueRange<FTransform> TransformRange = SourcePointData->GetConstTransformValueRange();

		for (int32 I = 0; I < NumPoints; ++I)
		{
			const FVector Location = TransformRange[I].GetLocation();
			const PCGMetadataEntryKey EntryKey = OutputMetadata->AddEntry();
			MetadataEntryRange[I] = EntryKey;

			Version->SetValue(EntryKey, bHasTerrain ? Provider->GetVersion() : 0);
			if (!bHasTerrain || !Provider->IsInsideGrid(Location))
			{
				continue;
			}
			TerrainValid->SetValue(EntryKey, true);
			const FIntPoint Grid = Provider->WorldToGrid(Location);
			const float Height = Provider->GetHeightAtLocation(Location);
			if (bHasWater)
			{
				const double SurfaceZ = Provider->GridToWorld(Grid, Height).Z;
				WaterValid->SetValue(EntryKey, true);
				Level->SetValue(EntryKey, WaterLevel);
				Depth->SetValue(EntryKey, FMath::Max(0.0, WaterLevel - SurfaceZ));
				PointSubmerged->SetValue(EntryKey, Location.Z < WaterLevel);
				SurfaceSubmerged->SetValue(EntryKey, SurfaceZ < WaterLevel);
			}
			HeightAttr->SetValue(EntryKey, Height);
			SlopeAttr->SetValue(EntryKey, Provider->GetSlopeAtLocation(Location));
			NormalAttr->SetValue(EntryKey, Provider->GetNormalAtLocation(Location));
			TypeAttr->SetValue(EntryKey, static_cast<int32>(Provider->GetTerrainType(Grid.X, Grid.Y)));
			CoastAttr->SetValue(EntryKey, Provider->GetDistanceToCoast(Grid.X, Grid.Y));
			LandAttr->SetValue(EntryKey, Provider->IsLand(Grid.X, Grid.Y));
		}

		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef(Input);
		Output.Pin = FName(TEXT("Out"));
		Output.Data = OutputData;
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
