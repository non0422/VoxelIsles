#pragma once

#include "CoreMinimal.h"

struct FWDOccupancyEntry
{
	FVector2D XY = FVector2D::ZeroVector;
	float TrunkRadiusCm = 0.0f;
	float CanopyRadiusCm = 0.0f;
	int32 LayerPriority = 0;
};

/**
 * Shared spatial hash for forest clusters, scattered trees and (in future) rocks / bushes / grass.
 * Cell size is 5m; queries inspect a configurable neighbourhood so there is no all-pairs pass.
 */
class FWDSpatialHash
{
public:
	explicit FWDSpatialHash(float InCellSizeCm = 500.0f) : CellSizeCm(FMath::Max(50.0f, InCellSizeCm)) {}

	void Reset() { Cells.Reset(); Count = 0; MaxTrunk = MaxCanopy = 0; }

	void Add(const FWDOccupancyEntry& Entry)
	{
		Cells.FindOrAdd(Key(Entry.XY)).Add(Entry);
		MaxTrunk = FMath::Max(MaxTrunk, Entry.TrunkRadiusCm);
		MaxCanopy = FMath::Max(MaxCanopy, Entry.CanopyRadiusCm);
		++Count;
	}

	bool Overlaps(const FVector2D& XY, float TrunkRadiusCm, float CanopyRadiusCm,
		float TrunkFactor = 1.15f, float CanopyFactor = 0.30f, int32 SearchCells = 2,
		float MinCenterDistanceCm = 0.0f) const
	{
		const float Reach = FMath::Max3(MinCenterDistanceCm, (MaxTrunk + TrunkRadiusCm)*TrunkFactor, (MaxCanopy + CanopyRadiusCm)*CanopyFactor);
		SearchCells = FMath::Max(SearchCells, FMath::CeilToInt(Reach / CellSizeCm));
		const FIntPoint Center = Key(XY);
		for (int32 DY = -SearchCells; DY <= SearchCells; ++DY)
		{
			for (int32 DX = -SearchCells; DX <= SearchCells; ++DX)
			{
				const TArray<FWDOccupancyEntry>* Cell = Cells.Find(FIntPoint(Center.X + DX, Center.Y + DY));
				if (!Cell) continue;
				for (const FWDOccupancyEntry& Other : *Cell)
				{
					const double Limit = FMath::Max3(MinCenterDistanceCm, (TrunkRadiusCm + Other.TrunkRadiusCm) * TrunkFactor,
						(CanopyRadiusCm + Other.CanopyRadiusCm) * CanopyFactor);
					if (FVector2D::DistSquared(XY, Other.XY) < Limit * Limit) return true;
				}
			}
		}
		return false;
	}

	int32 Num() const { return Count; }

private:
	FIntPoint Key(const FVector2D& XY) const
	{
		return FIntPoint(FMath::FloorToInt(XY.X / CellSizeCm), FMath::FloorToInt(XY.Y / CellSizeCm));
	}

	float CellSizeCm = 500.0f;
	float MaxTrunk = 0, MaxCanopy = 0;
	int32 Count = 0;
	TMap<FIntPoint, TArray<FWDOccupancyEntry>> Cells;
};
