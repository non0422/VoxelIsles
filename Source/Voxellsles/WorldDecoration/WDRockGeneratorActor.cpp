// Copyright Voxellsles. All Rights Reserved.

#include "WDRockGeneratorActor.h"

#include "WDRockConfig.h"
#include "WDRockCommon.h"
#include "WDForestGeneratorActor.h"
#include "PCGWDRockLarge.h"
#include "PCGWDRockCluster.h"
#include "PCGWDRockScattered.h"

#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "Containers/Ticker.h"

#include "Common/WDTerrain.h"
#include "../Terrain/IslandTerrainData.h"
#include "../Terrain/Ocean/IslandOceanActor.h"

AWDRockGenerator::AWDRockGenerator(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;

	ProfileAsset = TSoftObjectPtr<UWDCRockProfiles>(FSoftObjectPath(TEXT("/Game/VoxelIsles/WorldDecoration/Rock/DA_RockProfiles.DA_RockProfiles")));
	CompositionAsset = TSoftObjectPtr<UWDCRockCompositions>(FSoftObjectPath(TEXT("/Game/VoxelIsles/WorldDecoration/Rock/DA_RockCompositions.DA_RockCompositions")));
	RockGraph = TSoftObjectPtr<UPCGGraph>(FSoftObjectPath(TEXT("/Game/VoxelIsles/WorldDecoration/Rock/PCG_Rock.PCG_Rock")));
}

bool AWDRockGenerator::EnsureGraphBound()
{
	if (!PCGComponent)
	{
		return false;
	}
	UPCGGraph* Graph = RockGraph.LoadSynchronous();
	if (Graph && PCGComponent->GetGraph() != Graph)
	{
		PCGComponent->SetGraph(Graph);
	}
	return Graph && PCGComponent->GetGraph() == Graph;
}

void AWDRockGenerator::ApplyParametersToGraph()
{
	// Un-cached elements read the executing actor on the game thread; only binding is required.
	EnsureGraphBound();
}

bool AWDRockGenerator::IsRockSourceReady() const
{
	if (!IsInGameThread())
	{
		return false;
	}
	if (!WDTerrain::Resolve(GetWorld(), TerrainVolumeActorName, nullptr).IsValid())
	{
		return false;
	}
	double Z = 0.0;
	return WDTerrain::ResolveOcean(GetWorld(), TerrainVolumeActorName, nullptr, Z) != nullptr;
}

AWDForestGenerator* AWDRockGenerator::ResolveForestGenerator() const
{
	if (!ForestGeneratorActor.IsNull())
	{
		auto* F=ForestGeneratorActor.Get();
		return F && F->GetWorld()==GetWorld() && F->TerrainVolumeActorName==TerrainVolumeActorName ? F : nullptr;
	}
	if (!GetWorld())
	{
		return nullptr;
	}
	AWDForestGenerator* Found=nullptr;
	for (TActorIterator<AWDForestGenerator> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag("IslandToolkitDraft") || It->TerrainVolumeActorName!=TerrainVolumeActorName) continue;
		if (Found) return nullptr;
		Found=*It;
	}
	return Found;
}

void AWDRockGenerator::GenerateRock()
{
	if (!PCGComponent)
	{
		return;
	}
	if (PCGComponent->IsGenerating())
	{
		return;
	}
	++RequestSerial;

	if (!bEnableRocks)
	{
		CleanupRock();
		return;
	}
	if (!EnsureGraphBound())
	{
		UE_LOG(LogTemp, Error, TEXT("WD-RockGenerator: failed to bind graph."));
		RockStatus = TEXT("Invalid graph binding");
		return;
	}
	if (!PCGComponent->GetGraph())
	{
		RockStatus = TEXT("Invalid graph");
		return;
	}

	// Verify the three rock nodes exist in the graph.
	bool bHasLarge = false, bHasCluster = false, bHasScattered = false;
	for (const TObjectPtr<UPCGNode>& Node : PCGComponent->GetGraph()->GetNodes())
	{
		if (Node && Node->GetSettings())
		{
			bHasLarge |= Node->GetSettings()->IsA<UPCGWDRockLargeSettings>();
			bHasCluster |= Node->GetSettings()->IsA<UPCGWDRockClusterSettings>();
			bHasScattered |= Node->GetSettings()->IsA<UPCGWDRockScatteredSettings>();
		}
	}
	if (!bHasLarge || !bHasCluster || !bHasScattered)
	{
		UE_LOG(LogTemp, Warning, TEXT("WD-RockGenerator: graph missing rock nodes (large=%d cluster=%d scattered=%d)."), bHasLarge, bHasCluster, bHasScattered);
		RockStatus = TEXT("Invalid graph: missing rock nodes");
		return;
	}

	UWDCRockProfiles* Profiles = ProfileAsset.LoadSynchronous();
	UWDCRockCompositions* Compositions = CompositionAsset.LoadSynchronous();
	if (!Profiles || Profiles->RockProfiles.Num() == 0 || !Compositions || Compositions->Compositions.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("WD-RockGenerator: invalid profile/composition catalogs."));
		RockStatus = TEXT("Invalid graph or catalog");
		return;
	}

	if (!IsRockSourceReady())
	{
		bPublished = false;
		bPending = false;
		RockStatus = TEXT("Waiting for terrain and ocean (120s); Cleanup cancels");
		const double Deadline = FPlatformTime::Seconds() + 120.0;
		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateWeakLambda(this, [this, Serial = RequestSerial, Deadline](float)
			{
				if (Serial != RequestSerial || !GetWorld() || IsPendingKillPending())
				{
					return false;
				}
				if (FPlatformTime::Seconds() > Deadline)
				{
					RockStatus = TEXT("Source unavailable: terrain/ocean never became ready");
					return false;
				}
				if (!IsRockSourceReady() || PCGComponent->IsGenerating())
				{
					return true;
				}
				GenerateRock();
				return false;
			}),
			0.5f);
		return;
	}

	InvalidateRock(PCGComponent);
	SetActorHiddenInGame(false);
	PCGComponent->bActivated = true;
	PCGComponent->CleanupLocalImmediate(true, true);

	PCGComponent->OnPCGGraphGeneratedDelegate.RemoveAll(this);
	PCGComponent->OnPCGGraphCleanedDelegate.RemoveAll(this);
	PCGComponent->OnPCGGraphGeneratedDelegate.AddUObject(this, &AWDRockGenerator::PublishRock);
	PCGComponent->OnPCGGraphCleanedDelegate.AddUObject(this, &AWDRockGenerator::InvalidateRock);

	Snapshot = WDTerrain::Resolve(GetWorld(), TerrainVolumeActorName, PCGComponent);
	Water = WDTerrain::ResolveOcean(GetWorld(), TerrainVolumeActorName, PCGComponent, LevelZ);
	if (!Snapshot.IsValid() || !Water.IsValid())
	{
		return;
	}
	SourceVersion = Snapshot.Pin()->GetVersion();

	bPending = true;
	RockStatus = TEXT("Generating");
	PCGComponent->Generate(true);
	UE_LOG(LogTemp, Warning, TEXT("WD-RockGenerator: generate requested (seed=%d density=%.2f large=%d scattered=%.2f)."),
		RockSeed, GlobalDensity, LargeRockCount, ScatteredDensity);
}

void AWDRockGenerator::CleanupRock()
{
	++RequestSerial;
	RockStatus = TEXT("Clean");
	InvalidateRock(PCGComponent);
	if (PCGComponent)
	{
		PCGComponent->CleanupLocalImmediate(true, true);
	}
	UE_LOG(LogTemp, Warning, TEXT("WD-RockGenerator: cleanup requested."));
}

void AWDRockGenerator::ResetRockParameters()
{
	++RequestSerial;
	bEnableRocks = true;
	RockSeed = 4242;
	GlobalDensity = 1.0f;
	ScaleMultiplier = 1.0f;
	GenerationMode = EWDRockGenerationMode::Auto;
	LargeRockCount = 40;
	LargeRockMinSpacing = 2500.0f;
	LargeRockSpacingVariation = 0.30f;
	LargeRockChance = 0.6f;
	LargeRockDensity = 0.35f;
	GiantRockCount = 8;
	GiantMinOpenAreaCm = 1800.0f;
	GiantScaleMultiplier = 1.0f;
	bEnableClusters = true;
	MaxRocksPerCluster = 12;
	ClusterMinSpacing = 700.0f;
	ClusterSizeMultiplier = 1.0f;
	ClusterDensity = 0.5f;
	bEnableScattered = true;
	ScatteredSeed = 8787;
	ScatteredDensity = 0.25f;
	ScatteredMinSpacing = 500.0f;
	MaxScatteredRocks = 3000;
	MinHeightCm = 80.0f;
	MaxHeightCm = 4500.0f;
	MaxSlopeRatio = 0.65f;
	MinCoastCells = 0;
	BeachRock = TEXT("terrain_stone");
	bAllowUnderwater = false;
	EmbedDepthCm = 0.0f;
	SupportMultiplier = 1.0f;
	bSnapToVoxel = true;
	SplineFalloffCm = 800.0f;
	AvoidForestTrunkCm = 40.0f;
	MaxTotalRocks = 6000;
	CandidateSamples = 8192;
	CullDistanceCm = 0.0f;
	bGenerateCollision = true;
	bDrawRocks = false;
	bDrawOccupancy = false;
	bDrawRegions = false;
	ApplyParametersToGraph();
	UE_LOG(LogTemp, Warning, TEXT("WD-RockGenerator: parameters reset."));
}

void AWDRockGenerator::ClearColliders()
{
	for (UCapsuleComponent* Shape : Colliders)
	{
		if (IsValid(Shape))
		{
			Shape->DestroyComponent();
		}
	}
	Colliders.Reset();
}

void AWDRockGenerator::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
#if WITH_EDITOR
	if (PCGComponent) PCGComponent->bRegenerateInEditor = false;
#endif
	if (Colliders.Num() == 0 && GetWorld() && bGenerateCollision)
	{
		RefreshColliders();
	}
}

void AWDRockGenerator::RefreshColliders()
{
	ClearColliders();
	if (!bGenerateCollision)
	{
		return;
	}
	UWDCRockProfiles* Profiles = ProfileAsset.LoadSynchronous();
	TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(this);
	for (UInstancedStaticMeshComponent* ISM : Meshes)
	{
		if (!ISM || !ISM->GetStaticMesh())
		{
			continue;
		}
		const FString MeshName = ISM->GetStaticMesh()->GetName();
		const FWDRockProfile* Profile = Profiles ? Profiles->Find(MeshName) : nullptr;
		if (!Profile || !Profile->bCollision)
		{
			continue;
		}
		for (int32 i = 0; i < ISM->GetInstanceCount(); ++i)
		{
			FTransform T;
			if (!ISM->GetInstanceTransform(i, T, true))
			{
				continue;
			}
			UCapsuleComponent* Capsule = NewObject<UCapsuleComponent>(this, NAME_None, RF_Transient | RF_DuplicateTransient);
			Capsule->SetMobility(GetRootComponent() ? GetRootComponent()->Mobility.GetValue() : EComponentMobility::Static);
			Capsule->SetupAttachment(GetRootComponent());
			Capsule->SetCanEverAffectNavigation(false);
			Capsule->SetGenerateOverlapEvents(false);
			Capsule->SetVisibility(false);
			Capsule->SetHiddenInGame(true);
			const float Radius = FMath::Clamp(Profile->RadiusCm * T.GetScale3D().X, 8.0f, 400.0f);
			const float RockHeight = Profile->RockHeightCm > 0.0f ? Profile->RockHeightCm : Profile->RadiusCm * 0.7f;
			const float HalfHeight = FMath::Clamp(RockHeight * T.GetScale3D().Z * 0.5f, 20.0f, 600.0f);
			Capsule->InitCapsuleSize(Radius, HalfHeight);
			const FVector World = T.GetLocation() + FVector(0, 0, HalfHeight);
			Capsule->SetRelativeLocation(GetActorTransform().InverseTransformPosition(World));
			Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Capsule->SetCollisionObjectType(ECC_WorldStatic);
			Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
			Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			Capsule->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
			Capsule->RegisterComponent();
			Colliders.Add(Capsule);
		}
	}
}

void AWDRockGenerator::InvalidateRock(UPCGComponent* Component)
{
	ClearColliders();
	bPublished = false;
	bPending = false;
	Published = FWDRockInfluenceIndex();
	RootRecords.Reset();
	PendingRegions.Reset();
}

bool AWDRockGenerator::SourceCurrent() const
{
	TSharedPtr<const FIslandTerrainDataProvider> Provider = WDTerrain::Resolve(GetWorld(), TerrainVolumeActorName, PCGComponent);
	if (Provider != Snapshot.Pin() || !Provider.IsValid() || Provider->GetVersion() != SourceVersion)
	{
		return false;
	}
	if (!Water.IsValid())
	{
		return false;
	}
	double Z = 0.0;
	AIslandOceanActor* Ocean = WDTerrain::ResolveOcean(GetWorld(), TerrainVolumeActorName, PCGComponent, Z);
	if (Ocean != Water.Get() || !FMath::IsNearlyEqual(Z, LevelZ, 0.01))
	{
		return false;
	}
	return true;
}

bool AWDRockGenerator::QueryRock(FVector2D XY, float RadiusCm, int32 MinPriority, FWDRockQuery& Result) const
{
	if (!IsInGameThread() || !bPublished)
	{
		return false;
	}
	if (FMath::IsNaN(XY.X) || FMath::IsNaN(XY.Y) || RadiusCm < 0.0f || RadiusCm > 100000.0f)
	{
		return false;
	}
	if (!SourceCurrent())
	{
		return false;
	}
	// Sample initializes the entire result, including its publication metadata.
	Published.Sample(XY, RadiusCm, MinPriority, Result);
	Result.GeneratorID = GetPathName();
	Result.GenerationVersion = Revision;
	Result.TerrainVersion = SourceVersion;
	return true;
}

bool AWDRockGenerator::QueryRockBatch(TConstArrayView<FVector2D> Points, float RadiusCm, int32 MinPriority, TArray<FWDRockQuery>& Results) const
{
	Results.Reset();
	for (const FVector2D& P : Points)
	{
		FWDRockQuery Q;
		if (QueryRock(P, RadiusCm, MinPriority, Q))
		{
			Results.Add(MoveTemp(Q));
		}
	}
	return Results.Num() > 0;
}

void AWDRockGenerator::PublishRock(UPCGComponent* Component)
{
	bPublished = false;
	RockStatus = TEXT("Publication failed...");
	if (!bPending || Component != PCGComponent || !SourceCurrent())
	{
		return;
	}
	bPending = false;

	UWDCRockProfiles* Profiles = ProfileAsset.LoadSynchronous();

	FWDRockInfluenceIndex Next;
	TSet<FIntPoint> Seen;
	TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(this);
	for (UInstancedStaticMeshComponent* ISM : Meshes)
	{
		if (!ISM || !ISM->GetStaticMesh())
		{
			continue;
		}
		const FString MeshName = ISM->GetStaticMesh()->GetName();
		const FWDRockProfile* Profile = Profiles ? Profiles->Find(MeshName) : nullptr;
		for (int32 i = 0; i < ISM->GetInstanceCount(); ++i)
		{
			FTransform T;
			if (!ISM->GetInstanceTransform(i, T, true))
			{
				continue;
			}
			const FVector L = T.GetLocation();
			const FIntPoint Key = RootKey(L);
			const FRockRecord* Root = RootRecords.Find(Key);
			if (!Root || Seen.Contains(Key))
			{
				return;
			}
			Seen.Add(Key);
			const uint64 Id = (uint64(uint32(Key.X)) << 32) | uint32(Key.Y);
			const float R = Root->Radius;
			const float H = Profile ? FMath::Max(Profile->RockHeightCm * T.GetScale3D().Z, R * 0.5f) : R * 0.7f;
			FWDRockPoint P;
			P.RockTransform = T;
			P.StableID = Id;
			P.RockOccupancy = R;
			P.Priority = 100;
			P.RockBounds = FBox(L - FVector(R, R, 0.0f), L + FVector(R, R, H));
			P.RockHeight = H;
			P.RockType = Profile ? (int32)Profile->Class : 0;
			Next.Add(P);
		}
	}
	if (Seen.Num() != RootRecords.Num())
	{
		return;
	}
	for (UInstancedStaticMeshComponent* ISM : Meshes)
	{
		if (ISM)
		{
			ISM->SetCullDistances(CullDistanceCm * 0.85f, CullDistanceCm);
		}
	}
	Next.Regions = MoveTemp(PendingRegions);
	Published = MoveTemp(Next);

	RefreshColliders();

	if (HasAnyFlags(RF_Transient) && ActorHasTag("IslandToolkitDraft"))
	{
		RockStatus=TEXT("Preview complete");
		return;
	}
	++Revision;
	bPublished = true;
	RockStatus = FString::Printf(TEXT("Published: %d instances, terrain %lld, generation %lld"), Seen.Num(), SourceVersion, Revision);
	UE_LOG(LogTemp, Warning, TEXT("WD rock published revision=%lld roots=%d regions=%d"), Revision, Seen.Num(), Published.Regions.Num());
}
