#include "WDGroundCover.h"
#include "WDForestGeneratorActor.h"
#include "WDRockGeneratorActor.h"
#include "Common/WDCluster.h"
#include "Common/WDDistribution.h"
#include "Common/WDPlacement.h"
#include "Common/WDRegion.h"
#include "Common/WDSpace.h"
#include "Common/WDSpatial.h"
#include "Common/WDTerrain.h"
#include "Common/WDUtilities.h"
#include "../Terrain/IslandTerrainData.h"
#include "../Terrain/Ocean/IslandOceanActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "EngineUtils.h"
#include "PCGComponent.h"
#include "PCGGraph.h"
#include "Containers/Ticker.h"

namespace WDCover
{
	const FName Tag(TEXT("WD007"));
	float ProbeSpread(const FIslandTerrainDataProvider& Provider,FVector L,float Radius,float Tolerance)
	{
		const float Inner=WDTerrain::SupportSpread(Provider,L,Radius);
		if (Tolerance>=4 || Inner>Tolerance) return Inner;
		return FMath::Max(Inner,WDTerrain::SupportSpread(Provider,L,Radius+4-Tolerance));
	}
	USplineComponent* ClosedSpline(AActor* Actor)
	{
		auto* S=IsValid(Actor) ? Actor->FindComponentByClass<USplineComponent>() : nullptr;
		return S && S->IsClosedLoop() && S->GetNumberOfSplinePoints()>=3 ? S : nullptr;
	}
	bool Polygon(AActor* Actor,TArray<FVector2D>& Points)
	{
		auto* S=ClosedSpline(Actor);
		if (!S) return false;
		for (int i=0;i<S->GetNumberOfSplinePoints()*8;i++)
			Points.Emplace(S->GetLocationAtSplineInputKey(i/8.f,ESplineCoordinateSpace::World));
		return true;
	}
	// Per-mesh sand weight: explicit SandWeights wins; otherwise a name-based whitelist
	// keeps only the low, short grass (all flowers, ferns, mushrooms and tall grass banned).
	float SandWeight(const FWDCoverBranch& B,const UStaticMesh* Mesh,int I)
	{
		if (B.SandWeights.Num()>0) return B.SandWeights.IsValidIndex(I)? FMath::Max(0.f,B.SandWeights[I]) : 0.f;
		const FName Name=Mesh ? Mesh->GetFName() : NAME_None;
		return Name==TEXT("grass_tuft_short") ? 1.f : 0.f;
	}
	// Fraction of neighboring cells (square radius R) classified as sand; 1 when fully surrounded.
	float SandRatioAround(const FIslandTerrainDataProvider& P,FIntPoint G,int R)
	{
		int Sand=0,Total=0;
		for (int dy=-R;dy<=R;dy++) for (int dx=-R;dx<=R;dx++)
		{
			const FIntPoint C(G.X+dx,G.Y+dy);
			if (!P.IsInsideGrid(C)) continue;
			++Total;
			if (P.GetTerrainType(C.X,C.Y)==EIslandBlockType::Sand) ++Sand;
		}
		return Total? float(Sand)/float(Total) : 1.f;
	}
}

AWDGroundCoverGenerator::AWDGroundCoverGenerator(const FObjectInitializer& Init):Super(Init)
{
	Decoration.Seed=321; Decoration.Samples=7500; Decoration.Budget=900; Decoration.Spacing=155;
	Decoration.Weights={5,2,1};
	Flower.Seed=831; Flower.Samples=32000; Flower.Budget=5200; Flower.Spacing=90;
	Flower.Weights={5,3,2};
	Grass.Weights={6,2,1,1};
	Flower.Size=.5f; Grass.Size=.65f; Decoration.Size=.65f;
}

void AWDGroundCoverGenerator::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
#if WITH_EDITOR
	if (PCGComponent) PCGComponent->bRegenerateInEditor=false;
#endif
}

void AWDGroundCoverGenerator::BeginPlay()
{
	Super::BeginPlay();
	// APCGVolume hides its children in game. Warm PIE can reuse a publication
	// without ever entering GenerateCover, including maps saved before this fix.
	if (ActorHasTag("IslandToolkitDraft")) return;
	if (IsCoverCurrent()) SetActorHiddenInGame(false);
	// Cold play has no editor registry. Rebuild only a complete, unambiguous island.
	if (IsCoverCurrent() || !Resources || !PCGComponent || !GetWorld()->IsGameWorld()) return;
	UPCGComponent* Source=nullptr;
	for (TActorIterator<AIslandOceanActor> It(GetWorld());It;++It)
	{
		auto* C=It->GetTerrainSourceComponent();
		if (!C || !C->GetOwner() || (C->GetOwner()->GetActorNameOrLabel()!=TerrainVolumeActorName &&
			C->GetOwner()->GetName()!=TerrainVolumeActorName &&
			!(TerrainVolumeActorName=="PCGVolume1" && C->GetOwner()->GetFName()=="PCGVolume_1"))) continue;
		if (Source) return;
		Source=C;
	}
	if (!Source || !Source->GetGraph() || Source->GetWorld()!=GetWorld()) return;
	for (TActorIterator<AWDGroundCoverGenerator> It(GetWorld());It;++It)
		if (*It!=this && It->TerrainVolumeActorName==TerrainVolumeActorName) return;
	TWeakObjectPtr<AWDForestGenerator> F;
	TWeakObjectPtr<AWDRockGenerator> R;
	for (TActorIterator<AWDForestGenerator> It(GetWorld());It;++It)
		if (It->TerrainVolumeActorName==TerrainVolumeActorName) { if (F.IsValid()) return; F=*It; }
	for (TActorIterator<AWDRockGenerator> It(GetWorld());It;++It)
		if (It->TerrainVolumeActorName==TerrainVolumeActorName) { if (R.IsValid()) return; R=*It; }
	if (!F.IsValid() || !R.IsValid()) return;
	const double End=FPlatformTime::Seconds()+120;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,
		[this,F,R,C=TWeakObjectPtr<UPCGComponent>(Source),End,Step=0](float) mutable
	{
		if (!HasActorBegunPlay() || !F.IsValid() || !R.IsValid() || !C.IsValid() || IsCoverCurrent()) return false;
		if (FPlatformTime::Seconds()>=End) { Status=TEXT("Cold play publication timed out"); return false; }
		if (C->IsGenerating()) return true;
		if (Step==0)
		{
			++Step;
			if (!FIslandTerrainRegistry::Get().Find(C.Get())) C->Generate(true);
			return true;
		}
		if (!F->IsForestSourceReady()) return true;
		FWDInfluenceQuery Forest;
		FWDRockQuery Rock;
		if (Step==1) { ++Step; F->GenerateForest(); return true; }
		if (!F->QueryForest(FVector2D::ZeroVector,0,0,Forest)) return true;
		if (Step==2) { ++Step; R->GenerateRock(); return true; }
		if (!R->QueryRock(FVector2D::ZeroVector,0,0,Rock)) return true;
		GenerateCover();
		return false;
	}),.1f);
}

void AWDGroundCoverGenerator::ResetCover()
{
	const auto* D=GetDefault<AWDGroundCoverGenerator>();
	Seed=D->Seed; Density=Size=1; bDecoration=bFlower=bGrass=true;
	Decoration=D->Decoration; Flower=D->Flower; Grass=D->Grass;
	Environment=Climate ? Climate->Defaults : D->Environment;
	MainSpline=nullptr; Zones.Reset();
	Sink=D->Sink; Yaw=D->Yaw; Variation=D->Variation; Support=D->Support;
	Avoidance=D->Avoidance; Grid=D->Grid; Limit=D->Limit; ForcedLOD=0; Cull=D->Cull;
	bShadows=bDecorationCollision=bRegions=bShowDensity=bOccupancy=bRejections=false;
}

bool AWDGroundCoverGenerator::Sources(bool Capture)
{
	if (!IsInGameThread()) return false;
	if (Capture)
	{
		AWDForestGenerator* F=nullptr;
		AWDRockGenerator* R=nullptr;
		for (TActorIterator<AWDForestGenerator> It(GetWorld());It;++It)
			if (!It->ActorHasTag("IslandToolkitDraft") && It->TerrainVolumeActorName==TerrainVolumeActorName) { if (F) return false; F=*It; }
		for (TActorIterator<AWDRockGenerator> It(GetWorld());It;++It)
			if (!It->ActorHasTag("IslandToolkitDraft") && It->TerrainVolumeActorName==TerrainVolumeActorName) { if (R) return false; R=*It; }
		if (!F || !R) return false;
		Trees=F; Rocks=R;
	}
	auto P=WDTerrain::Resolve(GetWorld(),TerrainVolumeActorName,PCGComponent);
	FWDInfluenceQuery F;
	FWDRockQuery R;
	double Z=0;
	if (!P || !Trees.IsValid() || !Rocks.IsValid() ||
		!Trees->QueryForest(FVector2D::ZeroVector,0,0,F) || !Rocks->QueryRock(FVector2D::ZeroVector,0,0,R) ||
		!WDTerrain::ResolveOcean(GetWorld(),TerrainVolumeActorName,PCGComponent,Z) || P->GetVersion()!=F.TerrainVersion) return false;
	const int64 RV=R.GenerationVersion, TV=R.TerrainVersion;
	if (TV!=F.TerrainVersion || !RV || !F.GenerationVersion) return false;
	if (Capture)
	{
		Terrain=P; Water=Z; ForestVersion=F.GenerationVersion; RockVersion=RV; TerrainVersion=TV;
	}
	return Terrain.Pin()==P && FMath::IsNearlyEqual(Water,Z,0.01) &&
		ForestVersion==F.GenerationVersion && RockVersion==RV && TerrainVersion==TV;
}

bool AWDGroundCoverGenerator::IsCoverCurrent() const
{
	return IsInGameThread() && bReady && Resources && const_cast<AWDGroundCoverGenerator*>(this)->Sources(false);
}

bool AWDGroundCoverGenerator::UpstreamReady()
{
	if (!IsInGameThread()) return false;
	auto P=WDTerrain::Resolve(GetWorld(),TerrainVolumeActorName,PCGComponent);
	FWDInfluenceQuery F;
	FWDRockQuery R;
	double Z=0;
	if (!P || !Trees.IsValid() || !Rocks.IsValid() ||
		!Trees->QueryForest(FVector2D::ZeroVector,0,0,F) || !Rocks->QueryRock(FVector2D::ZeroVector,0,0,R) ||
		!WDTerrain::ResolveOcean(GetWorld(),TerrainVolumeActorName,PCGComponent,Z) || P->GetVersion()!=F.TerrainVersion) return false;
	const int64 RV=R.GenerationVersion, TV=R.TerrainVersion;
	return TV==F.TerrainVersion && RV>0 && F.GenerationVersion>0;
}

void AWDGroundCoverGenerator::ArmAutoRestore()
{
	if (bAutoRestore) return;
	bAutoRestore=true;
	Status=TEXT("Waiting for terrain, ocean, forest and rock publication (120s)");
	const double Deadline=FPlatformTime::Seconds()+120;
	AutoRestoreHandle=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,[this,Deadline](float)
	{
		if (!bAutoRestore || !GetWorld() || IsActorBeingDestroyed()) { AutoRestoreHandle.Reset(); return false; }
		if (PCGComponent && PCGComponent->IsGenerating()) return true;
		if (IsCoverCurrent()) { bAutoRestore=false; AutoRestoreHandle.Reset(); return false; }
		if (FPlatformTime::Seconds()>=Deadline) { bAutoRestore=false; AutoRestoreHandle.Reset(); Status=TEXT("Source unavailable; retry Generate after island is ready"); return false; }
		if (!UpstreamReady()) return true;
		bAutoRestore=false;
		AutoRestoreHandle.Reset();
		GenerateCover();
		return false;
	}),.5f);
}

bool AWDGroundCoverGenerator::ExportEcosystem(FWDCoverVersions& Versions,TArray<FWDEcoObstacle>& Out) const
{
	Versions={}; Out.Reset();
	if (!IsCoverCurrent()) return false;
	Versions={GetPathName(),GenerationVersion,TerrainVersion,ForestVersion,RockVersion};
	// Index transforms are occupancy centers; publish actual mesh transforms instead.
	Out.Reserve(Records.Num());
	for (const auto& Entry:Records) Out.Add(Entry.Value.Object);
	return true;
}

bool AWDGroundCoverGenerator::QueryEcosystemBatch(TConstArrayView<FVector2D> XY,float Radius,FWDCoverVersions& Versions,TArray<FWDEcoQuery>& Out) const
{
	Versions={}; Out.Reset();
	TArray<TArray<FWDCoverRecord>> Rows;
	if (!QueryCoverBatch(XY,Radius,Rows)) return false;
	Versions={GetPathName(),GenerationVersion,TerrainVersion,ForestVersion,RockVersion};
	Out.Reserve(Rows.Num());
	for (int I=0;I<Rows.Num();++I)
	{
		auto& Q=Out.AddDefaulted_GetRef();
		Q.GeneratorID=Versions.GeneratorID;
		Q.GenerationVersion=GenerationVersion;
		Q.TerrainVersion=TerrainVersion;
		for (const auto& Row:Rows[I])
		{
			Q.Nearby.Add(Row.Object);
			Q.Density=FMath::Max(Q.Density,Row.Density);
			Q.bOccupied|=FVector2D::Distance(XY[I],FVector2D(Row.Object.Bounds.GetCenter()))<=Row.Object.OccupancyRadiusCm;
		}
		Q.bOpenArea=!Q.bOccupied;
	}
	return true;
}

bool AWDGroundCoverGenerator::ExportCover(TArray<FWDCoverRecord>& Out) const
{
	Out.Reset();
	if (!IsCoverCurrent()) return false;
	Records.GenerateValueArray(Out);
	return true;
}

bool AWDGroundCoverGenerator::QueryCoverBatch(TConstArrayView<FVector2D> XY,float Radius,TArray<TArray<FWDCoverRecord>>& Out) const
{
	Out.Reset();
	if (!IsCoverCurrent() || !FMath::IsFinite(Radius) || Radius<0 || Radius>100000) return false;
	for (auto P:XY) if (P.ContainsNaN() || P.GetAbsMax()>1.e8) return false;
	for (auto P:XY)
	{
		auto& Hits=Out.AddDefaulted_GetRef();
		FWDEcoQuery Q;
		Index.Sample(P,Radius,0,Q);
		TSet<uint64> Seen;
		for (const auto& O:Q.Nearby)
			if (!Seen.Contains(O.StableID)) { Seen.Add(O.StableID); Hits.Add(Records.FindChecked(O.StableID)); }
	}
	return true;
}

void AWDGroundCoverGenerator::ClearInstances(UPCGComponent*)
{
	bReady=false; bRequested=false; bAutoRestore=false;
	if (AutoRestoreHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutoRestoreHandle);
		AutoRestoreHandle.Reset();
	}
	Index.Reset(); Records.Reset();
	TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(this);
	for (auto* Part:Parts) if (Part->ComponentHasTag(WDCover::Tag)) Part->DestroyComponent();
	Status=TEXT("Empty");
}

void AWDGroundCoverGenerator::CleanupCover()
{
	if (PCGComponent->IsGenerating()) PCGComponent->CancelGeneration();
	PCGComponent->CleanupLocalImmediate(true,true);
	ClearInstances(nullptr);
}

void AWDGroundCoverGenerator::CancelCover()
{
	if (!bRequested && !PCGComponent->IsGenerating()) return;
	CleanupCover();
	Status=TEXT("Cancelled");
}

void AWDGroundCoverGenerator::GenerateCover()
{
	if (PCGComponent->IsGenerating()) return;
	auto* Graph=LoadObject<UPCGGraph>(nullptr,TEXT("/Game/VoxelIsles/WorldDecoration/GroundCover/PCG_GroundCover.PCG_GroundCover"));
	// Validate the request before retiring the last usable publication.
	// Test the sampled XY boundary used by placement, including curved segments.
	auto Invalid=[this](AActor* A)
	{
		TArray<FVector2D> P;
		if (!IsValid(A) || A->GetWorld()!=GetWorld() || !WDCover::Polygon(A,P)) return true;
		double Area=0;
		for (int32 I=0;I<P.Num();++I)
		{
			const auto& U=P[I];
			const auto& V=P[(I+1)%P.Num()];
			if (U.ContainsNaN() || U.Equals(V,.001)) return true;
			Area+=U^V;
			for (int32 J=I+2;J<P.Num();++J)
			{
				if (!I && J==P.Num()-1) continue;
				const auto& X=P[J];
				const auto& Y=P[(J+1)%P.Num()];
				if (U.Equals(X,.001) || ((((V-U)^(X-U))*((V-U)^(Y-U)))<0 &&
					(((Y-X)^(U-X))*((Y-X)^(V-X)))<0)) return true;
			}
		}
		return FMath::Abs(Area)<.01;
	};
	if ((MainSpline && Invalid(MainSpline)) ||
		Zones.ContainsByPredicate([&](const FWDCoverZone& Zone){return Invalid(Zone.Spline);}))
	{
		Status=TEXT("Invalid closed spline: use a simple loop with distinct points and nonzero area");
		return;
	}
	if (!Graph || !Resources || !Sources(true)) { Status=TEXT("Waiting for catalog, terrain, ocean, forest and rock publication"); return; }
	CleanupCover();
	if (PCGComponent->GetGraph()!=Graph) PCGComponent->SetGraph(Graph);
	PCGComponent->OnPCGGraphCleanedDelegate.RemoveAll(this);
	PCGComponent->OnPCGGraphCleanedDelegate.AddUObject(this,&AWDGroundCoverGenerator::ClearInstances);
	Status=TEXT("Generating"); bRequested=true;
	PCGComponent->Generate(true);
	// PCG may cancel before the graph element is ever called (e.g. a catalog edit).
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,[this](float)
	{
		if (!bRequested) return false;
		if (Resources && Sources(false) && PCGComponent->IsGenerating()) return true;
		bRequested=false;
		Status=TEXT("Generation interrupted; check dependencies and generate again");
		return false;
	}),.5f);
}

void AWDGroundCoverGenerator::ExecuteCover()
{
	if (!bRequested) return;
	bRequested=false;
	Status=TEXT("Dependency invalidated; generate again");
	if (!Resources || !Sources(false)) return;
	const double Start=FPlatformTime::Seconds();
	auto P=Terrain.Pin();
	double Z;
	auto* Ocean=WDTerrain::ResolveOcean(GetWorld(),TerrainVolumeActorName,PCGComponent,Z);
	if (!Ocean || !P) return;
	TArray<FVector2D> Main;
	auto Local=Zones;
	Local.StableSort([](const auto& A,const auto& B){return A.Priority<B.Priority;});
	TArray<TArray<FVector2D>> Polys;
	Status=TEXT("Invalid closed spline");
	if (MainSpline && !WDCover::Polygon(MainSpline,Main)) return;
	for (auto& A:Local) if (!WDCover::Polygon(A.Spline,Polys.AddDefaulted_GetRef())) return;

	const float Block=P->GetBlockSizeCm(), Span=Block*P->GetGridSize();
	const FVector2D Origin(P->GetGridMinWorld());
	const int N=FMath::CeilToInt(Span/500.f);
	const float Cell=Span/N;
	TArray<FVector2D> Centers;
	for (int Y=0;Y<N;Y++) for (int X=0;X<N;X++) Centers.Add(Origin+FVector2D(X+.5,Y+.5)*Cell);
	TArray<FWDInfluenceQuery> Habitat;
	TArray<FWDRockQuery> Stone;
	Status=TEXT("Invalid upstream batch");
	if (!Trees->QueryForestBatch(Centers,Cell,0,Habitat) || Habitat.Num()!=Centers.Num()) return;
	TArray<FVector2D> Whole={Origin+FVector2D(Span*.5)};
	if (!Rocks->QueryRockBatch(Whole,Span*.75f,0,Stone) || Stone.Num()!=1) return;
	FWDEcoIndex Upstream;
	TSet<uint64> Seen;
	for (auto& H:Habitat)
	{
		for (const auto& T:H.Nearby)
		{
			if (Seen.Contains(T.StableID)) continue;
			Seen.Add(T.StableID);
			FWDEcoObstacle O;
			O.Transform=T.TreeTransform; O.OccupancyRadiusCm=T.TreeOccupancy; O.StableID=T.StableID;
			Upstream.Add(O);
		}
		H.Nearby.Reset();
	}
	Seen.Reset();
	for (const auto& R:Stone[0].Nearby)
	{
		if (Seen.Contains(R.StableID)) continue;
		Seen.Add(R.StableID);
		FWDEcoObstacle O;
		O.Kind=EWDVegetationKind::Rock; O.Transform=R.RockTransform; O.StableID=R.StableID;
		O.OccupancyRadiusCm=R.RockOccupancy; O.Bounds=R.RockBounds;
		Upstream.Add(O);
	}
	TArray<FWDEcoObstacle> Flat;
	Upstream.ExportObstacles(Flat);
	struct FTile { TArray<WDSpace::FWDObstacle> All,Rock; };
	TArray<FTile> Tiles;
	Tiles.SetNum(Centers.Num());
	auto CellOf=[&](double V){return FMath::Clamp(FMath::FloorToInt(V/Cell),0,N-1);};
	for (auto& O:Flat)
	{
		const FVector2D C(O.Transform.GetLocation()), D=C-Origin;
		const float Reach=O.OccupancyRadiusCm+600;
		for (int Y=CellOf(D.Y-Reach);Y<=CellOf(D.Y+Reach);Y++)
		for (int X=CellOf(D.X-Reach);X<=CellOf(D.X+Reach);X++)
		{
			auto& Tile=Tiles[Y*N+X];
			Tile.All.Add({C,O.OccupancyRadiusCm});
			if (O.Kind==EWDVegetationKind::Rock) Tile.Rock.Add({C,O.OccupancyRadiusCm});
		}
	}
	FWDSpatialHash Occupied(125);
	int Counts[3]={};
	int Dry=0,Hab=0,Overlap=0,Unsupported=0;
	auto Layer=[&](int K,const FWDCoverBranch& B,const TArray<TObjectPtr<UStaticMesh>>& Meshes)
	{
		float Total=0,SandTotal=0;
		TArray<float> Cdf,SandCdf;
		TArray<TArray<FTransform>> Groups;
		Groups.SetNum(Meshes.Num());
		for (int I=0;I<Meshes.Num();I++)
		{
			if (Meshes[I])
			{
				Total+=B.Weights.IsValidIndex(I)? FMath::Max(0.f,B.Weights[I]):1.f;
				SandTotal+=WDCover::SandWeight(B,Meshes[I],I);
			}
			Cdf.Add(Total);
			SandCdf.Add(SandTotal);
		}
		if (Total<=0 || Density<=0 || B.Density<=0) return;
		const int StreamSeed=WDUtilities::StableHash(Seed,B.Seed,K);
		for (int I=0;I<B.Samples && I<500000 && Counts[K]<B.Budget && Records.Num()<FMath::Min(Limit,200000);I++)
		{
			FRandomStream Rand(WDUtilities::StableHash(StreamSeed,I));
			FVector2D XY=Origin+FVector2D(Rand.FRand(),Rand.FRand())*Span;
			if (Rand.FRand()<B.Clusters)
			{
				FRandomStream Patch(WDUtilities::StableHash(StreamSeed,I/16,77));
				const FVector2D Center=Origin+FVector2D(Patch.FRand(),Patch.FRand())*Span;
				XY=WDCluster::SampleEllipse(Center,B.Radius,B.Radius*.64f,Patch.FRand()*360,Rand);
			}
			XY=FMath::Lerp(XY,Origin+FVector2D(WDPlacement::SnapCenter(FVector(XY-Origin,0),Block)),double(Grid));
			if (Main.Num() && !WDRegion::Contains(Main,XY)) continue;
			FVector L(XY,0);
			FWDTerrainSample S;
			if (!WDTerrain::Sample(*P,L,Block*3,S,TOptional<double>(Z)) || !S.DryLandOnly()) { ++Dry; continue; }
			const int J=CellOf(XY.X-Origin.X)+N*CellOf(XY.Y-Origin.Y);
			const auto& Tile=Tiles[J];
			const bool Forest=Habitat[J].ForestRegion || Habitat[J].CanopyCoverage;
			const bool Edge=WDSpace::NearestDistance(Tile.Rock,XY)<250;
			const auto& E=Environment;
			const bool bSand=P->GetTerrainType(S.Grid.X,S.Grid.Y)==EIslandBlockType::Sand;
			const float Noise=WDDistribution::Noise01(XY,2.6f);
			float D=FMath::Clamp((Noise-.24f)*2.f,0.f,1.f);
			D*=Forest ? E.Forest*(K==2?.52f:1.5f) : E.Plains*(K==2?1.f:.48f);
			if (Edge) D*=E.RockEdge*(K==2?.55f:1.4f);
			if (bSand)
			{
				float SandDensity=E.Beach*B.SandDensity;
				if (E.SandEdgeCells>0)
				{
					const float SandRatio=WDCover::SandRatioAround(*P,S.Grid,FMath::RoundToInt(E.SandEdgeCells));
					SandDensity=FMath::Lerp(SandDensity,1.f,1.f-SandRatio);
				}
				D*=SandDensity;
			}
			D*=FMath::Lerp(E.Coast,1.f,FMath::Clamp(S.CoastCells/FMath::Max(1.f,E.CoastDistance),0.f,1.f));
			D*=FMath::Lerp(1.f,E.Elevation,FMath::Clamp(S.HeightCm/3000,0.f,1.f));
			D*=FMath::Lerp(1.f,E.Slope,FMath::Clamp(S.SlopeRatio/.6f,0.f,1.f));
			for (int A=0;A<Local.Num();A++)
			{
				if (!WDRegion::Contains(Polys[A],XY)) continue;
				const auto& Zone=Local[A];
				const float W=Zone.Falloff>0?WDRegion::EdgeWeight(Polys[A],Zone.Falloff,XY):1.f;
				switch (Zone.Mode)
				{
					case EWDCoverMode::Add: D+=Zone.Amount*W; break;
					case EWDCoverMode::Reduce: D=FMath::Max(0.f,D-Zone.Amount*W); break;
					case EWDCoverMode::Replace: D=FMath::Lerp(D,Zone.Amount,W); break;
					case EWDCoverMode::Exclude: D*=1-W; break;
				}
			}
			D=FMath::Clamp(D*Density*B.Density,0.f,1.f);
			if (Rand.FRand()>=D) { ++Hab; continue; }
			int M=0;
			if (bSand)
			{
				if (SandTotal<=0) { ++Hab; continue; }
				const float Pick=Rand.FRand()*SandTotal;
				while (M<SandCdf.Num() && Pick>=SandCdf[M]) ++M;
			}
			else
			{
				const float Pick=Rand.FRand()*Total;
				while (M<Cdf.Num() && Pick>=Cdf[M]) ++M;
			}
			if (!Meshes.IsValidIndex(M) || !Meshes[M]) continue;
			const auto Box=Meshes[M]->GetBoundingBox();
			const float Scale=WDSpace::AdaptScale(Size*B.Size*Rand.FRandRange(1-Variation,1+Variation),
				WDSpace::NearestDistance(Tile.All,XY),0,200,.78f,1);
			const float Radius=FMath::Max(1.f,float(Box.GetExtent().Size2D())*Scale);
			if (Radius+Avoidance>600 || !WDSpace::IsOpen(Tile.All,XY,Radius+Avoidance) ||
				Occupied.Overlaps(XY,FMath::Max(Radius,B.Spacing*.5f),0,1,0,1)) { ++Overlap; continue; }
			L.Z=S.SurfaceWorldZ();
			if (WDCover::ProbeSpread(*P,L,Radius,Support)>Support || !WDTerrain::IsDryRoot(*P,Z,L,Radius))
				{ ++Unsupported; continue; }
			const FQuat Q(FRotator(0,Rand.FRand()*Yaw,0));
			L.Z-=FMath::Min(double(Sink),Box.GetSize().Z*Scale*.1);
			const FVector Pivot(Box.GetCenter().X,Box.GetCenter().Y,Box.Min.Z);
			const FTransform T(Q,L-Q.RotateVector(Pivot*Scale),FVector(Scale));
			Groups[M].Add(T);
			Occupied.Add({XY,FMath::Max(Radius,B.Spacing*.5f),0,3-K});
			FWDEcoObstacle O;
			O.Transform=T; O.Bounds=Box.TransformBy(T); O.HeightCm=O.Bounds.GetSize().Z;
			O.OccupancyRadiusCm=Radius; O.Type=K; O.Priority=3-K;
			O.Kind=K==0?EWDVegetationKind::Decoration:K==1?EWDVegetationKind::Flower:EWDVegetationKind::Grass;
			O.StableID=(uint64(StreamSeed)<<32)|(uint64(K)<<28)|uint64(I);
			Records.Add(O.StableID,FWDCoverRecord{O,D,Meshes[M]->GetFName()});
			O.Transform.SetLocation(L);
			Index.Add(O);
			if (Counts[K]++<400)
			{
				if (bOccupancy) DrawDebugSphere(GetWorld(),L,Radius,8,FColor::Yellow,false,10);
				if (bRegions) DrawDebugPoint(GetWorld(),L+FVector(0,0,60),8,Edge?FColor::Red:Forest?FColor::Green:FColor::White,false,10);
				if (bShowDensity) DrawDebugLine(GetWorld(),L,L+FVector(0,0,200*D),FColor::Cyan,false,10);
			}
		}
		for (int M=0;M<Groups.Num();M++)
		{
			if (Groups[M].IsEmpty()) continue;
			auto* Part=NewObject<UInstancedStaticMeshComponent>(this);
			Part->ComponentTags.Add(WDCover::Tag);
			Part->ComponentTags.Add(FName(*FString::FromInt(K)));
			Part->SetupAttachment(GetRootComponent());
			Part->SetStaticMesh(Meshes[M]); Part->SetCastShadow(bShadows);
			for (int Slot=0;Slot<Part->GetNumMaterials();++Slot)
				if (auto* Source=Part->GetMaterial(Slot))
					if (auto Override=Resources->Palettes.FindRef(Source->GetFName()))
						Part->SetMaterial(Slot,Override);
			Part->SetCollisionEnabled(K==0 && bDecorationCollision?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
			Part->SetCanEverAffectNavigation(false);
			Part->SetForcedLodModel(FMath::Clamp(ForcedLOD,0,Meshes[M]->GetNumLODs()));
			Part->SetCullDistances(Cull*8/10,Cull);
			AddInstanceComponent(Part);
			Part->RegisterComponent();
			Part->AddInstances(Groups[M],false,true,false);
		}
	};
	if (bDecoration) Layer(0,Decoration,Resources->Decoration);
	if (bFlower) Layer(1,Flower,Resources->Flower);
	if (bGrass) Layer(2,Grass,Resources->Grass);
	if (!Sources(false)) { ClearInstances(nullptr); return; }
	if (HasAnyFlags(RF_Transient) && ActorHasTag("IslandToolkitDraft"))
	{
		Status=TEXT("Preview complete");
		return;
	}
	SetActorHiddenInGame(false);
	++GenerationVersion;
	bReady=true;
	if (GetWorld()->IsGameWorld())
		UE_LOG(LogTemp,Display,TEXT("Island runtime %s: %d cover records, current=%d"),*GetWorld()->GetName(),Records.Num(),IsCoverCurrent());
	// Editor worlds do not reliably tick actor timers. Retire this watch on replacement.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,[this,Version=GenerationVersion](float)
	{
		if (!bReady || Version!=GenerationVersion || !GetWorld()) return false;
		if (IsCoverCurrent()) return true;
		// A water preview invalidates queries, but keep the last visual until commit.
		const auto Provider=WDTerrain::Resolve(GetWorld(),TerrainVolumeActorName,PCGComponent);
		double LiveZ=0;
		if (Provider && Provider==Terrain.Pin() && Provider->GetVersion()==TerrainVersion &&
			Trees.IsValid() && Rocks.IsValid() && Resources &&
			WDTerrain::ResolveOcean(GetWorld(),TerrainVolumeActorName,PCGComponent,LiveZ) &&
			!FMath::IsNearlyEqual(Water,LiveZ,0.01))
		{
			if (!UpstreamReady()) return true;
		}
		ClearInstances(nullptr);
		ArmAutoRestore();
		return false;
	}),1.f);
	Status=FString::Printf(TEXT("Published %d/%d/%d; %d obstacles; %.2f ms"),Counts[0],Counts[1],Counts[2],Flat.Num(),1000*(FPlatformTime::Seconds()-Start));
	UE_LOG(LogTemp,Display,TEXT("WD007 %s"),*Status);
	if (bRejections) UE_LOG(LogTemp,Display,TEXT("WD007 water/grid=%d habitat=%d overlap=%d support=%d"),Dry,Hab,Overlap,Unsupported);
}
