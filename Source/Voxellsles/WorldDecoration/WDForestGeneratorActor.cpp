#include "WDForestGeneratorActor.h"

#include "WDForestConfig.h"
#include "WDForestCommon.h"
#include "../Terrain/IslandTerrainData.h"
#include "../Terrain/Ocean/IslandOceanActor.h"
#include "DrawDebugHelpers.h"
#include "Containers/Ticker.h"
#include "Engine/StaticMesh.h"
#include "Common/WDTerrain.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGComponent.h"
#include "PCGWDForestClusters.h"
#include "PCGWDForestClusterTrees.h"
#include "PCGWDForestScatteredTrees.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/CapsuleComponent.h"

AWDForestGenerator::AWDForestGenerator(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	BeachTreeMesh = FSoftObjectPath(TEXT("/Game/NatureKit/Meshes/palm_straight.palm_straight"));
	ProfileAsset = FSoftObjectPath(TEXT("/Game/VoxelIsles/WorldDecoration/Forest/DA_TreeProfiles.DA_TreeProfiles"));
	CompositionAsset = FSoftObjectPath(TEXT("/Game/VoxelIsles/WorldDecoration/Forest/DA_ForestCompositions.DA_ForestCompositions"));
	ForestGraph = TSoftObjectPtr<UPCGGraphInterface>(FSoftObjectPath(TEXT("/Game/VoxelIsles/WorldDecoration/Forest/PCG_Forest.PCG_Forest")));
}

bool AWDForestGenerator::EnsureGraphBound()
{
	if (!PCGComponent)
	{
		return false;
	}
	if (UPCGGraphInterface* Graph = ForestGraph.LoadSynchronous())
	{
		if (PCGComponent->GetGraph() != Graph)
		{
			PCGComponent->SetGraph(Graph);
		}
		return true;
	}
	return false;
}

void AWDForestGenerator::ApplyParametersToGraph()
{
	if (!EnsureGraphBound())
	{
		UE_LOG(LogTemp, Error, TEXT("WD-ForestGenerator: no PCG graph bound."));
		return;
	}
	// Each uncached element reads its own executing actor on the game thread.
}

bool AWDForestGenerator::IsForestSourceReady() const
{
	double Z = 0;
	return IsInGameThread() && WDTerrain::Resolve(GetWorld(), TerrainVolumeActorName, nullptr).IsValid() &&
		WDTerrain::ResolveOcean(GetWorld(), TerrainVolumeActorName, nullptr, Z) != nullptr;
}

void AWDForestGenerator::GenerateForest()
{
	if (PCGComponent && PCGComponent->IsGenerating()) return;
	++RequestSerial;
	if (!bEnableForest)
	{
		CleanupForest();
		return;
	}
	if (!EnsureGraphBound())
	{
		UE_LOG(LogTemp, Error, TEXT("WD-ForestGenerator: unable to bind PCG_Forest."));
		ForestStatus = TEXT("Invalid graph binding");
		return;
	}
	const UPCGGraph* Graph = PCGComponent->GetGraph();
	if (!Graph) { ForestStatus = TEXT("Invalid graph"); return; }
	bool Centers = false, Trees = false, Scattered = false;
	for (const UPCGNode* Node : Graph->GetNodes())
	{
		const auto* Settings = Node ? Node->GetSettings() : nullptr;
		if (!Settings) continue;
		Centers |= Settings->IsA<UPCGWDForestClustersSettings>();
		Trees |= Settings->IsA<UPCGWDForestClusterTreesSettings>();
		Scattered |= Settings->IsA<UPCGWDForestScatteredTreesSettings>();
	}
	const auto* Profiles = ProfileAsset.LoadSynchronous();
	const auto* Pack = CompositionAsset.LoadSynchronous();
	if (!Centers || !Trees || !Scattered || !Profiles || Profiles->TreeProfiles.IsEmpty() ||
		!Pack || Pack->Compositions.Num() != 4)
	{
		UE_LOG(LogTemp, Warning, TEXT("WD-ForestGenerator: missing nodes, catalog, snapshot or ocean; generation skipped."));
		ForestStatus = TEXT("Invalid graph or catalog");
		return;
	}
	if (!IsForestSourceReady())
	{
		// Only an explicit forest request may wait. No terrain generation or deletion of saved meshes.
		bPublished = bPending = false;
		ForestStatus = TEXT("Waiting for terrain and ocean (120s); Cleanup cancels");
		const double Deadline = FPlatformTime::Seconds() + 120;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,
			[this, Serial=RequestSerial, Deadline](float)
			{
				if (Serial != RequestSerial || !GetWorld() || IsActorBeingDestroyed()) return false;
				if (FPlatformTime::Seconds() >= Deadline)
				{
					ForestStatus = TEXT("Source unavailable; retry Generate after island is ready");
					return false;
				}
				if (!IsForestSourceReady() || (PCGComponent && PCGComponent->IsGenerating())) return true;
				GenerateForest();
				return false;
			}), 0.5f);
		return;
	}
	InvalidateForest(PCGComponent);
	// APCGVolume defaults to hidden in game, including its managed meshes.
	SetActorHiddenInGame(false);
	PCGComponent->bActivated = true;
	// Immediate cleanup removes managed ISM resources before regeneration; the deferred
	// CleanupLocal can leave the previous generation alive for several frames.
	PCGComponent->CleanupLocalImmediate(true, true);
	PCGComponent->OnPCGGraphGeneratedDelegate.RemoveAll(this);
	PCGComponent->OnPCGGraphCleanedDelegate.RemoveAll(this);
	PCGComponent->OnPCGGraphGeneratedDelegate.AddUObject(this, &AWDForestGenerator::PublishForest);
	PCGComponent->OnPCGGraphCleanedDelegate.AddUObject(this, &AWDForestGenerator::InvalidateForest);
	Snapshot = WDTerrain::Resolve(GetWorld(), TerrainVolumeActorName, nullptr);
	Water = WDTerrain::ResolveOcean(GetWorld(), TerrainVolumeActorName, nullptr, LevelZ);
	const auto Provider = Snapshot.Pin();
	if (!Provider || !Water.IsValid()) return;
	SourceVersion = Provider->GetVersion();
	bPending = true;
	ForestStatus = TEXT("Generating");
	PCGComponent->Generate(true);
	UE_LOG(LogTemp, Warning, TEXT("WD-ForestGenerator: generate requested (seed=%d density=%.2f clusters=%d scattered=%.2f)."),
		ForestSeed, GlobalDensity, ClusterCount, ScatteredDensity);
}

void AWDForestGenerator::CleanupForest()
{
	++RequestSerial;
	ForestStatus = TEXT("Clean");
	InvalidateForest(PCGComponent);
	if (PCGComponent)
	{
		PCGComponent->CleanupLocalImmediate(true, true);
		UE_LOG(LogTemp, Warning, TEXT("WD-ForestGenerator: cleanup requested."));
	}
}

void AWDForestGenerator::ResetForestParameters()
{
	++RequestSerial;
	bEnableForest = true;
	ForestSeed = 7411;
	GlobalDensity = 1.0f;
	bEnableClusters = true;
	ClusterCount = 60;
	ClusterMinSpacing = 3000.0f;
	ClusterSpacingVariation = 0.30f;
	ClusterRadiusMin = 500.0f;
	ClusterRadiusMax = 1800.0f;
	ClusterSizeMultiplier = 1.0f;
	ClusterDensity = 0.45f;
	TreeSpacing = 1.0f;
	bEnableScatteredTrees = true;
	ScatteredDensity = 0.30f;
	ScatteredMinSpacing = 650.0f;
	ScatteredSeed = 9137;
	MaxScatteredTrees = 4000;
	MinHeightCm = 80.0f;
	MaxHeightCm = 4200.0f;
	MaxSlopeRatio = 0.55f;
	SplineFalloff = 800.0f;
	MaxTotalTrees = 9000;
	MaxClusterCount = 60;
	GenerationMode = EWDGenerationMode::Auto;
	BeachTreeMesh = FSoftObjectPath(TEXT("/Game/NatureKit/Meshes/palm_straight.palm_straight"));
	MinCoastCells = 0;
	CompositionWeights = FVector4(1,1,1,1);
	ScaleMultiplier = SupportMultiplier = 1;
	AttemptsPerLayer = 512;
	ScatteredSamples = 8192;
	CullDistanceCm = 0;
	bDrawClusters = bDrawOccupancy = bDrawRegions = false;
	ApplyParametersToGraph();
	UE_LOG(LogTemp, Warning, TEXT("WD-ForestGenerator: parameters reset to defaults."));
}

void AWDForestGenerator::ClearTrunks()
{
	for (UCapsuleComponent* Shape : Trunks) if (IsValid(Shape)) Shape->DestroyComponent();
	Trunks.Reset();
}

void AWDForestGenerator::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
#if WITH_EDITOR
	// Actor edits must pass GenerateForest preflight before PCG replaces managed ISMs.
	if (PCGComponent) PCGComponent->bRegenerateInEditor = false;
#endif
	if (Trunks.IsEmpty() && GetWorld() && (GetWorld()->IsGameWorld() || GetWorld()->WorldType == EWorldType::Editor))
		RefreshTrunks();
}

void AWDForestGenerator::RefreshTrunks()
{
	ClearTrunks();
	if (!GetRootComponent()) return;
	TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(this);
	for (auto* Mesh : Meshes)
	{
		if (!Mesh->GetStaticMesh()) continue;
		const FString Name = Mesh->GetStaticMesh()->GetName();
		if (Name != TEXT("oak_large") && !Name.EndsWith(TEXT("_tall"))) continue;
		const float BaseRadius = Name == TEXT("oak_large") ? 22.f : Name == TEXT("pine_tall") ? 14.f : 9.f;
		for (int32 i=0; i<Mesh->GetInstanceCount(); ++i)
		{
			FTransform T;
			if (!Mesh->GetInstanceTransform(i,T,true)) continue;
			auto* Shape = NewObject<UCapsuleComponent>(this, NAME_None, RF_Transient | RF_DuplicateTransient);
			Trunks.Add(Shape);
			Shape->SetMobility(GetRootComponent()->Mobility);
			Shape->SetupAttachment(GetRootComponent());
			Shape->SetCanEverAffectNavigation(false);
			Shape->SetGenerateOverlapEvents(false);
			Shape->SetVisibility(false);
			Shape->SetHiddenInGame(true);
			Shape->InitCapsuleSize(FMath::Clamp(BaseRadius*T.GetScale3D().X,8.,75.),175.f);
			Shape->SetRelativeLocation(GetActorTransform().InverseTransformPosition(T.GetLocation()+FVector(0,0,150)));
			Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Shape->SetCollisionObjectType(ECC_WorldStatic);
			Shape->SetCollisionResponseToAllChannels(ECR_Ignore);
			Shape->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
			Shape->SetCollisionResponseToChannel(ECC_PhysicsBody,ECR_Block);
			Shape->RegisterComponent();
		}
	}
	if (PCGComponent)
	{
		PCGComponent->OnPCGGraphCleanedDelegate.RemoveAll(this);
		PCGComponent->OnPCGGraphCleanedDelegate.AddUObject(this, &AWDForestGenerator::InvalidateForest);
	}
}

void AWDForestGenerator::InvalidateForest(UPCGComponent*)
{
	ClearTrunks();
	bPublished = bPending = false;
	Published = {};
	RootRecords.Reset();
	PendingRegions.Reset();
}

bool AWDForestGenerator::SourceCurrent() const
{
	const auto Provider = WDTerrain::Resolve(GetWorld(), TerrainVolumeActorName, nullptr);
	double Z = 0;
	return Provider && Provider == Snapshot.Pin() && Provider->GetVersion() == SourceVersion &&
		Water.IsValid() && WDTerrain::ResolveOcean(GetWorld(), TerrainVolumeActorName, nullptr, Z) == Water.Get() &&
		FMath::IsNearlyEqual(Z, LevelZ, 0.01);
}

bool AWDForestGenerator::QueryForest(FVector2D XY, float RadiusCm, int32 MinPriority, FWDInfluenceQuery& Result) const
{
	Result = {};
	if (!IsInGameThread() || !bPublished || XY.ContainsNaN() || !FMath::IsFinite(RadiusCm) || RadiusCm < 0 || RadiusCm > 100000) return false;
	if (!SourceCurrent()) return false;
	Result.GeneratorID = GetPathName();
	Result.GenerationVersion = Revision;
	Result.TerrainVersion = SourceVersion;
	Published.Sample(XY, RadiusCm, MinPriority, Result);
	return true;
}

bool AWDForestGenerator::QueryForestBatch(TConstArrayView<FVector2D> Points, float RadiusCm, int32 MinPriority, TArray<FWDInfluenceQuery>& Results) const
{
	Results.Reset();
	if (Points.IsEmpty() || !IsInGameThread() || !bPublished || !FMath::IsFinite(RadiusCm) || RadiusCm < 0 || RadiusCm > 100000) return false;
	for (const auto& P : Points) if (P.ContainsNaN()) return false;
	if (!SourceCurrent()) return false;
	const FString Id = GetPathName();
	Results.Reserve(Points.Num());
	for (const auto& P : Points)
	{
		auto& Out = Results.AddDefaulted_GetRef();
		Out.GeneratorID = Id;
		Out.GenerationVersion = Revision;
		Out.TerrainVersion = SourceVersion;
		Published.Sample(P, RadiusCm, MinPriority, Out);
	}
	return true;
}

void AWDForestGenerator::PublishForest(UPCGComponent* Component)
{
	bPublished = false;
	ForestStatus = TEXT("Publication failed; check source and instances");
	if (!bPending || Component != PCGComponent || !SourceCurrent()) return;
	bPending = false;
	FWDInfluenceIndex Next;
	TSet<FIntPoint> Seen;
	TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(this);
	for (auto* Mesh : Meshes)
	{
		if (!Mesh->IsRegistered() || !Mesh->GetInstanceCount()) continue;
		for (int32 i=0; i<Mesh->GetInstanceCount(); ++i)
		{
			FTransform T;
			if (!Mesh->GetInstanceTransform(i,T,true)) return;
			const FIntPoint Key = RootKey(T.GetLocation());
			const auto* Root = RootRecords.Find(Key);
			if (!Root || Seen.Contains(Key)) return;
			Seen.Add(Key);
			const uint64 Id = (uint64(uint32(Key.X)) << 32) | uint32(Key.Y);
			Next.Add({T, Id, Root->Radius, Root->Canopy, 100});
			if (bDrawOccupancy) DrawDebugSphere(GetWorld(), T.GetLocation(), Root->Radius, 12, FColor::Red, false, 10);
		}
	}
	if (Seen.Num() != RootRecords.Num()) return;
	for (auto* Mesh : Meshes)
		if (Mesh->IsRegistered() && Mesh->GetInstanceCount()) Mesh->SetCullDistances(CullDistanceCm * 0.85f, CullDistanceCm);
	Next.Regions = MoveTemp(PendingRegions);
	Published = MoveTemp(Next);
	if (HasAnyFlags(RF_Transient) && ActorHasTag("IslandToolkitDraft"))
	{
		ForestStatus=TEXT("Preview complete");
		return;
	}
	RefreshTrunks();
	++Revision;
	bPublished = true;
	ForestStatus = FString::Printf(TEXT("Published: %d instances, terrain %lld, generation %lld"), Seen.Num(), SourceVersion, Revision);
	const auto Terrain = Snapshot.Pin();
	auto Lift = [&](FVector2D P)
	{
		return FVector(P, Terrain->GetSeaLevelWorldZ()+Terrain->GetHeightAtLocation(FVector(P,0))+40);
	};
	if (bDrawClusters)
		for (const auto& R : Published.Regions)
			DrawDebugBox(GetWorld(), Lift(R.Center), FVector(R.RX,R.RY,50), FRotator(0,R.Yaw,0).Quaternion(), FColor::Green, false, 10);
	if (bDrawRegions)
	{
		TArray<FWDArtRegionInfo> Regions;
		WDForest::BuildArtRegions(GetWorld(), Regions);
		for (const auto& R : Regions)
			for (int32 i=0; i<R.Polygon.Num(); ++i)
				DrawDebugLine(GetWorld(), Lift(R.Polygon[i]), Lift(R.Polygon[(i+1)%R.Polygon.Num()]), FColor::Yellow, false, 10);
	}
	UE_LOG(LogTemp, Display, TEXT("WD forest published revision=%lld roots=%d regions=%d"), Revision, Seen.Num(), Published.Regions.Num());
}
