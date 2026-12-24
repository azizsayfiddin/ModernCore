// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "../core/rw_types.h"

namespace mc::sim {

inline void ScaleGlassPaneTurn(rw::RwV3d &turn, float timeStep)
{
	// GTA's timer uses 50 units per second; a stock 25 FPS tick turns the pane by the full delta.
	if (timeStep >= 2.0f) return;
	const float fraction = timeStep > 0.0f ? timeStep * 0.5f : 0.0f;
	turn.x *= fraction;
	turn.y *= fraction;
	turn.z *= fraction;
}

void InstallGlassPaneTiming();

} // namespace mc::sim
