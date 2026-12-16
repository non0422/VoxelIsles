// Copyright VoxelIsles. All Rights Reserved.

#include "PCGIslandGenerator.h"

#include "IslandHeightfield.h"
#include "IslandChunkMesh.h"
#include "IslandTerrainData.h"

#include "PCGContext.h"
#include "PCGComponent.h"
#include "Data/PCGPointData.h"
#include "Helpers/PCGHelpers.h"
#include "Materials/MaterialInterface.h"
#include "HAL/PlatformMemory.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGIslandGenerator)

#define LOCTEXT_NAMESPACE "PCGIslandGeneratorElement"

DEFINE_LOG_CATEGORY_STATIC(LogIslandGenerator, Log, All);

UPCGIslandGeneratorSettings::UPCGIslandGeneratorSettings()
{
	GrassDirtMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/VoxelIsles/Materials/MI_Block_GrassDirt.MI_Block_GrassDirt")));
	SandMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/VoxelIsles/Materials/MI_Block_Sand.MI_Block_Sand")));
}

TArray<FPCGPinProperties> UPCGIslandGeneratorSettings::InputPinProperties() const
{
	return TArray<FPCGPinProperties>();
}

TArray<FPCGPinProperties> UPCGIslandGeneratorSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(FName(TEXT("GrassDirt")), FPCGDataTypeIdentifier{ EPCGDataType::Point });
	PinProperties.Emplace(FName(TEXT("Sand")), FPCGDataTypeIdentifier{ EPCGDataType::Point });
	return PinProperties;
}

FPCGElementPtr UPCGIslandGeneratorSettings::CreateElement() const
{
	return MakeShared<FPCGIslandGeneratorElement>();
}

namespace
{
	FTransform MakeCubeTransform(const FVoxelCube& Cube, const FVector& GridMin, float BlockSizeCm, float SeaLevelCm)
	{
		const FVector Location(
			GridMin.X + (Cube.X + 0.5) * BlockSizeCm,
			GridMin.Y + (Cube.Y + 0.5) * BlockSizeCm,
			GridMin.Z + SeaLevelCm + (Cube.K + 0.5) * BlockSizeCm);
		return FTransform(Location);
	}
}

FIslandTerrainSettings FIslandTerrainSettings::Capture(const UPCGIslandGeneratorSettings& Settings, const FBox& Bounds)
{
	FIslandTerrainSettings Result;
	Result.Bounds = Bounds;
	auto& Signature = Result.Shape;
	Signature.Seed = Settings.IslandSeed;
	Signature.N = Settings.bUseFixedHeightfield
		? Settings.FixedHeightfieldSize
		: FMath::Max(1, FMath::RoundToInt(Bounds.GetSize().X / Settings.BlockSizeCm));
	Signature.HeightCap = Settings.HeightCap;
	Signature.HeightScale = Settings.HeightScale;
	Signature.NoiseScale = Settings.NoiseScale;
	Signature.MountainStrength = Settings.MountainStrength;
	Signature.HillStrength = Settings.HillStrength;
	Signature.LowlandHeight = Settings.LowlandHeight;
	Signature.TerrainSmoothness = Settings.TerrainSmoothness;
	Signature.CoastRoughness = Settings.CoastRoughness;
	Signature.IslandFalloff = Settings.IslandFalloff;
	Signature.BlockSizeCm = Settings.BlockSizeCm;

	Result.SeaLevel = Settings.SeaLevel;
	Result.BeachHeightThreshold = Settings.BeachHeightThreshold;
	Result.bUseHiddenFaceChunks = Settings.bUseHiddenFaceChunks;
	Result.bPreviewMode = Settings.bPreviewMode;
	Result.bGenerateCollision = Settings.bGenerateCollision;
	Result.ChunkSizeBlocks = Settings.ChunkSizeBlocks;
	Result.bUseFixedHeightfield = Settings.bUseFixedHeightfield;
	Result.FixedHeightfieldSize = Settings.FixedHeightfieldSize;
	Result.FixedHeightfieldPath = Settings.FixedHeightfieldPath;
	Result.GrassDirtMaterial = Settings.GrassDirtMaterial.ToSoftObjectPath();
	Result.SandMaterial = Settings.SandMaterial.ToSoftObjectPath();
	return Result;
}

bool FPCGIslandGeneratorElement::IsCacheable(const UPCGSettings* InSettings) const
{
	// The generator publishes shared terrain data to the process-wide registry and
	// builds managed meshes on the game thread; it must re-run on every generate so
	// the registry stays authoritative (reuse still avoids re-running GenerateC5).
	return false;
}

bool FPCGIslandGeneratorElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGIslandGeneratorElement::Execute);
	check(Context);

	if (!Context->ExecutionSource.IsValid())
	{
		UE_LOG(LogIslandGenerator, Error, TEXT("C5IslandGenerator: ExecutionSource is invalid, aborting."));
		return true;
	}

	const UPCGIslandGeneratorSettings* Settings = Context->GetInputSettings<UPCGIslandGeneratorSettings>();
	check(Settings);

	// The registry, chunk meshing and preview meshing all run on the game thread.
	if (!IsInGameThread())
	{
		Context->RequestToRunOnMainThread();
		return false;
	}

	if (Settings->bUseHiddenFaceChunks && Settings->BlockSizeCm != 100.0f)
	{
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("ChunkScale", "Hidden-face chunks require 100 cm blocks."));
		return true;
	}

	if (Settings->BlockSizeCm <= 0.0f)
	{
		UE_LOG(LogIslandGenerator, Error, TEXT("C5IslandGenerator: BlockSizeCm must be greater than 0."));
		PCGE_LOG(Error, GraphAndLog, LOCTEXT("InvalidBlockSize", "BlockSizeCm must be greater than 0."));
		return true;
	}

	// World-space bounds of the owning PCG component. The grid origin (sea level) is the min corner.
	const FBox Bounds = Context->ExecutionSource->GetExecutionState().GetBounds();
	const FVector GridMin = Bounds.Min;
	const float BlockSizeCm = Settings->BlockSizeCm;
	UE_LOG(LogIslandGenerator, Log, TEXT("C5IslandGenerator: Bounds.Min=(%.1f, %.1f, %.1f) Bounds.Size=(%.1f, %.1f, %.1f)"),
		GridMin.X, GridMin.Y, GridMin.Z, Bounds.GetSize().X, Bounds.GetSize().Y, Bounds.GetSize().Z);

	// Memory protection: abort before allocating when the system is nearly out of
	// physical memory, so we never produce a half-finished island or OOM the editor.
	{
		const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
		const uint64 AvailableMB = MemStats.AvailablePhysical / (1024ull * 1024ull);
		if (AvailableMB < 512ull)
		{
			UE_LOG(LogIslandGenerator, Error, TEXT("C5IslandGenerator: only %llu MB physical memory available; aborting. Switch to Preview mode or free memory, then regenerate."), AvailableMB);
			PCGE_LOG(Error, GraphAndLog, LOCTEXT("LowMemory", "Not enough free system memory to generate the island. Switch to Preview mode or free memory, then regenerate."));
			return true;
		}
	}

	// Terrain signature: the inputs that determine the heightfield. Non-terrain edits
	// (SeaLevel, BeachHeightThreshold, material, collision, chunk size, Preview/Final)
	// leave this unchanged and reuse the existing heightfield.
	const auto Effective = FIslandTerrainSettings::Capture(*Settings, Bounds);
	UPCGComponent* Component = Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
	FIslandTerrainRegistry& Registry = FIslandTerrainRegistry::Get();
	const double GenStart = FPlatformTime::Seconds();
	TSharedPtr<const FIslandHeightfield> Heightfield;
	const auto Previous = Registry.Find(Component);
	if (Previous && !Effective.bUseFixedHeightfield && !Previous->GetSettings().bUseFixedHeightfield
		&& Previous->GetSettings().Shape == Effective.Shape)
	{
		Registry.IncrementReuseCount();
		Heightfield = Previous->GetSharedHeightfield();
	}

	if (!Heightfield)
	{
		FIslandHeightfield Generated;
		if (Settings->bUseFixedHeightfield)
		{
			UE_LOG(LogIslandGenerator, Log, TEXT("C5IslandGenerator: loading fixed heightfield '%s' size=%d"),
				*Settings->FixedHeightfieldPath, Settings->FixedHeightfieldSize);
			if (!Generated.LoadRawInt16(Settings->FixedHeightfieldPath, Settings->FixedHeightfieldSize))
			{
				UE_LOG(LogIslandGenerator, Error, TEXT("C5IslandGenerator: FAILED to load fixed heightfield '%s' (size=%d)."),
					*Settings->FixedHeightfieldPath, Settings->FixedHeightfieldSize);
				PCGE_LOG(Error, GraphAndLog, FText::Format(
					LOCTEXT("FixedHeightfieldLoadFailed", "Failed to load fixed heightfield from '{0}' (size {1})."),
					FText::FromString(Settings->FixedHeightfieldPath), FText::AsNumber(Settings->FixedHeightfieldSize)));
				return true;
			}
		}
		else
		{
			// Dynamic path: N derives from the volume's XY extent (in blocks). C5 reference domain is 512 m.
			const int32 N = Effective.Shape.N;
			UE_LOG(LogIslandGenerator, Log, TEXT("C5IslandGenerator: dynamic C5 generation N=%d seed=%d"), N, Settings->IslandSeed);
			FC5GenerationParams Params;
			Params.HeightCap = Settings->HeightCap;
			Params.HeightScale = Settings->HeightScale;
			Params.NoiseScale = Settings->NoiseScale;
			Params.MountainStrength = Settings->MountainStrength;
			Params.HillStrength = Settings->HillStrength;
			Params.LowlandHeight = Settings->LowlandHeight;
			Params.TerrainSmoothness = Settings->TerrainSmoothness;
			Params.CoastRoughness = Settings->CoastRoughness;
			Params.IslandFalloff = Settings->IslandFalloff;
			Registry.IncrementGenerateC5CallCount();
			if (!Generated.GenerateC5(Settings->IslandSeed, N, Params))
			{
				UE_LOG(LogIslandGenerator, Error, TEXT("C5IslandGenerator: dynamic C5 generation FAILED (seed=%d, N=%d)."), Settings->IslandSeed, N);
				PCGE_LOG(Error, GraphAndLog, FText::Format(
					LOCTEXT("GenerateC5Failed", "Dynamic C5 generation failed (seed {0}, N {1})."),
					FText::AsNumber(Settings->IslandSeed), FText::AsNumber(N)));
				return true;
			}
		}

		Heightfield = MakeShared<FIslandHeightfield>(MoveTemp(Generated));

	}

	UE_LOG(LogIslandGenerator, Log, TEXT("C5IslandGenerator: heightfield ready N=%d maxH=%d minH=%d landColumns=%d conn=%d (%.2f s)"),
		Heightfield->GetSize(), Heightfield->GetMaxHeight(), Heightfield->GetMinHeight(), Heightfield->CountLandColumns(),
		Heightfield->CountConnectedLandComponents(), FPlatformTime::Seconds() - GenStart);

	const int32 BeachHeightThreshold = Settings->BeachHeightThreshold;
	const float SeaLevelCm = Settings->SeaLevel * 100.0f;

	if (Settings->bUseHiddenFaceChunks)
	{
		if (Settings->bPreviewMode)
		{
			UMaterialInterface* PreviewMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VoxelIsles/Materials/M_Preview.M_Preview"));
			if (!PreviewMaterial)
			{
				UE_LOG(LogIslandGenerator, Warning, TEXT("C5IslandGenerator: Preview material M_Preview not found; preview will use the default material."));
			}
			const int32 SampleStep = FMath::Max(1, Heightfield->GetSize() / 256);
			if (!BuildPreviewMesh(*Context, *Heightfield, GridMin, BeachHeightThreshold, SeaLevelCm, PreviewMaterial, SampleStep))
			{
				PCGE_LOG(Error, GraphAndLog, LOCTEXT("PreviewBuildFailed", "Preview mesh requires a target actor and PCG resource container."));
				return true;
			}
		}
		else if (!BuildIslandChunks(*Context, *Heightfield, GridMin, BeachHeightThreshold, Settings->ChunkSizeBlocks,
			Settings->bGenerateCollision, Settings->GrassDirtMaterial, Settings->SandMaterial, SeaLevelCm))
		{
			PCGE_LOG(Error, GraphAndLog, LOCTEXT("ChunkBuildFailed", "Hidden-face chunks require a target actor, PCG resource container and both block materials."));
			return true;
		}
		Registry.Stage(Component, Heightfield.ToSharedRef(), Effective);
		return true;
	}

	// Extract surface cubes and partition into grass / sand.
	TArray<FVoxelCube> Cubes;
	Heightfield->ExtractSurface(Cubes, BeachHeightThreshold);

	int32 GrassCount = 0;
	int32 SandCount = 0;
	for (const FVoxelCube& Cube : Cubes)
	{
		if (Cube.Type == EIslandBlockType::Sand)
		{
			++SandCount;
		}
		else
		{
			++GrassCount;
		}
	}

	UE_LOG(LogIslandGenerator, Log, TEXT("C5IslandGenerator: extracted %d cubes (grass=%d, sand=%d) at GridMin=(%.1f, %.1f, %.1f)"),
		Cubes.Num(), GrassCount, SandCount, GridMin.X, GridMin.Y, GridMin.Z);

	auto BuildPointData = [Context, &GridMin, BlockSizeCm, SeaLevelCm](const TArray<FVoxelCube>& InCubes, EIslandBlockType InType, int32 InCount) -> UPCGBasePointData*
	{
		UPCGBasePointData* PtData = FPCGContext::NewPointData_AnyThread(Context);
		check(PtData);
		PtData->SetNumPoints(InCount);
		PtData->AllocateProperties(EPCGPointNativeProperties::Transform | EPCGPointNativeProperties::Seed);

		TPCGValueRange<FTransform> TransformRange = PtData->GetTransformValueRange(/*bAllocate=*/false);
		TPCGValueRange<int32> SeedRange = PtData->GetSeedValueRange(/*bAllocate=*/false);

		int32 Written = 0;
		for (const FVoxelCube& Cube : InCubes)
		{
			if (Cube.Type != InType)
			{
				continue;
			}

			const FTransform PointTransform = MakeCubeTransform(Cube, GridMin, BlockSizeCm, SeaLevelCm);
			TransformRange[Written] = PointTransform;
			SeedRange[Written] = PCGHelpers::ComputeSeedFromPosition(PointTransform.GetLocation());
			++Written;
		}

		PtData->SetNumPoints(Written);
		return PtData;
	};

	UPCGBasePointData* GrassData = BuildPointData(Cubes, EIslandBlockType::GrassDirt, GrassCount);
	UPCGBasePointData* SandData = BuildPointData(Cubes, EIslandBlockType::Sand, SandCount);

	TArray<FPCGTaggedData>& Outputs = Context->OutputData.TaggedData;

	FPCGTaggedData& GrassOut = Outputs.Emplace_GetRef();
	GrassOut.Pin = FName(TEXT("GrassDirt"));
	GrassOut.Data = GrassData;

	FPCGTaggedData& SandOut = Outputs.Emplace_GetRef();
	SandOut.Pin = FName(TEXT("Sand"));
	SandOut.Data = SandData;

	UE_LOG(LogIslandGenerator, Log, TEXT("C5IslandGenerator: emitted %d grass + %d sand points in %.2f s total."),
		GrassCount, SandCount, FPlatformTime::Seconds() - GenStart);

	Registry.Stage(Component, Heightfield.ToSharedRef(), Effective);
	return true;
}

#undef LOCTEXT_NAMESPACE
