// WDEcosystem.h - Unified ecosystem occupancy contract (WD-006-R2)
// Pure C++ (no forest/rock types). Forest and rock publishers convert their
// native points into FWDEcoObstacle form; future modules (shrub/flower/grass)
// aggregate all kinds into one FWDEcoIndex and query through FWDEcoQuery.
//
// Mapping (documented, not enforced here):
//   Forest FWDInfluencePoint -> FWDEcoObstacle{ Kind=Forest,
//     OccupancyRadiusCm=TreeOccupancy, HeightCm=0 (canopy is radius-only),
//     Bounds = tree footprint, Type=species index }
//   Rock   FWDRockPoint       -> FWDEcoObstacle{ Kind=Rock,
//     OccupancyRadiusCm=RockOccupancy, HeightCm=RockHeight, Bounds=RockBounds,
//     Type=RockType (EWDRockClass) }
#pragma once

#include "CoreMinimal.h"

enum class EWDVegetationKind : uint8
{
	Forest = 0,
	Rock = 1,
	Shrub = 2,   // reserved for future modules
	Flower = 3,  // reserved for future modules
	Grass = 4,
	Decoration = 5
};

// A single placed obstacle in unified form (tree, rock, shrub, ...).
struct FWDEcoObstacle
{
	FTransform Transform;
	uint64 StableID = 0;
	float OccupancyRadiusCm = 0.0f;  // footprint exclusion radius
	float HeightCm = 0.0f;           // vertical extent at final scale
	FBox Bounds = FBox(ForceInit);   // world AABB
	int32 Type = 0;                  // species / class within the kind
	EWDVegetationKind Kind = EWDVegetationKind::Forest;
	int32 Priority = 0;
};

// Unified query result for a point + radius.
struct FWDEcoQuery
{
	FString GeneratorID;
	int64 TerrainVersion = 0;
	int64 GenerationVersion = 0;
	bool bOccupied = false;       // any obstacle footprint overlaps the query reach
	bool bClusterRegion = false;  // inside a cluster/region
	bool bOpenArea = true;        // !bOccupied && !bClusterRegion
	float Density = 0.0f;
	float Edge = 0.0f;
	TArray<FWDEcoObstacle> Nearby;
};

// Aggregated broad-phase index over all vegetation kinds.
// Future modules populate one index from forest + rock (+ shrub/flower/grass)
// and query occupancy in a single Sample() call. Mirrors the forest/rock
// influence-index pattern (1000 cm cells).
struct FWDEcoIndex
{
	static constexpr float CellSize = 1000.0f;

	static FIntPoint Key(const FVector2D& P)
	{
		return FIntPoint(FMath::FloorToInt32(P.X / CellSize), FMath::FloorToInt32(P.Y / CellSize));
	}

	TMap<FIntPoint, TArray<int32>> Cells;
	TArray<FWDEcoObstacle> Obstacles;

	void Add(const FWDEcoObstacle& O)
	{
		const int32 Index = Obstacles.Add(O);
		const float R = O.OccupancyRadiusCm;
		const FVector2D C(O.Transform.GetLocation().X, O.Transform.GetLocation().Y);
		const FIntPoint Min = Key(C - FVector2D(R, R));
		const FIntPoint Max = Key(C + FVector2D(R, R));
		for (int32 GY = Min.Y; GY <= Max.Y; ++GY)
		{
			for (int32 GX = Min.X; GX <= Max.X; ++GX)
			{
				Cells.FindOrAdd(FIntPoint(GX, GY)).Add(Index);
			}
		}
	}

	bool Sample(const FVector2D& XY, float RadiusCm, int32 MinPriority, FWDEcoQuery& Out) const
	{
		Out = FWDEcoQuery();
		const FIntPoint Min = Key(XY - FVector2D(RadiusCm, RadiusCm));
		const FIntPoint Max = Key(XY + FVector2D(RadiusCm, RadiusCm));
		for (int32 GY = Min.Y; GY <= Max.Y; ++GY)
		{
			for (int32 GX = Min.X; GX <= Max.X; ++GX)
			{
				const TArray<int32>* Bucket = Cells.Find(FIntPoint(GX, GY));
				if (!Bucket)
				{
					continue;
				}
				for (int32 Index : *Bucket)
				{
					const FWDEcoObstacle& O = Obstacles[Index];
					if (O.Priority < MinPriority)
					{
						continue;
					}
					const FVector L = O.Transform.GetLocation();
					const float DX = L.X - XY.X;
					const float DY = L.Y - XY.Y;
					const float D2 = DX * DX + DY * DY;
					const float Reach = O.OccupancyRadiusCm + RadiusCm;
					if (D2 > Reach * Reach)
					{
						continue;
					}
					Out.Nearby.Add(O);
					if (D2 <= O.OccupancyRadiusCm * O.OccupancyRadiusCm)
					{
						Out.bOccupied = true;
					}
				}
			}
		}
		Out.bOpenArea = !Out.bOccupied && !Out.bClusterRegion;
		return true;
	}

	// GPU / batch export contract: flat obstacle stream. A future GPU path
	// copies this to a structured buffer (no gameplay dependency).
	void ExportObstacles(TArray<FWDEcoObstacle>& Out) const { Out = Obstacles; }

	void Reset()
	{
		Cells.Reset();
		Obstacles.Reset();
	}
};
