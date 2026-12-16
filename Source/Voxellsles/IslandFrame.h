#pragma once
#if WITH_EDITOR
#include "RenderTimer.h"
#include "DynamicRHI.h"
#include "RHIStats.h"

struct FIslandFrame
{
	double Frame, Game, Render, RHI, GPU;
	int32 Draws, Primitives;
	static FIslandFrame Read(double Milliseconds)
	{
		return {Milliseconds, FPlatformTime::ToMilliseconds(GGameThreadTime),
			FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(GRHIThreadTime),
			FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()), GNumDrawCallsRHI[0], GNumPrimitivesDrawnRHI[0]};
	}
};
#endif
