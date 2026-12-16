// Copyright VoxelIsles. All Rights Reserved.

#include "PCGTerrainPlacement.h"

#include "../Terrain/IslandTerrainData.h"

#include "PCGContext.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGPointData.h"
#include "Helpers/PCGHelpers.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGTerrainPlacement)

#define LOCTEXT_NAMESPACE "PCGTerrainPlacementElement"

namespace PCGTerrainPlacementConstants
{
	const FName HeightAttributeName = TEXT("Height");
	const FName SurfaceWorldZAttributeName = TEXT("SurfaceWorldZ");
	const FName SlopeAttributeName = TEXT("Slope");
	const FName DistanceToCoastAttributeName = TEXT("DistanceToCoast");
	const FName TerrainVersionAttributeName = TEXT("TerrainVersion");
	const FName PlacementValidAttributeName = TEXT("PlacementValid");
	const FName RejectReasonAttributeName = TEXT("RejectReason");
	const FName TerrainValidAttributeName = TEXT("TerrainValid");
	const FName IsLandAttributeName = TEXT("IsLand");
}

UPCGTerrainPlacementSettings::UPCGTerrainPlacementSettings()
{
}

TArray<FPCGPinProperties> UPCGTerrainPlacementSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(FName(TEXT("In")), FPCGDataTypeIdentifier{ EPCGDataType::Point });
	return PinProperties;
}

TArray<FPCGPinProperties> UPCGTerrainPlacementSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(FName(TEXT("Out")), FPCGDataTypeIdentifier{ EPCGDataType::Point });
	return PinProperties;
}

FPCGElementPtr UPCGTerrainPlacementSettings::CreateElement() const
{
	return MakeShared<FPCGTerrainPlacementElement>();
}

bool FPCGTerrainPlacementElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);

	const UPCGTerrainPlacementSettings* Settings = Context->GetInputSettings<UPCGTerrainPlacementSettings>();
	check(Settings);

	const TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(FName(TEXT("In")));
	if (Inputs.IsEmpty())
	{
		return true;
	}

	if (!Context->ExecutionSource.IsValid())
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("NoExecutionSource", "TerrainPlacement requires a valid execution source (PCG volume)."));
		return true;
	}
	const UPCGComponent* SourceComponent = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
	if (!SourceComponent)
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("NoComponent", "TerrainPlacement could not resolve the owning PCG component."));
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

	const auto Provider = FIslandTerrainRegistry::Get().Find(TargetComponent);
	const bool bHasTerrain = Provider && Provider->IsValid();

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
		FPCGInitializeFromDataParams InitializeParams(SourcePointData);
		InitializeParams.bInheritSpatialData = false;
		OutputData->InitializeFromDataWithParams(InitializeParams);
		OutputData->SetNumPoints(0, /*bInitializeValues=*/false);

		struct FValidPoint
		{
			int32 SourceIndex = 0;
			double SurfaceZ = 0.0;
			float HeightCm = 0.0f;
			float Slope = 0.0f;
			float Coast = 0.0f;
			int64 Version = 0;
		};
		TArray<FValidPoint> ValidPoints;
		ValidPoints.Reserve(NumPoints);

		const TConstPCGValueRange<FTransform> InTransformRange = SourcePointData->GetConstTransformValueRange();
		for (int32 I = 0; I < NumPoints; ++I)
		{
			const FVector Location = InTransformRange[I].GetLocation();
			if (!bHasTerrain || !Provider->IsInsideGrid(Location))
			{
				continue;
			}
			const FIntPoint Grid = Provider->WorldToGrid(Location);
			const float HeightCm = Provider->GetHeightAtLocation(Location);
			const float Slope = Provider->GetSlopeAtLocation(Location);
			if (!Provider->IsLand(Grid.X, Grid.Y))
			{
				continue;
			}
			if (HeightCm < Settings->MinHeightCm || Slope > Settings->MaxSlopeRatio)
			{
				continue;
			}
			FValidPoint& ValidPoint = ValidPoints.AddDefaulted_GetRef();
			ValidPoint.SourceIndex = I;
			ValidPoint.SurfaceZ = static_cast<double>(Provider->GetSeaLevelWorldZ()) + static_cast<double>(HeightCm);
			ValidPoint.HeightCm = HeightCm;
			ValidPoint.Slope = Slope;
			ValidPoint.Coast = Provider->GetDistanceToCoast(Grid.X, Grid.Y);
			ValidPoint.Version = Provider->GetVersion();
		}

		const int32 NumValid = ValidPoints.Num();
		OutputData->SetNumPoints(NumValid, /*bInitializeValues=*/false);
		OutputData->AllocateProperties(SourcePointData->GetAllocatedProperties());
		OutputData->CopyUnallocatedPropertiesFrom(SourcePointData);

		UPCGMetadata* OutputMetadata = OutputData->MutableMetadata();
		check(OutputMetadata);

		auto* HeightAttr = OutputMetadata->FindOrCreateAttribute<float>(PCGTerrainPlacementConstants::HeightAttributeName, 0.0f, true, true);
		auto* SurfaceZAttr = OutputMetadata->FindOrCreateAttribute<double>(PCGTerrainPlacementConstants::SurfaceWorldZAttributeName, 0.0, true, true);
		auto* SlopeAttr = OutputMetadata->FindOrCreateAttribute<float>(PCGTerrainPlacementConstants::SlopeAttributeName, 0.0f, true, true);
		auto* CoastAttr = OutputMetadata->FindOrCreateAttribute<float>(PCGTerrainPlacementConstants::DistanceToCoastAttributeName, 0.0f, true, true);
		auto* VersionAttr = OutputMetadata->FindOrCreateAttribute<int64>(PCGTerrainPlacementConstants::TerrainVersionAttributeName, 0, false, true);
		auto* ValidAttr = OutputMetadata->FindOrCreateAttribute<bool>(PCGTerrainPlacementConstants::PlacementValidAttributeName, true, false, true);
		auto* ReasonAttr = OutputMetadata->FindOrCreateAttribute<int32>(PCGTerrainPlacementConstants::RejectReasonAttributeName, 0, false, true);
		auto* TerrainValidAttr = OutputMetadata->FindOrCreateAttribute<bool>(PCGTerrainPlacementConstants::TerrainValidAttributeName, true, false, true);
		auto* LandAttr = OutputMetadata->FindOrCreateAttribute<bool>(PCGTerrainPlacementConstants::IsLandAttributeName, true, false, true);
		if (!HeightAttr || !SurfaceZAttr || !SlopeAttr || !CoastAttr || !VersionAttr || !ValidAttr || !ReasonAttr || !TerrainValidAttr || !LandAttr)
		{
			PCGE_LOG(Error, GraphAndLog, LOCTEXT("AttributeCreationFailed", "TerrainPlacement: failed to create one or more attributes."));
			continue;
		}

		if (NumValid > 0)
		{
			FPCGPointValueRanges OutRanges(OutputData, /*bAllocate=*/false);
			const FConstPCGPointValueRanges InRanges(SourcePointData);
			for (int32 WriteIndex = 0; WriteIndex < NumValid; ++WriteIndex)
			{
				const FValidPoint& ValidPoint = ValidPoints[WriteIndex];
				OutRanges.SetFromValueRanges(WriteIndex, InRanges, ValidPoint.SourceIndex);

				if (Settings->bSnapZ)
				{
					FTransform OutTransform = OutRanges.TransformRange[WriteIndex];
					FVector OutLocation = OutTransform.GetLocation();
					OutLocation.Z = ValidPoint.SurfaceZ + Settings->ZOffsetCm;
					OutTransform.SetLocation(OutLocation);
					OutRanges.TransformRange[WriteIndex] = OutTransform;
				}

				const int64 EntryKey = OutRanges.MetadataEntryRange[WriteIndex];
				HeightAttr->SetValue(EntryKey, ValidPoint.HeightCm);
				SurfaceZAttr->SetValue(EntryKey, ValidPoint.SurfaceZ);
				SlopeAttr->SetValue(EntryKey, ValidPoint.Slope);
				CoastAttr->SetValue(EntryKey, ValidPoint.Coast);
				VersionAttr->SetValue(EntryKey, ValidPoint.Version);
				ValidAttr->SetValue(EntryKey, true);
				ReasonAttr->SetValue(EntryKey, 0);
				TerrainValidAttr->SetValue(EntryKey, true);
				LandAttr->SetValue(EntryKey, true);
			}
		}

		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef(Input);
		Output.Pin = FName(TEXT("Out"));
		Output.Data = OutputData;
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
