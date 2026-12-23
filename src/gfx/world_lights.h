// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace mc::gfx {

constexpr uint32_t kWorldLightBit   = 1u << 21;
constexpr uint32_t kWorldNormalBit  = 1u << 22;
constexpr uint32_t kWorldLightSlot  = 5u;
constexpr uint32_t kWorldLightCount = 128u;
constexpr uint32_t kWorldLightWords = kWorldLightCount / 32u;

struct WorldLight {
	float posInvR2[4];
	float rgbSpot[4];
	float dir[4];
};

// Each XY cell identifies candidate lights. The actual sphere/cone is tested in 3D by the pixel shader.
struct WorldLightGrid {
	float      xy[4]; // minX, minY, 16 / width, 16 / height
	uint32_t   cells[16 * 16][kWorldLightWords];
	WorldLight lights[kWorldLightCount];
};
static_assert(sizeof(WorldLight) == 48 && sizeof(WorldLightGrid) == 10256 && offsetof(WorldLightGrid, lights) == 4112);

struct WorldLightFrame {
	WorldLightGrid grid{};
	float          lo[3]{}, hi[3]{};
	uint32_t       count = 0;
	bool           sampled = false;

	void Reset() { count = 0; sampled = false; }

	bool Intersects(const float sphere[4]) const
	{
		if (!count) return false;
		for (int c = 0; c < 3; ++c) {
			if (sphere[c] + sphere[3] < lo[c] || sphere[c] - sphere[3] > hi[c]) return false;
		}
		return true;
	}
};

} // namespace mc::gfx
