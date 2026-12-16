#pragma once
#include "CoreMinimal.h"

struct FWDInfluencePoint
{
	FTransform TreeTransform;
	uint64 StableID;
	float TreeOccupancy, CanopyCoverage; // radii, cm
	int32 Priority;
};

struct FWDInfluenceRegion
{
	FVector2D Center;
	float RX, RY, Yaw, Density;
};

struct FWDInfluenceQuery
{
	FString GeneratorID;
	int64 TerrainVersion = 0, GenerationVersion = 0;
	bool ForestRegion = false, TreeOccupancy = false, CanopyCoverage = false, OpenArea = true;
	float ForestDensity = 0, ForestEdge = 0;
	TArray<FWDInfluencePoint> Nearby;
};

// Game-thread snapshot. Broad phase indexes each disc in all intersecting cells.
class FWDInfluenceIndex
{
	static FIntPoint Key(FVector2D P)
	{
		return {FMath::FloorToInt32(P.X / 1000.), FMath::FloorToInt32(P.Y / 1000.)};
	}
	TMap<FIntPoint,TArray<int32>> Cells;
	TArray<FWDInfluencePoint> Points;
public:
	TArray<FWDInfluenceRegion> Regions;
	void Add(const FWDInfluencePoint& Point)
	{
		const int32 Index = Points.Add(Point);
		const FVector2D XY(Point.TreeTransform.GetLocation());
		const FVector2D Extent(FMath::Max(Point.TreeOccupancy, Point.CanopyCoverage));
		const FIntPoint Min = Key(XY-Extent), Max = Key(XY+Extent);
		for (int X=Min.X; X<=Max.X; ++X)
			for (int Y=Min.Y; Y<=Max.Y; ++Y)
				Cells.FindOrAdd(FIntPoint(X,Y)).Add(Index);
	}
	void Sample(FVector2D XY, float Radius, int32 MinPriority, FWDInfluenceQuery& Out) const
	{
		for (const auto& Region : Regions)
		{
			const FVector2D Local = (XY-Region.Center).GetRotated(-Region.Yaw);
			const double D = (Local / FVector2D(Region.RX, Region.RY)).Size();
			if (D <= 1.)
			{
				Out.ForestRegion = true;
				Out.ForestDensity = FMath::Max(Out.ForestDensity, Region.Density);
			}
			Out.ForestEdge = FMath::Max(Out.ForestEdge, float(FMath::Max(0., 1.-5.*FMath::Abs(D-1.))));
		}
		const FVector2D Extent(Radius);
		const FIntPoint Min = Key(XY-Extent), Max = Key(XY+Extent);
		TSet<int32> Seen;
		for (int X=Min.X; X<=Max.X; ++X)
		for (int Y=Min.Y; Y<=Max.Y; ++Y)
		{
			const auto* Bucket = Cells.Find(FIntPoint(X,Y));
			if (!Bucket) continue;
			for (int32 I : *Bucket)
			{
				if (Seen.Contains(I)) continue;
				Seen.Add(I);
				const auto& P = Points[I];
				const double D = FVector2D::Distance(XY,FVector2D(P.TreeTransform.GetLocation()));
				if (D > Radius + FMath::Max(P.TreeOccupancy,P.CanopyCoverage)) continue;
				Out.Nearby.Add(P);
				Out.TreeOccupancy |= P.Priority >= MinPriority && D <= Radius + P.TreeOccupancy;
				Out.CanopyCoverage |= D <= Radius + P.CanopyCoverage;
			}
		}
		Out.OpenArea = !Out.ForestRegion && !Out.CanopyCoverage && !Out.TreeOccupancy;
	}
};
