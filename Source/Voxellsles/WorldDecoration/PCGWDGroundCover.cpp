#include "PCGWDGroundCover.h"
#include "WDGroundCover.h"
#include "PCGComponent.h"
#include "PCGContext.h"
#include "PCGGraph.h"
#include "PCGNode.h"

class FPCGWDCoverElement final : public IPCGElement
{
public:
	bool CanExecuteOnlyOnMainThread(FPCGContext*) const override { return true; }
	bool IsCacheable(const UPCGSettings*) const override { return false; }
	bool ExecuteInternal(FPCGContext* Context) const override
	{
		const auto* Component=Cast<UPCGComponent>(Context->ExecutionSource.GetObject());
		if (auto* Owner=Component ? Cast<AWDGroundCoverGenerator>(Component->GetOwner()) : nullptr)
			Owner->ExecuteCover();
		return true;
	}
};

FPCGElementPtr UPCGWDGroundCoverSettings::CreateElement() const { return MakeShared<FPCGWDCoverElement>(); }
TArray<FPCGPinProperties> UPCGWDGroundCoverSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(TEXT("Out"),EPCGDataType::Point);
	return Pins;
}

