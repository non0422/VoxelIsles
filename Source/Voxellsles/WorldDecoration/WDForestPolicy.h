#pragma once

namespace WDTreePolicy
{
	inline float RootSpacing(float Block, float Requested, bool Beach)
	{
		const float Minimum = Block * (Beach ? 6.f : 2.f);
		return Requested > Minimum ? Requested : Minimum;
	}

	inline bool AcceptSurface(bool Beach, bool SelectedMesh)
	{
		return !Beach || SelectedMesh;
	}
}
