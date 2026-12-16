#pragma once
#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "PCGWDGroundCover.generated.h"

UCLASS()
class UPCGWDGroundCoverSettings : public UPCGSettings
{
	GENERATED_BODY()
protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override { return {}; }
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};
