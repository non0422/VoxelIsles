// Copyright VoxelIsles. All Rights Reserved.
#if WITH_EDITOR
#include "../PCGTerrainQuery.h"
#include "../IslandTerrainData.h"
#include "../Ocean/IslandOceanActor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Engine.h"
#include "Data/PCGBasePointData.h"
#include "Elements/PCGCreatePoints.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PCGComponent.h"
#include "PCGContext.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGSubsystem.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"

namespace VOX006QueryGraph
{
DEFINE_LOG_CATEGORY_STATIC(LogVOX006Graph, Log, All);
constexpr TCHAR PackagePath[] = TEXT("/Game/VoxelIsles/Tests/VOX006/PCG_VOX006_Query");
constexpr TCHAR AssetName[] = TEXT("PCG_VOX006_Query");

UPCGGraph* GetOrBuild()
{
	const FString ObjectPath = FString(PackagePath) + TEXT(".") + AssetName;
	if (FPackageName::DoesPackageExist(PackagePath))
	{
		UPCGGraph* Existing = LoadObject<UPCGGraph>(nullptr, *ObjectPath);
		if (Existing && Existing->GetNodes().Num() >= 2)
		{
			return Existing;
		}
		UE_LOG(LogVOX006Graph, Warning, TEXT("Existing test graph unusable (%s), rebuilding in memory."),
			Existing ? TEXT("too few nodes") : TEXT("load failed"));
	}
	UPackage* Package = FPackageName::DoesPackageExist(PackagePath)
		? nullptr
		: (FindPackage(nullptr, PackagePath) ? FindPackage(nullptr, PackagePath) : CreatePackage(PackagePath));
	UPCGGraph* Graph = NewObject<UPCGGraph>(Package ? Package : GetTransientPackage(), AssetName,
		RF_Public | RF_Standalone | RF_Transactional);
	UPCGCreatePointsSettings* Points = nullptr;
	UPCGTerrainQuerySettings* Query = nullptr;
	UPCGNode* PointNode = Graph->AddNodeOfType<UPCGCreatePointsSettings>(Points);
	UPCGNode* QueryNode = Graph->AddNodeOfType<UPCGTerrainQuerySettings>(Query);
	if (!Points || !Query || !PointNode || !QueryNode)
	{
		UE_LOG(LogVOX006Graph, Error, TEXT("Build failed: nodes=%d settings=%d/%d"),
			Graph->GetNodes().Num(), Points ? 1 : 0, Query ? 1 : 0);
		return nullptr;
	}
	FString Out1, In2, Out2, In3;
	for (const UPCGPin* Pin : PointNode->GetOutputPins()) { if (Out1.IsEmpty()) Out1 = Pin->Properties.Label.ToString(); }
	for (const UPCGPin* Pin : QueryNode->GetInputPins()) { if (In2.IsEmpty()) In2 = Pin->Properties.Label.ToString(); }
	for (const UPCGPin* Pin : QueryNode->GetOutputPins()) { if (Out2.IsEmpty()) Out2 = Pin->Properties.Label.ToString(); }
	UPCGNode* OutputNode = Graph->GetOutputNode();
	if (OutputNode)
	{
		for (const UPCGPin* Pin : OutputNode->GetInputPins()) { if (In3.IsEmpty()) In3 = Pin->Properties.Label.ToString(); }
	}
	UE_LOG(LogVOX006Graph, Display, TEXT("Pins: createOut=[%s] queryIn=[%s] queryOut=[%s] graphIn=[%s]"),
		*Out1, *In2, *Out2, *In3);
	// NOTE: AddLabeledEdge returns whether it broke other edges, not success.
	if (!Out1.IsEmpty() && !In2.IsEmpty())
	{
		Graph->AddLabeledEdge(PointNode, FName(*Out1), QueryNode, FName(*In2));
	}
	if (OutputNode && !Out2.IsEmpty() && !In3.IsEmpty())
	{
		Graph->AddLabeledEdge(QueryNode, FName(*Out2), OutputNode, FName(*In3));
	}
	const int32 EdgeCount = Graph->GetAllEdges().Num();
	const bool bEdge1 = EdgeCount >= 2;
	const bool bEdge2 = bEdge1;
	UE_LOG(LogVOX006Graph, Display, TEXT("Build: nodes=%d edges=%d"),
		Graph->GetNodes().Num(), EdgeCount);
	if (!bEdge1 || !bEdge2)
	{
		return nullptr;
	}
	Points->PointsToCreate.Reset();
	for (const FVector Location : { FVector(50,50,-1), FVector(50,50,1), FVector(-50,50,0) })
	{
		Points->PointsToCreate.AddDefaulted_GetRef().Transform.SetLocation(Location);
	}
	if (!Package || Package == GetTransientPackage())
	{
		return Graph;
	}
	const FString Filename = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Graph->MarkPackageDirty();
	if (!UPackage::SavePackage(Package, Graph, *Filename, Args))
	{
		UE_LOG(LogVOX006Graph, Warning, TEXT("SavePackage failed for %s; using in-memory graph."), PackagePath);
		return Graph;
	}
	FAssetRegistryModule::AssetCreated(Graph);
	UE_LOG(LogVOX006Graph, Display, TEXT("Saved test graph %s"), PackagePath);
	return Graph;
}

UPCGGraph* BuildInMemory()
{
	UPCGGraph* Graph = NewObject<UPCGGraph>(GetTransientPackage());
	UPCGCreatePointsSettings* Points = nullptr;
	UPCGTerrainQuerySettings* Query = nullptr;
	UPCGNode* PointNode = Graph->AddNodeOfType<UPCGCreatePointsSettings>(Points);
	UPCGNode* QueryNode = Graph->AddNodeOfType<UPCGTerrainQuerySettings>(Query);
	UPCGNode* OutputNode = Graph->GetOutputNode();
	if (!Points || !Query || !PointNode || !QueryNode || !OutputNode)
	{
		return nullptr;
	}
	Points->PointsToCreate.Reset();
	for (int32 Index = 0; Index < 3; ++Index)
	{
		Points->PointsToCreate.AddDefaulted();
	}
	Graph->AddLabeledEdge(PointNode, FName(TEXT("Out")), QueryNode, FName(TEXT("In")));
	Graph->AddLabeledEdge(QueryNode, FName(TEXT("Out")), OutputNode, FName(TEXT("Out")));
	return Graph->GetAllEdges().Num() == 2 ? Graph : nullptr;
}

bool Verify(const FPCGDataCollection& Output, const TArray<FVector>& Locations, int64 Version, double Water, double Surface)
{
	if (Output.TaggedData.Num() != 1)
	{
		return false;
	}
	const UPCGBasePointData* Points = Cast<UPCGBasePointData>(Output.TaggedData[0].Data.Get());
	if (!Points || Points->GetNumPoints() != Locations.Num() || !Points->ConstMetadata())
	{
		return false;
	}
	const UPCGMetadata* Meta = Points->ConstMetadata();
	const auto* Revision = Meta->GetConstTypedAttribute<int64>(TEXT("TerrainVersion"));
	const auto* TerrainValid = Meta->GetConstTypedAttribute<bool>(TEXT("TerrainValid"));
	const auto* WaterValid = Meta->GetConstTypedAttribute<bool>(TEXT("WaterValid"));
	const auto* Level = Meta->GetConstTypedAttribute<double>(TEXT("WaterLevelWorldZ"));
	const auto* Depth = Meta->GetConstTypedAttribute<double>(TEXT("WaterDepth"));
	const auto* PointSubmerged = Meta->GetConstTypedAttribute<bool>(TEXT("IsPointSubmerged"));
	const auto* SurfaceSubmerged = Meta->GetConstTypedAttribute<bool>(TEXT("IsTerrainSurfaceSubmerged"));
	if (!Revision || !TerrainValid || !WaterValid || !Level || !Depth || !PointSubmerged || !SurfaceSubmerged)
	{
		return false;
	}
	const auto Keys = Points->GetConstMetadataEntryValueRange();
	const auto Transforms = Points->GetConstTransformValueRange();
	bool bPass = true;
	for (int32 Index = 0; Index < Locations.Num(); ++Index)
	{
		const auto Key = Keys[Index];
		const bool bInside = Index < 2;
		const FVector Location = Transforms[Index].GetLocation();
		const auto Read = [Key](const auto* Attribute) { return Attribute->GetValueFromItemKey(Key); };
		UE_LOG(LogVOX006Graph, Display, TEXT("[%d] %s version=%lld terrainValid=%d waterValid=%d level=%g depth=%g pointSubmerged=%d surfaceSubmerged=%d"),
			Index, *Location.ToString(), Read(Revision), Read(TerrainValid), Read(WaterValid), Read(Level), Read(Depth), Read(PointSubmerged), Read(SurfaceSubmerged));
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 300.f, FColor::Cyan,
				FString::Printf(TEXT("PCG[%d] valid=%d water=%d level=%.1f depth=%.1f sub=%d surf=%d"),
					Index, Read(TerrainValid) ? 1 : 0, Read(WaterValid) ? 1 : 0, Read(Level), Read(Depth),
					Read(PointSubmerged) ? 1 : 0, Read(SurfaceSubmerged) ? 1 : 0));
		}
		bPass &= Location.Equals(Locations[Index]) && Read(Revision) == Version
			&& Read(TerrainValid) == bInside && Read(WaterValid) == bInside
			&& FMath::IsNearlyEqual(Read(Level), bInside ? Water : 0.0)
			&& FMath::IsNearlyEqual(Read(Depth), bInside ? FMath::Max(0.0, Water - Surface) : 0.0)
			&& Read(PointSubmerged) == (bInside && Locations[Index].Z < Water)
			&& Read(SurfaceSubmerged) == (bInside && Surface < Water);
	}
	return bPass;
}

class FEmptyInput final : public IPCGElement
{
	bool ExecuteInternal(FPCGContext*) const override { return true; }
};

void Run(const TArray<FString>& Args, UWorld* World)
{
	const AIslandOceanActor* Ocean = Args.Num() == 1 ? Cast<AIslandOceanActor>(FSoftObjectPath(Args[0]).ResolveObject()) : nullptr;
	UPCGComponent* Source = Ocean ? Ocean->GetTerrainSourceComponent() : nullptr;
	double Water = 0;
	UPCGSubsystem* Subsystem = World ? UPCGSubsystem::GetInstance(World) : nullptr;
	if (!Subsystem || !Source || Ocean->GetWorld() != World || Source->GetWorld() != World || !Ocean->GetWaterLevelWorldZ(Water))
	{
		UE_LOG(LogVOX006Graph, Error, TEXT("Expected full object path of a live ocean bound to generated terrain in the console world."));
		return;
	}
	const auto Terrain = FIslandTerrainRegistry::Get().Find(Source);
	UPCGGraph* Template = GetOrBuild();
	if (!Terrain || !Terrain->IsValid() || !Template || Template->GetNodes().Num() < 2)
	{
		UE_LOG(LogVOX006Graph, Error, TEXT("Missing terrain snapshot or isolated two-node graph."));
		return;
	}
	// Run an isolated in-memory copy; the saved asset stays unbound.
	TStrongObjectPtr<UPCGGraph> Graph(BuildInMemory());
	UPCGCreatePointsSettings* Points = nullptr;
	UPCGTerrainQuerySettings* Query = nullptr;
	if (Graph)
	{
		for (UPCGNode* Node : Graph->GetNodes())
		{
			if (auto* P = Cast<UPCGCreatePointsSettings>(Node->GetSettings())) { Points = P; }
			if (auto* Q = Cast<UPCGTerrainQuerySettings>(Node->GetSettings())) { Query = Q; }
		}
	}
	if (!Points || !Query || Points->PointsToCreate.Num() != 3)
	{
		UE_LOG(LogVOX006Graph, Error, TEXT("Unexpected VOX006 graph contents: points=%d query=%d array=%d"),
			Points ? 1 : 0, Query ? 1 : 0, Points ? Points->PointsToCreate.Num() : -1);
		return;
	}
	Query->TerrainSourceComponent = Source;
	Query->OceanSource = const_cast<AIslandOceanActor*>(Ocean);
	FVector Below = Terrain->GridToWorld(FIntPoint::ZeroValue, 0);
	Below.Z = Water - 1;
	FVector Above = Below;
	Above.Z = Water + 1;
	FVector Outside = Below;
	Outside.X = Terrain->GetGridMinWorld().X - Terrain->GetBlockSizeCm();
	TArray<FVector> Locations{Below, Above, Outside};
	for (int32 Index = 0; Index < Locations.Num(); ++Index)
	{
		Points->PointsToCreate[Index].Transform.SetLocation(Locations[Index]);
	}
	const double Surface = Terrain->GridToWorld(FIntPoint::ZeroValue, Terrain->GetHeightAtLocation(Below)).Z;
	UPCGGraph* LiveGraph = Graph.Get();
	const auto Task = Subsystem->ScheduleGraph({LiveGraph, Source, nullptr, MakeShared<FEmptyInput>(), {}, nullptr, false});
	if (Task == InvalidPCGTaskId)
	{
		UE_LOG(LogVOX006Graph, Error, TEXT("Failed to schedule isolated graph."));
		return;
	}
	const auto CheckTask = Subsystem->ScheduleGenericWithContext(
		[KeepAlive = Graph, Locations, Version = Terrain->GetVersion(), Water, Surface](FPCGContext* Context)
		{
			if (Verify(Context->InputData, Locations, Version, Water, Surface))
			{
				UE_LOG(LogVOX006Graph, Display, TEXT("VOX006 PCG PASS"));
				if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 300.f, FColor::Green, TEXT("VOX006 PCG PASS"));
			}
			else
			{
				UE_LOG(LogVOX006Graph, Error, TEXT("VOX006 PCG FAIL: output differs from terrain/ocean snapshot."));
				if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 300.f, FColor::Red, TEXT("VOX006 PCG FAIL"));
			}
			return true;
		}, [](FPCGContext*) { UE_LOG(LogVOX006Graph, Error, TEXT("VOX006 PCG aborted.")); }, Source, {}, {Task});
	if (CheckTask == InvalidPCGTaskId)
	{
		UE_LOG(LogVOX006Graph, Error, TEXT("Failed to schedule graph output check."));
	}
}

static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("VoxelIsles.VOX006.QueryGraph"),
	TEXT("Build/reuse and run isolated query graph: VoxelIsles.VOX006.QueryGraph <full ocean actor object path>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
