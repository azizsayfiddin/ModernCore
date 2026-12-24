// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sim/glass_pane_timing.h"
#include <cmath>
#include <cstdio>

using mc::rw::RwV3d;

struct PaneMotion {
	float angle, width;
};

PaneMotion SimulatePane(unsigned hz)
{
	// Model the native X/Y basis updates for a pane spinning about Z during the same 0.6 seconds.
	RwV3d axis{1.0f, 0.0f, 0.0f};
	float angle = 0.0f;
	for (unsigned tick = 0; tick < hz * 3u / 5u; ++tick) {
		RwV3d turn{-0.12f * axis.y, 0.12f * axis.x, 0.0f};
		mc::sim::ScaleGlassPaneTurn(turn, 50.0f / static_cast<float>(hz));
		const RwV3d next{axis.x + turn.x, axis.y + turn.y, axis.z};
		angle += std::atan2(axis.x * next.y - axis.y * next.x, axis.x * next.x + axis.y * next.y);
		axis = next;
	}
	return {angle, std::hypot(axis.x, axis.y)};
}

int main()
{
	const PaneMotion stock = SimulatePane(25), normal = SimulatePane(100), fast = SimulatePane(800);
	std::printf("25 Hz: %.3f rad %.3fx | 100 Hz: %.3f rad %.3fx | 800 Hz: %.3f rad %.3fx\n",
	            stock.angle, stock.width, normal.angle, normal.width, fast.angle, fast.width);
	const bool bounded = std::fabs(normal.angle - stock.angle) < 0.02f &&
	                     std::fabs(fast.angle - stock.angle) < 0.02f &&
	                     fast.width < 1.01f && normal.width <= stock.width;
	RwV3d slow{1.0f, -2.0f, 3.0f}, paused = slow;
	mc::sim::ScaleGlassPaneTurn(slow, 3.0f);
	mc::sim::ScaleGlassPaneTurn(paused, 0.0f);
	const bool limits = slow.x == 1.0f && slow.y == -2.0f && slow.z == 3.0f &&
	                    paused.x == 0.0f && paused.y == 0.0f && paused.z == 0.0f;
	return std::fabs(stock.width - 1.113f) < 0.002f && bounded && limits ? 0 : 1;
}
