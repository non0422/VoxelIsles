#include "IslandChunkMesh.h"
#include "Async/ParallelFor.h"

#include "IslandHeightfield.h"
#include "PCGContext.h"
#include "PCGManagedResource.h"
#include "PCGManagedResourceContainer.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Actor.h"
#include "RenderingThread.h"

namespace
{
	struct FSection
	{
		TArray<FVector> Positions, Normals;
		TArray<int32> Indices;
		TArray<FVector2D> UV;
		TArray<FProcMeshTangent> Tangents;

		void AddFace(FVector Center, FVector Normal, int32 Width=1, int32 Height=1)
		{
			// U increases rightwards and V downwards when viewed from outside.
			const FVector U = Normal.Z ? FVector::ForwardVector : FVector::CrossProduct(FVector::UpVector, Normal);
			const FVector V = Normal.Z ? -Normal.Z * FVector::RightVector : -FVector::UpVector;
			Center += 50 * Normal;
			const int32 Base = Positions.Num();
			for (const FVector2D Corner : {FVector2D(0,0), FVector2D(1,0), FVector2D(1,1), FVector2D(0,1)})
			{
				Positions.Add(Center + 100 * ((Corner.X - 0.5) * Width * U + (Corner.Y - 0.5) * Height * V));
				Normals.Add(Normal);
				UV.Emplace(Corner.X*Width,Corner.Y*Height);
				Tangents.Emplace(U, true);
			}
			Indices.Append({Base, Base+1, Base+2, Base, Base+2, Base+3});
		}
	};
}

bool UIslandManagedChunkList::Release(bool bHardRelease, TSet<TSoftObjectPtr<AActor>>& OutActorsToDelete)
{
	// Free each chunk's mesh-section CPU data and collision BEFORE the components are
	// marked garbage. This fixes the FIX01 leak: repeated Generate destroyed the old
	// 161 PMCs (MarkAsGarbage) but GC did not promptly reclaim them, so each retained
	// ~2.7MB of vertex/index/collision data. Clearing here leaves only an empty shell.
	for (TSoftObjectPtr<UActorComponent>& Comp : GeneratedComponents)
	{
		if (UProceduralMeshComponent* PMC = Cast<UProceduralMeshComponent>(Comp.Get()))
		{
			PMC->bUseComplexAsSimpleCollision = false;
			PMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			PMC->ClearAllMeshSections();
		}
	}
	const bool bResult = Super::Release(bHardRelease, OutActorsToDelete);
	// After DestroyComponent (inside Super::Release) the old components' render state
	// destruction is deferred to the render thread. Flush it so the deferred destroy
	// tasks release their scene-proxy/RHI references, letting GC actually collect the
	// garbage components instead of accumulating them round after round.
	FlushRenderingCommands();
	return bResult;
}

bool BuildIslandChunks(FPCGContext& Context, const FIslandHeightfield& Field, const FVector& Origin, int32 BeachHeight, int32 ChunkSize, bool bGenerateCollision, const TSoftObjectPtr<UMaterialInterface>& GrassDirtMaterial, const TSoftObjectPtr<UMaterialInterface>& SandMaterial, float SeaLevelCm)
{
	check(IsInGameThread());
	AActor* Owner = Context.GetTargetActor(nullptr);
	FPCGManagedResourceContainerHelper Container(Context.ExecutionSource.Get());
	UMaterialInterface* Materials[] = {
		GrassDirtMaterial.LoadSynchronous(),
		SandMaterial.LoadSynchronous()
	};
	if (!Owner || !Container.AreResourcesAccessible() || !Materials[0] || !Materials[1])
	{
		return false;
	}

	auto* Managed = NewObject<UIslandManagedChunkList>(Context.ExecutionSource.GetObject());
	Container.AddManagedResource(Managed);
	// Only the audited block materials have a repeating one-tile-per-metre UV contract.
	const bool bTile = Materials[0]->GetPathName()==TEXT("/Game/VoxelIsles/Materials/MI_Block_GrassDirt.MI_Block_GrassDirt") &&
		Materials[1]->GetPathName()==TEXT("/Game/VoxelIsles/Materials/MI_Block_Sand.MI_Block_Sand");
	return BuildIslandGeometry(Owner, Managed, Field, Origin, BeachHeight, ChunkSize, bGenerateCollision, bTile,
		Materials[0], Materials[1], SeaLevelCm);
}

bool BuildIslandGeometry(AActor* Owner, UIslandManagedChunkList* Managed, const FIslandHeightfield& Field,
	const FVector& Origin, int32 BeachHeight, int32 ChunkSize, bool bGenerateCollision, bool bTile,
	UMaterialInterface* Grass, UMaterialInterface* Sand, float SeaLevelCm)
{
	check(IsInGameThread());
	if (!Owner || !Grass || !Sand) return false;
	UMaterialInterface* Materials[] = {Grass, Sand};
	int32 Chunks = 0;
	const int32 N = Field.GetSize();
	ChunkSize = FMath::Clamp(ChunkSize, 1, 128);
	struct FChunkBuffers { FSection Sections[2]; };
	TArray<FChunkBuffers> Row;
	Row.SetNum(FMath::DivideAndRoundUp(N,ChunkSize));
	int64 FaceCount = 0;
#if WITH_DEV_AUTOMATION_TESTS
	const bool bTrace=bGenerateCollision && FParse::Param(FCommandLine::Get(),TEXT("IslandTraceAudit"));
	int32 Rays=0, Errors=0;
#endif
	for (int32 Y0 = 0; Y0 < N; Y0 += ChunkSize)
	{
		// Bound temporary storage to one row. Workers only read the immutable field.
		ParallelFor(Row.Num(),[&](int32 Column)
		{
			const int32 X0=Column*ChunkSize;
			auto& Sections=Row[Column].Sections;
			TArray<int32> Plane;
			if (bTile)
			{
				const int32 W=FMath::Min(N-X0,ChunkSize), D=FMath::Min(N-Y0,ChunkSize);
				Plane.SetNumUninitialized(W*D);
				for (bool Top : {true,false})
				{
					for (int32 I=0;I<W*D;++I)
					{
						const int32 H=Field.GetHeight(X0+I%W,Y0+I/W);
						Plane[I]=H<=0?0:(Top?H:1);
					}
					for (int32 I=0;I<W*D;++I)
					{
						const int32 H=Plane[I];
						if (!H) continue;
						const int32 X=I%W,Y=I/W;
						int32 A=1,B=1;
						while (X+A<W && Plane[I+A]==H) ++A;
						while (Y+B<D)
						{
							int32 J=0;
							while (J<A && Plane[I+B*W+J]==H) ++J;
							if (J<A) break;
							++B;
						}
						for (int32 R=0;R<B;++R)
							FMemory::Memzero(Plane.GetData()+I+R*W,A*sizeof(int32));
						const FVector Center(X+A*.5,Y+B*.5,H-.5);
						Sections[H<=BeachHeight].AddFace(Center*100,Top?FVector::UpVector:-FVector::UpVector,A,B);
					}
				}
			}
			for (int32 Y = Y0; Y < FMath::Min(N, Y0 + ChunkSize); ++Y)
			{
				for (int32 X = X0; X < FMath::Min(N, X0 + ChunkSize); ++X)
				{
					const int32 H = Field.GetHeight(X, Y);
					if (H <= 0) continue;
					auto Face = [&](int32 K, FVector Normal)
					{
						const FVector Center(X-X0+0.5, Y-Y0+0.5, K+0.5);
						Sections[K+1 <= BeachHeight].AddFace(Center * 100, Normal);
					};
					if (!bTile)
					{
						Face(H-1, FVector::UpVector);
						Face(0, -FVector::UpVector);
					}
					for (FIntPoint D : {FIntPoint(1,0), FIntPoint(-1,0), FIntPoint(0,1), FIntPoint(0,-1)})
					{
						const int32 Neighbor = FMath::Max<int32>(0, Field.GetHeight(X+D.X, Y+D.Y));
						for (int32 K = Neighbor; K < H; ++K)
							Face(K, FVector(D.X, D.Y, 0));
					}
				}
			}
		});
		for (int32 X0 = 0; X0 < N; X0 += ChunkSize)
		{
			FChunkBuffers Chunk=MoveTemp(Row[X0/ChunkSize]);
			auto& Sections=Chunk.Sections;
			if (Sections[0].Positions.IsEmpty() && Sections[1].Positions.IsEmpty()) continue;
			FaceCount+=(Sections[0].Indices.Num()+Sections[1].Indices.Num())/6;
			auto* Mesh = NewObject<UProceduralMeshComponent>(Owner);
			Owner->AddInstanceComponent(Mesh);
			// Mark transient so generated chunk geometry is never serialized into the level
			// (prevents the island from being baked into the .umap on save / autosave).
			Mesh->SetFlags(RF_Transient);
			Mesh->SetupAttachment(Owner->GetRootComponent());
			Mesh->SetWorldTransform(FTransform(Origin + FVector(X0*100, Y0*100, SeaLevelCm)));
			Mesh->SetCollisionProfileName(TEXT("BlockAll"));
			Mesh->SetCollisionEnabled(bGenerateCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
			Mesh->bUseComplexAsSimpleCollision = bGenerateCollision;
			for (int32 I = 0; I < 2; ++I)
			{
				const FSection& S = Sections[I];
				if (S.Positions.IsEmpty()) continue;
				Mesh->SetMaterial(I, Materials[I]);
				// Defer the first triangle soup until the second section's synchronous
				// UpdateCollision. Never retain a section pointer across array growth.
				const bool Defer=bGenerateCollision && I==0 && !Sections[1].Positions.IsEmpty();
				Mesh->CreateMeshSection(I, S.Positions, S.Indices, S.Normals, S.UV, {}, S.Tangents, bGenerateCollision && !Defer);
				if(Defer) Mesh->GetProcMeshSection(I)->bEnableCollision=true;
			}
			Mesh->RegisterComponent();
#if WITH_DEV_AUTOMATION_TESTS
			if (bTrace)
			{
				for (int32 Y=Y0;Y<FMath::Min(N,Y0+ChunkSize);++Y)
				for (int32 X=X0;X<FMath::Min(N,X0+ChunkSize);++X)
				{
					const int32 H=Field.GetHeight(X,Y);
					const FVector Base=Origin+FVector(X*100+47,Y*100+54,SeaLevelCm);
					FHitResult Hit;
					bool Found=Mesh->LineTraceComponent(Hit,Base+FVector(0,0,(FMath::Max(H,0)+1)*100),
						Base-FVector(0,0,100),FCollisionQueryParams(NAME_None,true));
					++Rays;
					if (Found!=(H>0) || (Found && !FMath::IsNearlyEqual(Hit.ImpactPoint.Z,Base.Z+100*H,.1))) ++Errors;
				}
			}
#endif
			if (Managed) Managed->GeneratedComponents.Add(Mesh);
			++Chunks;
		}
	}
#if WITH_DEV_AUTOMATION_TESTS
	if (bTrace) UE_LOG(LogTemp,Display,TEXT("IslandTraceAudit rays=%d errors=%d"),Rays,Errors);
#endif
	UE_LOG(LogTemp, Display, TEXT("C5 %s: chunks=%d quads=%lld triangles=%lld"), Managed ? TEXT("hidden-face terrain") : TEXT("draft"), Chunks, FaceCount, FaceCount*2);
	return true;
}

bool BuildPreviewMesh(FPCGContext& Context, const FIslandHeightfield& Field, const FVector& Origin, int32 BeachHeight, float SeaLevelCm, UMaterialInterface* PreviewMaterial, int32 SampleStep)
{
	check(IsInGameThread());
	AActor* Owner = Context.GetTargetActor(nullptr);
	FPCGManagedResourceContainerHelper Container(Context.ExecutionSource.Get());
	if (!Owner || !Container.AreResourcesAccessible())
	{
		return false;
	}

	auto* Managed = NewObject<UIslandManagedChunkList>(Context.ExecutionSource.GetObject());
	Container.AddManagedResource(Managed);
	const int32 N = Field.GetSize();
	SampleStep = FMath::Clamp(SampleStep, 1, N);

	// Sample grid: full map range, decimated by SampleStep. Always includes the last column.
	TArray<int32> Xs, Ys;
	for (int32 X = 0; X < N; X += SampleStep) { Xs.Add(X); }
	if (Xs.Last() != N - 1) { Xs.Add(N - 1); }
	for (int32 Y = 0; Y < N; Y += SampleStep) { Ys.Add(Y); }
	if (Ys.Last() != N - 1) { Ys.Add(N - 1); }
	const int32 GX = Xs.Num();
	const int32 GY = Ys.Num();

	const FColor GrassColor(96, 160, 64);
	const FColor SandColor(224, 224, 160);
	const FColor SeaColor(40, 90, 160);

	TArray<FVector> Vertices;
	TArray<int32> Indices;
	TArray<FVector> Normals;
	TArray<FVector2D> UV;
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Vertices.Reserve(GX * GY);
	Normals.Reserve(GX * GY);
	UV.Reserve(GX * GY);
	Colors.Reserve(GX * GY);
	Tangents.Reserve(GX * GY);

	for (int32 J = 0; J < GY; ++J)
	{
		for (int32 I = 0; I < GX; ++I)
		{
			const int32 X = Xs[I];
			const int32 Y = Ys[J];
			const int32 H = Field.GetHeight(X, Y);
			const float Hm = H > 0 ? static_cast<float>(H) : 0.0f; // sea columns flatten to the sea-level plane
			Vertices.Add(FVector(static_cast<float>(X) + 0.5f, static_cast<float>(Y) + 0.5f, Hm) * 100.0f);
			Normals.Add(FVector::UpVector);
			UV.Add(FVector2D(static_cast<float>(X) / N, static_cast<float>(Y) / N));
			if (H <= 0) { Colors.Add(SeaColor); }
			else { Colors.Add(H <= BeachHeight ? SandColor : GrassColor); }
			Tangents.Emplace(FVector::ForwardVector, true);
		}
	}

	Indices.Reserve((GX - 1) * (GY - 1) * 6);
	for (int32 J = 0; J < GY - 1; ++J)
	{
		for (int32 I = 0; I < GX - 1; ++I)
		{
			const int32 A = J * GX + I;      // (I,   J)   bottom-left
			const int32 B = A + 1;           // (I+1, J)   bottom-right
			const int32 C = A + GX;          // (I,   J+1) top-left
			const int32 D = C + 1;           // (I+1, J+1) top-right
			Indices.Append({ A, B, D, A, D, C }); // winding matches FSection::AddFace
		}
	}

	auto* Mesh = NewObject<UProceduralMeshComponent>(Owner);
	Owner->AddInstanceComponent(Mesh);
	Mesh->SetFlags(RF_Transient);
	Mesh->SetupAttachment(Owner->GetRootComponent());
	Mesh->SetWorldTransform(FTransform(Origin + FVector(0.0f, 0.0f, SeaLevelCm)));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->bUseComplexAsSimpleCollision = false;
	if (PreviewMaterial)
	{
		Mesh->SetMaterial(0, PreviewMaterial);
	}
	Mesh->CreateMeshSection(0, Vertices, Indices, Normals, UV, Colors, Tangents, /*bCreateCollision*/ false);
	Mesh->RegisterComponent();
	Managed->GeneratedComponents.Add(Mesh);

	UE_LOG(LogTemp, Display, TEXT("C5 preview terrain: samples=%dx%d quads=%d triangles=%d"), GX, GY, (GX - 1) * (GY - 1), (GX - 1) * (GY - 1) * 2);
	return true;
}
