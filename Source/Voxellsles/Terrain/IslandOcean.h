#pragma once

#include "Ocean/IslandOceanActor.h"

namespace IslandOcean
{
	/** Creates or refreshes the console-managed ocean bound to this exact source. */
	AIslandOceanActor* SpawnOcean(UPCGComponent* Source, const FOceanParameters& Parameters);
}
