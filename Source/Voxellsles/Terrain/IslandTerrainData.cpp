// Copyright VoxelIsles. All Rights Reserved.

#include "IslandTerrainData.h"
#include "PCGComponent.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGIslandGenerator.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

namespace
{
	// VOX-008: resolves the graph's user parameters (the actual editable values in the
	// PCG Volume's Graph Parameters) on top of the node's serialized defaults. PCG applies
	// these overrides at execution time for properties marked PCG_Overridable, so the
	// Dirty check must use the same effective values.
	static bool ReadGraphInt(const FInstancedPropertyBag& Bag, FName Name, int32& Out)
	{
		auto Value = Bag.GetValueInt32(Name);
		if (!Value.HasValue()) return false;
		Out = Value.GetValue();
		return true;
	}

	static bool ReadGraphFloat(const FInstancedPropertyBag& Bag, FName Name, float& Out)
	{
		auto Value = Bag.GetValueFloat(Name);
		if (!Value.HasValue()) return false;
		Out = Value.GetValue();
		return true;
	}

	static bool ReadGraphBool(const FInstancedPropertyBag& Bag, FName Name, bool& Out)
	{
		auto Value = Bag.GetValueBool(Name);
		if (!Value.HasValue()) return false;
		Out = Value.GetValue();
		return true;
	}

	static void ApplyGraphOverrides(const UPCGGraphInterface* Graph, FIslandTerrainSettings& Out)
	{
		const FInstancedPropertyBag* Bag = Graph ? Graph->GetUserParametersStruct() : nullptr;
		if (!Bag || !Bag->IsValid()) return;
		auto& Shape = Out.Shape;
		ReadGraphInt(*Bag, TEXT("IslandSeed"), Shape.Seed);
		ReadGraphInt(*Bag, TEXT("HeightCap"), Shape.HeightCap);
		ReadGraphFloat(*Bag, TEXT("HeightScale"), Shape.HeightScale);
		ReadGraphFloat(*Bag, TEXT("NoiseScale"), Shape.NoiseScale);
		ReadGraphFloat(*Bag, TEXT("MountainStrength"), Shape.MountainStrength);
		ReadGraphFloat(*Bag, TEXT("HillStrength"), Shape.HillStrength);
		ReadGraphFloat(*Bag, TEXT("LowlandHeight"), Shape.LowlandHeight);
		ReadGraphFloat(*Bag, TEXT("TerrainSmoothness"), Shape.TerrainSmoothness);
		ReadGraphFloat(*Bag, TEXT("CoastRoughness"), Shape.CoastRoughness);
		ReadGraphFloat(*Bag, TEXT("IslandFalloff"), Shape.IslandFalloff);
		ReadGraphFloat(*Bag, TEXT("SeaLevel"), Out.SeaLevel);
		ReadGraphInt(*Bag, TEXT("BeachHeightThreshold"), Out.BeachHeightThreshold);
		ReadGraphInt(*Bag, TEXT("ChunkSizeBlocks"), Out.ChunkSizeBlocks);
		ReadGraphBool(*Bag, TEXT("bGenerateCollision"), Out.bGenerateCollision);
		ReadGraphBool(*Bag, TEXT("bUseHiddenFaceChunks"), Out.bUseHiddenFaceChunks);
		ReadGraphBool(*Bag, TEXT("bPreviewMode"), Out.bPreviewMode);
		ReadGraphFloat(*Bag, TEXT("BlockSizeCm"), Shape.BlockSizeCm);
		if (auto Material = Bag->GetValueSerializedString(TEXT("GrassDirtMaterial")); Material.HasValue())
		{
			Out.GrassDirtMaterial = FSoftObjectPath(Material.GetValue());
		}
		if (auto Material = Bag->GetValueSerializedString(TEXT("SandMaterial")); Material.HasValue())
		{
			Out.SandMaterial = FSoftObjectPath(Material.GetValue());
		}
	}

	// VOX-008: compares authoring state that can change the published terrain data or
	// its query semantics. The volume's Z extent is deliberately excluded: the
	// heightfield is 2D, so a taller PCG volume does not change the terrain.
	bool TerrainSettingsEquivalent(const FIslandTerrainSettings& A, const FIslandTerrainSettings& B)
	{
		if (!(A.Shape == B.Shape)) return false;
		if (A.SeaLevel != B.SeaLevel || A.BeachHeightThreshold != B.BeachHeightThreshold) return false;
		if (A.bUseHiddenFaceChunks != B.bUseHiddenFaceChunks || A.bPreviewMode != B.bPreviewMode) return false;
		if (A.bGenerateCollision != B.bGenerateCollision || A.ChunkSizeBlocks != B.ChunkSizeBlocks) return false;
		if (A.bUseFixedHeightfield != B.bUseFixedHeightfield) return false;
		if (A.FixedHeightfieldSize != B.FixedHeightfieldSize) return false;
		if (!A.FixedHeightfieldPath.Equals(B.FixedHeightfieldPath, ESearchCase::CaseSensitive)) return false;
		if (A.GrassDirtMaterial != B.GrassDirtMaterial || A.SandMaterial != B.SandMaterial) return false;

		const FVector SizeA = A.Bounds.GetSize();
		const FVector SizeB = B.Bounds.GetSize();
		return A.Bounds.Min.Equals(B.Bounds.Min, 0.5)
			&& FMath::IsNearlyEqual(SizeA.X, SizeB.X, 0.5)
			&& FMath::IsNearlyEqual(SizeA.Y, SizeB.Y, 0.5);
	}

	// 1D squared Euclidean distance transform (Felzenszwalb-Huttenlocher), in place.
	// Mirrors the EDT used by FIslandHeightfield::GenerateC5 so coast distances are
	// exact Euclidean grid distances (not a Manhattan approximation).
	void EDT1D(TArray<float>& F, int32 N)
	{
		TArray<int32> V;
		TArray<float> Z;
		V.SetNum(N);
		Z.SetNum(N + 1);

		int32 K = 0;
		V[0] = 0;
		Z[0] = -1e30f;
		Z[1] = 1e30f;
		for (int32 Q = 1; Q < N; ++Q)
		{
			float S;
			for (;;)
			{
				S = ((F[Q] + (float)Q * (float)Q) - (F[V[K]] + (float)V[K] * (float)V[K])) / (2.0f * Q - 2.0f * V[K]);
				if (S <= Z[K])
				{
					--K;
				}
				else
				{
					break;
				}
			}
			++K;
			V[K] = Q;
			Z[K] = S;
			Z[K + 1] = 1e30f;
		}

		K = 0;
		for (int32 Q = 0; Q < N; ++Q)
		{
			while (Z[K + 1] < (float)Q)
			{
				++K;
			}
			const float D = (float)(Q - V[K]);
			F[Q] = D * D + F[V[K]];
		}
	}

	// Exact 2D Euclidean distance transform of a binary mask (true = feature).
	void EDT2D(const TArray<uint8>& Mask, int32 N, TArray<float>& OutDist)
	{
		OutDist.SetNumUninitialized(N * N);
		const float INF = 1e30f;
		for (int32 I = 0; I < N * N; ++I)
		{
			OutDist[I] = Mask[I] ? 0.0f : INF;
		}

		TArray<float> Line;
		Line.SetNum(N);

		for (int32 X = 0; X < N; ++X)
		{
			for (int32 Y = 0; Y < N; ++Y)
			{
				Line[Y] = OutDist[Y * N + X];
			}
			EDT1D(Line, N);
			for (int32 Y = 0; Y < N; ++Y)
			{
				OutDist[Y * N + X] = Line[Y];
			}
		}
		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				Line[X] = OutDist[Y * N + X];
			}
			EDT1D(Line, N);
			for (int32 X = 0; X < N; ++X)
			{
				OutDist[Y * N + X] = Line[X];
			}
		}

		for (int32 I = 0; I < N * N; ++I)
		{
			OutDist[I] = FMath::Sqrt(OutDist[I]);
		}
	}
} // namespace

FIslandTerrainDataProvider::FIslandTerrainDataProvider(TSharedRef<const FIslandHeightfield> Samples,
	const FIslandTerrainSettings& Settings, int64 Revision)
	: Heightfield(MoveTemp(Samples)), EffectiveSettings(Settings), GridMinWorld(Settings.Bounds.Min),
	BlockSizeCm(Settings.Shape.BlockSizeCm), SeaLevelCm(Settings.SeaLevel * 100.f),
	BeachHeightThreshold(Settings.BeachHeightThreshold), Seed(Settings.Shape.Seed), Version(Revision)
{}
FIntPoint FIslandTerrainDataProvider::WorldToGrid(const FVector& World) const
{
	if (!IsValid())
	{
		return FIntPoint(0, 0);
	}

	const int32 X = FMath::FloorToInt((World.X - GridMinWorld.X) / BlockSizeCm);
	const int32 Y = FMath::FloorToInt((World.Y - GridMinWorld.Y) / BlockSizeCm);
	const int32 N = Heightfield->GetSize();
	return FIntPoint(FMath::Clamp(X, 0, N - 1), FMath::Clamp(Y, 0, N - 1));
}

FVector FIslandTerrainDataProvider::GridToWorld(const FIntPoint& Grid, float HeightCm) const
{
	return FVector(
		GridMinWorld.X + (static_cast<float>(Grid.X) + 0.5f) * BlockSizeCm,
		GridMinWorld.Y + (static_cast<float>(Grid.Y) + 0.5f) * BlockSizeCm,
		GridMinWorld.Z + SeaLevelCm + HeightCm);
}

FBox FIslandTerrainDataProvider::GetTerrainBounds() const
{
	if (!IsValid())
	{
		return FBox(ForceInit);
	}

	const int32 N = Heightfield->GetSize();
	const float MaxHeightCm = static_cast<float>(Heightfield->GetMaxHeight()) * BlockSizeCm;

	const FVector Min = GridMinWorld;
	FVector Max = GridMinWorld;
	Max.X += static_cast<float>(N) * BlockSizeCm;
	Max.Y += static_cast<float>(N) * BlockSizeCm;
	Max.Z += SeaLevelCm + MaxHeightCm;

	return FBox(Min, Max);
}

FVector2D FIslandTerrainDataProvider::ComputeGradient(int32 X, int32 Y) const
{
	const int32 N = Heightfield->GetSize();

	const int32 Xm = FMath::Clamp(X - 1, 0, N - 1);
	const int32 Xp = FMath::Clamp(X + 1, 0, N - 1);
	const int32 Ym = FMath::Clamp(Y - 1, 0, N - 1);
	const int32 Yp = FMath::Clamp(Y + 1, 0, N - 1);

	// One-sided at the border, central elsewhere. Heights are metres per 1 m cell,
	// so the gradient is dimensionless (rise / run).
	const float DHx = static_cast<float>(Heightfield->GetHeight(Xp, Y)) - static_cast<float>(Heightfield->GetHeight(Xm, Y));
	const float DHy = static_cast<float>(Heightfield->GetHeight(X, Yp)) - static_cast<float>(Heightfield->GetHeight(X, Ym));

	// Divide by the sample span (1 or 2 cells) so the gradient stays a per-cell rate.
	const float SpanX = static_cast<float>(Xp - Xm);
	const float SpanY = static_cast<float>(Yp - Ym);

	return FVector2D(SpanX > 0.0f ? DHx / SpanX : 0.0f, SpanY > 0.0f ? DHy / SpanY : 0.0f);
}

float FIslandTerrainDataProvider::GetHeightAtLocation(const FVector& World) const
{
	if (!IsValid())
	{
		return 0.0f;
	}

	const FIntPoint Grid = WorldToGrid(World);
	return static_cast<float>(Heightfield->GetHeight(Grid.X, Grid.Y)) * BlockSizeCm;
}

float FIslandTerrainDataProvider::GetSlopeAtLocation(const FVector& World) const
{
	if (!IsValid())
	{
		return 0.0f;
	}

	const FIntPoint Grid = WorldToGrid(World);
	const FVector2D Gradient = ComputeGradient(Grid.X, Grid.Y);
	return Gradient.Size();
}

FVector FIslandTerrainDataProvider::GetNormalAtLocation(const FVector& World) const
{
	if (!IsValid())
	{
		return FVector::UpVector;
	}

	const FIntPoint Grid = WorldToGrid(World);
	const FVector2D Gradient = ComputeGradient(Grid.X, Grid.Y);

	FVector Normal(-Gradient.X, -Gradient.Y, 1.0f);
	const float Len = Normal.Size();
	if (Len > SMALL_NUMBER)
	{
		Normal /= Len;
	}
	return Normal;
}

EIslandBlockType FIslandTerrainDataProvider::GetTerrainType(int32 X, int32 Y) const
{
	const int32 H = static_cast<int32>(Heightfield->GetHeight(X, Y));
	if (H <= 0)
	{
		return EIslandBlockType::GrassDirt; // sea column fallback
	}
	// A column is sand when its top block top-face height is at or below the beach threshold.
	return (H <= BeachHeightThreshold) ? EIslandBlockType::Sand : EIslandBlockType::GrassDirt;
}

void FIslandTerrainDataProvider::EnsureDistanceToCoastCache() const
{
	FScopeLock Guard(&CacheLock);
	if (DistanceToCoastCache.Num() > 0 || !IsValid())
	{
		return;
	}

	const int32 N = Heightfield->GetSize();
	TArray<uint8> Boundary;
	Boundary.SetNumZeroed(N * N);

	// Coastline = land cell with a sea (or out-of-grid) 4-neighbour.
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			if (Heightfield->GetHeight(X, Y) <= 0)
			{
				continue;
			}
			if (Heightfield->GetHeight(X - 1, Y) <= 0 ||
				Heightfield->GetHeight(X + 1, Y) <= 0 ||
				Heightfield->GetHeight(X, Y - 1) <= 0 ||
				Heightfield->GetHeight(X, Y + 1) <= 0)
			{
				Boundary[Y * N + X] = 1;
			}
		}
	}

	EDT2D(Boundary, N, DistanceToCoastCache);
}

float FIslandTerrainDataProvider::GetDistanceToCoast(int32 X, int32 Y) const
{
	if (!IsValid())
	{
		return 0.0f;
	}

	EnsureDistanceToCoastCache();

	const int32 N = Heightfield->GetSize();
	if (X < 0 || Y < 0 || X >= N || Y >= N)
	{
		return 0.0f;
	}
	return DistanceToCoastCache[Y * N + X];
}

bool FIslandTerrainDataProvider::IsInsideGrid(const FIntPoint& Grid) const
{
	if (!IsValid())
	{
		return false;
	}
	const int32 N = Heightfield->GetSize();
	return Grid.X >= 0 && Grid.Y >= 0 && Grid.X < N && Grid.Y < N;
}

bool FIslandTerrainDataProvider::IsInsideGrid(const FVector& World) const
{
	if (!IsValid())
	{
		return false;
	}
	const int32 N = Heightfield->GetSize();
	const float X = (World.X - GridMinWorld.X) / BlockSizeCm;
	const float Y = (World.Y - GridMinWorld.Y) / BlockSizeCm;
	return X >= 0.0f && Y >= 0.0f && X < static_cast<float>(N) && Y < static_cast<float>(N);
}

FIslandTerrainRegistry& FIslandTerrainRegistry::Get()
{
	static FIslandTerrainRegistry Registry;
	return Registry;
}

FIslandTerrainRegistry::FIslandTerrainRegistry()
{
	FWorldDelegates::OnWorldCleanup.AddRaw(this, &FIslandTerrainRegistry::WorldCleanup);
	FCoreUObjectDelegates::GetPostGarbageCollect().AddRaw(this, &FIslandTerrainRegistry::PruneStale);
}

FIslandTerrainRegistry::~FIslandTerrainRegistry()
{
	FWorldDelegates::OnWorldCleanup.RemoveAll(this);
	FCoreUObjectDelegates::GetPostGarbageCollect().RemoveAll(this);
	for (auto& Pair : Entries)
		if (auto* Component = Cast<UPCGComponent>(Pair.Key.ResolveObjectPtr())) Unbind(Component);
}

void FIslandTerrainRegistry::Unbind(UPCGComponent* Component)
{
	Component->OnPCGGraphGeneratedDelegate.RemoveAll(this);
	Component->OnPCGGraphCancelledDelegate.RemoveAll(this);
	Component->OnPCGGraphStartGeneratingDelegate.RemoveAll(this);
	Component->OnPCGGraphCleanedDelegate.RemoveAll(this);
}

void FIslandTerrainRegistry::PruneStale()
{
	for (auto It = Entries.CreateIterator(); It; ++It)
		if (!IsValid(It.Key().ResolveObjectPtr())) It.RemoveCurrent();
}

void FIslandTerrainRegistry::WorldCleanup(UWorld* World, bool, bool)
{
	TArray<FObjectKey> Keys;
	Entries.GetKeys(Keys);
	for (const auto& Key : Keys)
	{
		auto Entry = Entries.FindRef(Key);
		if (!Entry || Entry->World.Get() != World) continue;
		if (auto* Component = Cast<UPCGComponent>(Key.ResolveObjectPtr()))
		{
			Invalidate(Component);
			Unbind(Component);
		}
		Entries.Remove(Key);
	}
}

FIslandTerrainRegistry::FEntry& FIslandTerrainRegistry::Track(UPCGComponent* Component)
{
	check(IsInGameThread());
	auto& Entry = Entries.FindOrAdd(FObjectKey(Component));
	if (!Entry || Entry->World.Get() != Component->GetWorld())
	{
		if (Entry) Unbind(Component);
		Entry = MakeShared<FEntry>();
		Entry->World = Component->GetWorld();
		Component->OnPCGGraphGeneratedDelegate.AddRaw(this, &FIslandTerrainRegistry::Generated);
		Component->OnPCGGraphCancelledDelegate.AddRaw(this, &FIslandTerrainRegistry::Discard);
		Component->OnPCGGraphStartGeneratingDelegate.AddRaw(this, &FIslandTerrainRegistry::Discard);
		Component->OnPCGGraphCleanedDelegate.AddRaw(this, &FIslandTerrainRegistry::Cleaned);
	}
	return *Entry;
}

FDelegateHandle FIslandTerrainRegistry::Subscribe(UPCGComponent* Component, FIslandTerrainEvent::FDelegate Listener)
{
	return IsValid(Component) && Component->GetWorld() ? Track(Component).Events.Add(MoveTemp(Listener)) : FDelegateHandle();
}

void FIslandTerrainRegistry::Unsubscribe(UPCGComponent* Component, FDelegateHandle Handle)
{
	if (auto Entry = Entries.FindRef(FObjectKey(Component))) Entry->Events.Remove(Handle);
}

TSharedPtr<const FIslandTerrainDataProvider> FIslandTerrainRegistry::Find(const UPCGComponent* Component) const
{
	check(IsInGameThread());
	if (!IsValid(Component) || !Component->GetWorld()) return nullptr;
	auto Entry = Entries.FindRef(FObjectKey(Component));
	return Entry && Entry->World.Get() == Component->GetWorld() ? Entry->Provider : nullptr;
}

void FIslandTerrainRegistry::Stage(UPCGComponent* Component, TSharedRef<const FIslandHeightfield> Samples, const FIslandTerrainSettings& Settings)
{
	if (IsValid(Component) && Component->GetWorld())
		Track(Component).Pending = MakeShared<FIslandTerrainDataProvider>(Samples, Settings, ++Revision);
}

void FIslandTerrainRegistry::Discard(UPCGComponent* Component)
{
	if (auto Entry = Entries.FindRef(FObjectKey(Component))) Entry->Pending.Reset();
}

void FIslandTerrainRegistry::Generated(UPCGComponent* Component)
{
	auto Entry = Entries.FindRef(FObjectKey(Component));
	if (!Entry || !Entry->Pending || Entry->World.Get() != Component->GetWorld()) return;
	const auto Event = Entry->Provider ? EIslandTerrainEvent::Changed : EIslandTerrainEvent::Published;
	Entry->Provider = MoveTemp(Entry->Pending);
	Entry->Events.Broadcast(Component, Event, Entry->Provider->GetVersion());
}

void FIslandTerrainRegistry::Invalidate(const UPCGComponent* Component)
{
	auto Entry = Entries.FindRef(FObjectKey(Component));
	if (!Entry) return;
	Entry->Pending.Reset();
	if (!Entry->Provider) return;
	Entry->Provider.Reset();
	Entry->Events.Broadcast(Component, EIslandTerrainEvent::Invalidated, ++Revision);
}

EIslandTerrainDirty FIslandTerrainRegistry::GetDirtyState(const UPCGComponent* Component) const
{
	auto Snapshot = Find(Component);
	if (!Snapshot || !Component->GetGraph()) return EIslandTerrainDirty::Unknown;

	// Resolve the single enabled island-generator node. Disabled copies and other
	// settings nodes do not contribute to the published terrain.
	const UPCGIslandGeneratorSettings* Current = nullptr;
	for (const UPCGNode* Node : Component->GetGraph()->GetNodes())
	{
		const auto* Candidate = Node ? Cast<UPCGIslandGeneratorSettings>(Node->GetSettings()) : nullptr;
		if (!Candidate) continue;
		const auto* SettingsInterface = Node->GetSettingsInterface();
		if (SettingsInterface && !SettingsInterface->bEnabled) continue;
		if (Current) return EIslandTerrainDirty::Unknown; // ambiguous authoring graph
		Current = Candidate;
	}

	const FBox Bounds = Component->GetGridBounds();
	if (!Current || !Bounds.IsValid || Current->BlockSizeCm <= 0) return EIslandTerrainDirty::Unknown;
	FIslandTerrainSettings Effective = FIslandTerrainSettings::Capture(*Current, Bounds);
	ApplyGraphOverrides(Component->GetGraph(), Effective);
	return TerrainSettingsEquivalent(Snapshot->GetSettings(), Effective)
		? EIslandTerrainDirty::Clean : EIslandTerrainDirty::Dirty;
}
