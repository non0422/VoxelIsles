// Copyright VoxelIsles. All Rights Reserved.

#include "IslandHeightfield.h"
#include "Async/ParallelFor.h"

#include "Misc/FileHelper.h"

void FIslandHeightfield::SetSize(int32 InN)
{
	N = InN;
	Heights.SetNumUninitialized(InN * InN);
	FMemory::Memzero(Heights.GetData(), Heights.Num() * sizeof(int16));
}

int16 FIslandHeightfield::GetHeight(int32 X, int32 Y) const
{
	if (X < 0 || Y < 0 || X >= N || Y >= N)
	{
		return 0;
	}
	return Heights[Y * N + X];
}

void FIslandHeightfield::SetHeight(int32 X, int32 Y, int16 InHeight)
{
	if (X < 0 || Y < 0 || X >= N || Y >= N)
	{
		return;
	}
	Heights[Y * N + X] = InHeight;
}

void FIslandHeightfield::ExtractSurface(TArray<FVoxelCube>& OutCubes, int32 BeachHeight) const
{
	OutCubes.Reset();
	if (!IsValid())
	{
		return;
	}

	// Reserve a rough upper bound to avoid reallocations.
	OutCubes.Reserve(N * N);

	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const int32 A = FMath::Max(0, static_cast<int32>(GetHeight(X, Y)));
			if (A <= 0)
			{
				continue;
			}

			// M = min over the 4 axis neighbours of max(0, H); out-of-range neighbours count as 0.
			int32 M = MAX_int32;
			M = FMath::Min(M, FMath::Max(0, static_cast<int32>(GetHeight(X - 1, Y))));
			M = FMath::Min(M, FMath::Max(0, static_cast<int32>(GetHeight(X + 1, Y))));
			M = FMath::Min(M, FMath::Max(0, static_cast<int32>(GetHeight(X, Y - 1))));
			M = FMath::Min(M, FMath::Max(0, static_cast<int32>(GetHeight(X, Y + 1))));

			const int32 Kmin = FMath::Max(0, FMath::Min(A - 1, M));

			for (int32 K = Kmin; K < A; ++K)
			{
				FVoxelCube Cube;
				Cube.X = X;
				Cube.Y = Y;
				Cube.K = K;
				Cube.Type = (K + 1 <= BeachHeight) ? EIslandBlockType::Sand : EIslandBlockType::GrassDirt;
				OutCubes.Add(Cube);
			}
		}
	}
}

int32 FIslandHeightfield::CountLandColumns() const
{
	int32 Count = 0;
	for (const int16 H : Heights)
	{
		if (H > 0)
		{
			++Count;
		}
	}
	return Count;
}

void FIslandHeightfield::CountBlocks(int32 BeachHeight, int32& OutTotal, int32& OutGrass, int32& OutSand) const
{
	OutTotal = 0;
	OutGrass = 0;
	OutSand = 0;

	TArray<FVoxelCube> Cubes;
	ExtractSurface(Cubes, BeachHeight);

	OutTotal = Cubes.Num();
	for (const FVoxelCube& Cube : Cubes)
	{
		if (Cube.Type == EIslandBlockType::Sand)
		{
			++OutSand;
		}
		else
		{
			++OutGrass;
		}
	}
}

int32 FIslandHeightfield::GetMaxHeight() const
{
	int32 Max = MIN_int32;
	for (const int16 H : Heights)
	{
		Max = FMath::Max(Max, static_cast<int32>(H));
	}
	return Max;
}

int32 FIslandHeightfield::GetMinHeight() const
{
	int32 Min = MAX_int32;
	for (const int16 H : Heights)
	{
		Min = FMath::Min(Min, static_cast<int32>(H));
	}
	return Min;
}

int32 FIslandHeightfield::CountConnectedLandComponents() const
{
	if (N <= 0)
	{
		return 0;
	}

	TArray<uint8> Visited;
	Visited.SetNumZeroed(N * N);

	auto IsLand = [this](int32 X, int32 Y) -> bool
	{
		return X >= 0 && X < N && Y >= 0 && Y < N && GetHeight(X, Y) > 0;
	};

	int32 ComponentCount = 0;
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const int32 Idx = Y * N + X;
			if (Visited[Idx] || !IsLand(X, Y))
			{
				continue;
			}

			++ComponentCount;

			// Flood-fill this component (4-connectivity) with an explicit stack.
			TArray<int32> Stack;
			Stack.Add(Idx);
			Visited[Idx] = 1;
			while (Stack.Num() > 0)
			{
				const int32 Cur = Stack.Pop(EAllowShrinking::No);
				const int32 CX = Cur % N;
				const int32 CY = Cur / N;

				static const int32 DX[4] = { 1, -1, 0, 0 };
				static const int32 DY[4] = { 0, 0, 1, -1 };
				for (int32 D = 0; D < 4; ++D)
				{
					const int32 NX = CX + DX[D];
					const int32 NY = CY + DY[D];
					if (NX < 0 || NX >= N || NY < 0 || NY >= N)
					{
						continue;
					}
					const int32 NIdx = NY * N + NX;
					if (!Visited[NIdx] && IsLand(NX, NY))
					{
						Visited[NIdx] = 1;
						Stack.Add(NIdx);
					}
				}
			}
		}
	}

	return ComponentCount;
}

bool FIslandHeightfield::LoadRawInt16(const FString& FilePath, int32 InN)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *FilePath))
	{
		return false;
	}

	const int32 ExpectedBytes = InN * InN * static_cast<int32>(sizeof(int16));
	if (Bytes.Num() != ExpectedBytes)
	{
		return false;
	}

	SetSize(InN);
	FMemory::Memcpy(Heights.GetData(), Bytes.GetData(), ExpectedBytes);
	return true;
}

// ============================================================================
// Dynamic C5 island heightfield generation (DESIGN.md §5).
// Faithful structural port of Docs/Reference/voxel_isles_c5.py. Preserves the C5
// generation style (5 value-noise octaves, domain warping, radial coastline + bay
// cut, largest-connected-component land, exact Euclidean distance fields, mountain
// ridge/foothill/twin hills, Gaussian smoothing, sea floor). It is intentionally NOT
// bit-exact with NumPy/SciPy: it uses a SplitMix64 RNG (deterministic per-seed) and a
// Catmull-Rom bicubic in place of SciPy's prefiltered B-spline map_coordinates.
// DESIGN.md §5 permits this equivalence path provided height-difference statistics
// against the fixed reference are reported separately.
// ============================================================================

namespace
{
	constexpr float KPi = 3.14159265358979323846f;

	// Deterministic 64-bit RNG (SplitMix64), seeded directly from the user seed.
	struct FC5Rng
	{
		uint64 State;
		explicit FC5Rng(uint64 InSeed) : State(InSeed) {}

		uint64 Next()
		{
			uint64 Z = (State += 0x9E3779B97F4A7C15ULL);
			Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
			Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
			return Z ^ (Z >> 31);
		}

		/** Uniform float64 in [0,1). */
		double NextDouble()
		{
			return (double)(Next() >> 11) * (1.0 / 9007199254740992.0);
		}

		/** Uniform float in [Low, High), matching np.random.Generator.uniform. */
		float NextUniform(float Low, float High)
		{
			return (float)((double)Low + ((double)High - (double)Low) * NextDouble());
		}
	};

	// NumPy 'reflect' boundary index (period 2n-2): ... d c b a | a b c d | d c b a ...
	int32 ReflectIndex(int64 I, int32 N)
	{
		if (N <= 1)
		{
			return 0;
		}
		const int64 Period = 2LL * N - 2;
		int64 P = I % Period;
		if (P < 0)
		{
			P += Period;
		}
		if (P >= N)
		{
			P = Period - P;
		}
		return (int32)P;
	}

	// Catmull-Rom cubic kernel weight (a = -0.5).
	float CubicWeight(float T)
	{
		const float A = FMath::Abs(T);
		if (A <= 1.0f)
		{
			return ((1.5f * A) - 2.5f) * A * A + 1.0f;
		}
		if (A < 2.0f)
		{
			return ((-0.5f * A) + 2.5f) * A * A - 4.0f * A + 2.0f;
		}
		return 0.0f;
	}

	// Bicubic (Catmull-Rom) sample of a float grid (row-major N*N) at (Cx, Cy), reflect boundary.
	float SampleCubic(const float* Grid, int32 N, float Cx, float Cy)
	{
		const int32 IX = FMath::FloorToInt(Cx);
		const int32 IY = FMath::FloorToInt(Cy);
		const float FX = Cx - (float)IX;
		const float FY = Cy - (float)IY;

		float Col[4];
		for (int32 J = -1; J <= 2; ++J)
		{
			const int32 GY = ReflectIndex((int64)IY + J, N);
			float Row = 0.0f;
			for (int32 I = -1; I <= 2; ++I)
			{
				const int32 GX = ReflectIndex((int64)IX + I, N);
				Row += CubicWeight((float)I - FX) * Grid[GY * N + GX];
			}
			Col[J + 1] = Row;
		}

		float Result = 0.0f;
		for (int32 J = -1; J <= 2; ++J)
		{
			Result += CubicWeight((float)J - FY) * Col[J + 1];
		}
		return Result;
	}

	// Single value-noise octave: grid n = ceil(N/w)+14, cubic-interpolated to N*N, clipped [-1,1].
	void ValueNoise(FC5Rng& Rng, int32 N, float W, TArray<float>& OutNoise)
	{
		const int32 GridN = FMath::CeilToInt((float)N / W) + 14;
		TArray<float> Grid;
		Grid.SetNumUninitialized(GridN * GridN);
		for (int32 I = 0; I < GridN * GridN; ++I)
		{
			Grid[I] = Rng.NextUniform(-1.0f, 1.0f);
		}

		OutNoise.SetNumUninitialized(N * N);
		// RNG order is serial; independent rows preserve the exact cubic sum order.
		ParallelFor(N,[&](int32 Y)
		{
			const float Cy = ((float)Y + 0.5f) / W + 6.0f;
			for (int32 X = 0; X < N; ++X)
			{
				const float Cx = ((float)X + 0.5f) / W + 6.0f;
				OutNoise[Y * N + X] = FMath::Clamp(SampleCubic(Grid.GetData(), GridN, Cx, Cy), -1.0f, 1.0f);
			}
		});
	}

	// Smoothstep: clip(a,0,1) -> a*a*(3-2a).
	float SmoothStep01(float A)
	{
		A = FMath::Clamp(A, 0.0f, 1.0f);
		return A * A * (3.0f - 2.0f * A);
	}

	// np.rint = round half to even.
	int32 RintEven(float V)
	{
		if (!FMath::IsFinite(V))
		{
			return 0;
		}
		const float Fl = FMath::FloorToFloat(V);
		const float Diff = V - Fl;
		const int32 Lo = (int32)Fl;
		if (Diff > 0.5f)
		{
			return Lo + 1;
		}
		if (Diff < 0.5f)
		{
			return Lo;
		}
		return (Lo & 1) ? Lo + 1 : Lo;
	}

	// 1D squared Euclidean distance transform (Felzenszwalb-Huttenlocher), in place.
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

	// Exact 2D Euclidean distance transform of a binary mask (true = feature). OutDist[y*N+x] = distance.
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

		// Column pass (along Y).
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
		// Row pass (along X).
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

	// 4-connected largest-component labeling. OutLargest[i] = Mask[i] && in-largest-component.
	void LabelLargestComponent(const TArray<uint8>& Mask, int32 N, TArray<uint8>& OutLargest)
	{
		TArray<int32> Parent;
		Parent.SetNum(N * N);
		for (int32 I = 0; I < N * N; ++I)
		{
			Parent[I] = I;
		}

		auto Find = [&Parent](int32 I)
		{
			while (Parent[I] != I)
			{
				Parent[I] = Parent[Parent[I]];
				I = Parent[I];
			}
			return I;
		};
		auto Unite = [&Find, &Parent](int32 A, int32 B)
		{
			const int32 RA = Find(A);
			const int32 RB = Find(B);
			if (RA != RB)
			{
				Parent[RB] = RA;
			}
		};

		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				const int32 I = Y * N + X;
				if (!Mask[I])
				{
					continue;
				}
				if (X > 0 && Mask[I - 1])
				{
					Unite(I, I - 1);
				}
				if (Y > 0 && Mask[I - N])
				{
					Unite(I, I - N);
				}
			}
		}

		TArray<int32> Size;
		Size.SetNumZeroed(N * N);
		int32 MaxRoot = -1;
		int32 MaxSize = 0;
		for (int32 I = 0; I < N * N; ++I)
		{
			if (!Mask[I])
			{
				continue;
			}
			const int32 R = Find(I);
			++Size[R];
			if (Size[R] > MaxSize)
			{
				MaxSize = Size[R];
				MaxRoot = R;
			}
		}

		OutLargest.SetNumUninitialized(N * N);
		for (int32 I = 0; I < N * N; ++I)
		{
			OutLargest[I] = (Mask[I] && Find(I) == MaxRoot) ? 1 : 0;
		}
	}

	// Separable Gaussian blur (sigma, truncate=4.0, radius=ceil(4*sigma)), 'nearest' (clamp) boundary.
	void GaussianBlur(TArray<float>& InOut, int32 N, float Sigma)
	{
		const int32 Radius = FMath::CeilToInt(Sigma * 4.0f);
		const int32 KSize = 2 * Radius + 1;
		TArray<float> Kernel;
		Kernel.SetNum(KSize);
		float Sum = 0.0f;
		for (int32 I = -Radius; I <= Radius; ++I)
		{
			const float V = FMath::Exp(-0.5f * (float)(I * I) / (Sigma * Sigma));
			Kernel[I + Radius] = V;
			Sum += V;
		}
		for (float& K : Kernel)
		{
			K /= Sum;
		}

		TArray<float> Tmp;
		Tmp.SetNumUninitialized(N * N);

		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				float Acc = 0.0f;
				for (int32 I = -Radius; I <= Radius; ++I)
				{
					const int32 SX = FMath::Clamp(X + I, 0, N - 1);
					Acc += Kernel[I + Radius] * InOut[Y * N + SX];
				}
				Tmp[Y * N + X] = Acc;
			}
		}
		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				float Acc = 0.0f;
				for (int32 I = -Radius; I <= Radius; ++I)
				{
					const int32 SY = FMath::Clamp(Y + I, 0, N - 1);
					Acc += Kernel[I + Radius] * Tmp[SY * N + X];
				}
				InOut[Y * N + X] = Acc;
			}
		}
	}
} // namespace

bool FIslandHeightfield::GenerateC5(int32 Seed, int32 InN, const FC5GenerationParams& Params)
{
	if (InN <= 0)
	{
		return false;
	}
	const int32 Cap = Params.HeightCap;
	const float NS = Params.NoiseScale;
	const float HeightScale = Params.HeightScale;
	const float MountainStrength = Params.MountainStrength;
	const float HillStrength = Params.HillStrength;
	const float LowlandHeight = Params.LowlandHeight;
	const float TerrainSmoothness = Params.TerrainSmoothness;
	const float CoastRoughness = Params.CoastRoughness;
	const float IslandFalloff = Params.IslandFalloff;
	SetSize(InN);
	const int32 NN = InN * InN;

	FC5Rng Rng((uint64)(uint32)Seed);

	// --- Five value-noise octaves (RNG consumption order mirrors the Python). ---
	TArray<float> N160, N80, N40, N20, N10;
	ValueNoise(Rng, InN, 160.0f * NS, N160);
	ValueNoise(Rng, InN, 80.0f * NS, N80);
	ValueNoise(Rng, InN, 40.0f * NS, N40);
	ValueNoise(Rng, InN, 20.0f * NS, N20);
	ValueNoise(Rng, InN, 10.0f * NS, N10);

	// --- Domain warping (extra noise(160)+noise(80) for wx and wy). ---
	const float HalfN = (float)InN * 0.5f;
	TArray<float> Warp160, Warp80;
	TArray<float> WX, WY;
	WX.SetNumUninitialized(NN);
	WY.SetNumUninitialized(NN);
	ValueNoise(Rng, InN, 160.0f * NS, Warp160);
	ValueNoise(Rng, InN, 80.0f * NS, Warp80);
	for (int32 Y = 0; Y < InN; ++Y)
	{
		for (int32 X = 0; X < InN; ++X)
		{
			const int32 I = Y * InN + X;
			const float PX = (float)X + 0.5f;
			WX[I] = PX - HalfN + 13.0f * Warp160[I] + 4.0f * Warp80[I];
		}
	}
	ValueNoise(Rng, InN, 160.0f * NS, Warp160);
	ValueNoise(Rng, InN, 80.0f * NS, Warp80);
	for (int32 Y = 0; Y < InN; ++Y)
	{
		for (int32 X = 0; X < InN; ++X)
		{
			const int32 I = Y * InN + X;
			const float PY = (float)Y + 0.5f;
			WY[I] = PY - HalfN + 13.0f * Warp160[I] + 4.0f * Warp80[I];
		}
	}

	// --- Random phase + bay angle. ---
	float Phase[4];
	for (int32 I = 0; I < 4; ++I)
	{
		Phase[I] = Rng.NextUniform(-KPi, KPi);
	}
	const float Bay = Rng.NextUniform(-KPi, KPi);

	// --- Radial coastline with bay cut + noise + edge falloff. ---
	TArray<float> Field;
	Field.SetNumUninitialized(NN);
	for (int32 Y = 0; Y < InN; ++Y)
	{
		for (int32 X = 0; X < InN; ++X)
		{
			const int32 I = Y * InN + X;
			const float Theta = FMath::Atan2(WY[I], WX[I]);
			float Radius = 216.0f
				+ 23.0f * FMath::Cos(3.0f * Theta + Phase[0])
				+ 13.0f * FMath::Sin(5.0f * Theta + Phase[1])
				+ 3.0f * FMath::Cos(7.0f * Theta + Phase[2]);
			const float Ang = FMath::Atan2(FMath::Sin(Theta - Bay), FMath::Cos(Theta - Bay));
			Radius -= 60.0f * FMath::Exp(-0.5f * FMath::Square(Ang / 0.34f));
			float F = Radius - FMath::Sqrt(WX[I] * WX[I] + WY[I] * WY[I]) + 7.0f * N40[I] + 1.8f * N20[I];
			// CoastRoughness scales the coastline perturbation; (scale-1) keeps the default (1.0) bit-identical.
			F += (CoastRoughness - 1.0f) * (7.0f * N40[I] + 1.8f * N20[I]);

			const float PX = (float)X + 0.5f;
			const float PY = (float)Y + 0.5f;
			const float Edge = FMath::Min(FMath::Min(PX, PY), FMath::Min((float)InN - PX, (float)InN - PY));
			F -= IslandFalloff * 50.0f * SmoothStep01((30.0f - Edge) / 30.0f);
			Field[I] = F;
		}
	}

	// --- Largest connected component of field > 0 (the land mask). ---
	TArray<uint8> Land;
	Land.SetNumUninitialized(NN);
	for (int32 I = 0; I < NN; ++I)
	{
		Land[I] = Field[I] > 0.0f ? 1 : 0;
	}
	LabelLargestComponent(Land, InN, Land);

	// --- Exact Euclidean distance fields. ---
	// Python: dist = distance_transform_edt(land)   -> distance to nearest sea (used by Shore/Inner).
	//         sea  = distance_transform_edt(~land)  -> distance to nearest land (used by sea floor).
	TArray<uint8> NotLand;
	NotLand.SetNumUninitialized(NN);
	for (int32 I = 0; I < NN; ++I)
	{
		NotLand[I] = Land[I] ? 0 : 1;
	}
	TArray<float> Dist, Sea;
	EDT2D(NotLand, InN, Dist); // distance to nearest sea (Python `dist`)
	EDT2D(Land, InN, Sea);     // distance to nearest land (Python `sea`)

	// --- Rotated ridge coordinate frame. ---
	const float Angle = Bay + KPi * 0.5f + 0.25f;
	const float CosA = FMath::Cos(Angle);
	const float SinA = FMath::Sin(Angle);

	// --- Compose the raw (pre-Gaussian, pre-clip) heightfield. ---
	// MountainStrength/HillStrength split the mountain term into ridge vs foothill+hills.
	// When both are at their identity default (1.0) we keep the exact V1.0 flat-sum expression
	// so the default heightfield stays bit-identical to the accepted island.
	const bool bScaleMountain = (MountainStrength != 1.0f || HillStrength != 1.0f);
	TArray<float> Raw;
	Raw.SetNumUninitialized(NN);
	for (int32 Y = 0; Y < InN; ++Y)
	{
		for (int32 X = 0; X < InN; ++X)
		{
			const int32 I = Y * InN + X;
			const float PX = (float)X + 0.5f;
			const float PY = (float)Y + 0.5f;
			const float DX = PX - HalfN;
			const float DY = PY - HalfN;
			const float U = DX * CosA + DY * SinA;
			const float V = -DX * SinA + DY * CosA;

			const float Center = 38.0f + 10.0f * FMath::Sin(U / 86.0f + Phase[0]) + 7.0f * N80[I];
			const float Ridge = FMath::Exp(-FMath::Pow(FMath::Abs(V - Center) / (44.0f + 6.0f * N40[I]), 1.8f))
				* FMath::Exp(-FMath::Square(FMath::Square((U + 8.0f) / 147.0f)));
			const float Foothill = FMath::Exp(-FMath::Square((V - Center) / 90.0f))
				* FMath::Exp(-FMath::Square(FMath::Square((U + 8.0f) / 165.0f)));
			const float Hill1 = FMath::Exp(-FMath::Square((U - 110.0f) / 48.0f) - FMath::Square((V + 48.0f) / 42.0f));
			const float Hill2 = FMath::Exp(-FMath::Square((U + 117.0f) / 48.0f) - FMath::Square((V + 26.0f) / 40.0f));

			const float Low = LowlandHeight * (3.7f
				+ 5.0f * SmoothStep01(0.50f + 0.45f * N160[I] + 0.16f * N80[I])
				+ 0.9f * N40[I] + 0.22f * N20[I] + 0.08f * N10[I]);
			const float Mountain = bScaleMountain
				? MountainStrength * (61.0f * Ridge * (0.90f + 0.19f * N80[I] + 0.08f * N40[I] + 0.10f * FMath::Cos(U / 45.0f + Phase[1])) + 0.5f * Ridge * N20[I])
					+ HillStrength * (9.0f * Foothill + 20.0f * Hill1 + 14.0f * Hill2 + 2.4f * Foothill * N40[I])
				: 61.0f * Ridge * (0.90f + 0.19f * N80[I] + 0.08f * N40[I] + 0.10f * FMath::Cos(U / 45.0f + Phase[1]))
					+ 9.0f * Foothill + 20.0f * Hill1 + 14.0f * Hill2
					+ 2.4f * Foothill * N40[I] + 0.5f * Ridge * N20[I];

			const float Shore = 0.65f + 2.8f * SmoothStep01(Dist[I] / FMath::Clamp(11.0f + 6.0f * N80[I] + 3.0f * N40[I], 5.0f, 22.0f));
			const float Inner = SmoothStep01((Dist[I] - 4.0f) / FMath::Clamp(48.0f + 15.0f * N80[I] + 5.0f * N40[I], 26.0f, 68.0f));

			Raw[I] = Shore + Inner * (Low + Mountain);
		}
	}

	GaussianBlur(Raw, InN, TerrainSmoothness);

	// --- Final: where(land, max(raw,1), -min(16, sea*0.42)) -> clip[-16,cap] -> rint -> int16. ---
	for (int32 Y = 0; Y < InN; ++Y)
	{
		for (int32 X = 0; X < InN; ++X)
		{
			const int32 I = Y * InN + X;
			float H = Land[I] ? FMath::Max(Raw[I] * HeightScale, 1.0f) : -FMath::Min(16.0f, Sea[I] * 0.42f);
			H = FMath::Clamp(H, -16.0f, (float)Cap);
			Heights[I] = (int16)RintEven(H);
		}
	}
	return true;
}
