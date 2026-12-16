// WDRockInfluence.h - Rock spatial influence index (WD-006)
// Publishes rock occupancy/bounds/edge/cluster/density for downstream ecosystem
// modules (shrubs, flowers, grass). Mirrors Common/WDInfluence.h.
#pragma once

#include "CoreMinimal.h"

struct FWDRockPoint
{
	FTransform RockTransform;
	uint64 StableID = 0;
	// Footprint occupancy radius in cm.
	float RockOccupancy = 0.0f;
	int32 Priority = 0;
	// World-space bounds of the rock (footprint + vertical extent).
	FBox RockBounds = FBox(ForceInit);
	// Vertical extent (Z) in cm at final scale.
	float RockHeight = 0.0f;
	// EWDRockClass of the rock (Pebble=0..Giant=4).
	int32 RockType = 0;
};

struct FWDRockRegion
{
	FVector2D Center = FVector2D::ZeroVector;
	float RX = 0.0f;
	float RY = 0.0f;
	float Yaw = 0.0f;
	float Density = 0.0f;
};

struct FWDRockQuery
{
	FString GeneratorID;
	int64 TerrainVersion = 0;
	int64 GenerationVersion = 0;
	bool RockOccupancy = false;
	bool RockClusterRegion = false;
	bool OpenArea = true;
	float RockDensity = 0.0f;
	float RockEdge = 0.0f;
	TArray<FWDRockPoint> Nearby;
};

// Broad-phase spatial index over rock points + cluster regions.
struct FWDRockInfluenceIndex
{
	static constexpr float CellSize = 1000.0f;

	static FIntPoint Key(const FVector2D& P)
	{
		return FIntPoint(FMath::FloorToInt32(P.X / CellSize), FMath::FloorToInt32(P.Y / CellSize));
	}

	TMap<FIntPoint, TArray<int32>> Cells;
	TArray<FWDRockPoint> Points;
	TArray<FWDRockRegion> Regions;

	void Add(const FWDRockPoint& Point)
	{
		const int32 Index = Points.Num();
		Points.Add(Point);

		const float R = Point.RockOccupancy;
		const FVector2D C(Point.RockTransform.GetLocation().X, Point.RockTransform.GetLocation().Y);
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

	bool Sample(const FVector2D& XY, float RadiusCm, int32 MinPriority, FWDRockQuery& Out) const
	{
		Out = FWDRockQuery();
		Out.OpenArea = true;

		// Regions first.
		for (const FWDRockRegion& R : Regions)
		{
			const FVector2D Local = XY - R.Center;
			const float SinA = FMath::Sin(FMath::DegreesToRadians(R.Yaw));
			const float CosA = FMath::Cos(FMath::DegreesToRadians(R.Yaw));
			const float LX = Local.X * CosA + Local.Y * SinA;
			const float LY = -Local.X * SinA + Local.Y * CosA;
			const float N = (LX * LX) / (R.RX * R.RX) + (LY * LY) / (R.RY * R.RY);
			if (N <= 1.0f)
			{
				Out.RockClusterRegion = true;
				Out.RockDensity = FMath::Max(Out.RockDensity, R.Density);
			}
		}

		const float R2 = RadiusCm * RadiusCm;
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
					const FWDRockPoint& P = Points[Index];
					if (P.Priority < MinPriority)
					{
						continue;
					}
					const FVector L = P.RockTransform.GetLocation();
					const float DX = L.X - XY.X;
					const float DY = L.Y - XY.Y;
					const float D2 = DX * DX + DY * DY;
					const float Reach = P.RockOccupancy + RadiusCm;
					if (D2 > Reach * Reach)
					{
						continue;
					}
					Out.Nearby.Add(P);
					if (D2 <= P.RockOccupancy * P.RockOccupancy)
					{
						Out.RockOccupancy = true;
					}
				}
			}
		}

		Out.OpenArea = !Out.RockOccupancy && !Out.RockClusterRegion;
		return true;
	}

	void Reset()
	{
		Cells.Reset();
		Points.Reset();
		Regions.Reset();
	}
};
