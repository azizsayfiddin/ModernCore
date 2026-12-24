// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "glass_pane_timing.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"
#include <cstring>

namespace mc::sim {
namespace {

using CrossProductFn = rw::RwV3d *(__cdecl *)(rw::RwV3d *, const rw::RwV3d *, const rw::RwV3d *);

rw::RwV3d *__cdecl hkGlassPaneCrossProduct(rw::RwV3d *out, const rw::RwV3d *spin, const rw::RwV3d *axis)
{
	const auto crossProduct = reinterpret_cast<CrossProductFn>(gta::kGlassPaneCrossProduct);
	auto *result = crossProduct(out, spin, axis);
	ScaleGlassPaneTurn(*result, *reinterpret_cast<const float *>(gta::kTimerTimeStep));
	return result;
}

} // namespace

void InstallGlassPaneTiming()
{
	static bool installed = false;
	if (installed || !IsGta10US()) return;

	// Replace all three calls together only if the stock spin block still adds the unscaled cross products.
	static constexpr uint8_t expected[] = {
		0x8D, 0x7E, 0x54, 0xD9, 0x5E, 0x50, 0x8D, 0x4C, 0x24, 0x18, 0x57, 0x51,
		0xE8, 0x71, 0x1C, 0xE8, 0xFF, 0xD9, 0x44, 0x24, 0x20, 0xD8, 0x06, 0x8D,
		0x5E, 0x10, 0x53, 0x8D, 0x54, 0x24, 0x30, 0xD9, 0x1E, 0x57, 0xD9, 0x44,
		0x24, 0x2C, 0x52, 0xD8, 0x46, 0x04, 0xD9, 0x5E, 0x04, 0xD9, 0x44, 0x24,
		0x34, 0xD8, 0x46, 0x08, 0xD9, 0x5E, 0x08, 0xE8, 0x46, 0x1C, 0xE8, 0xFF,
		0x8B, 0x08, 0x89, 0x4C, 0x24, 0x2C, 0xD9, 0x44, 0x24, 0x2C, 0xD8, 0x03,
		0x8B, 0x50, 0x04, 0x89, 0x54, 0x24, 0x30, 0x8B, 0x40, 0x08, 0xD9, 0x1B,
		0x89, 0x44, 0x24, 0x34, 0xD9, 0x44, 0x24, 0x30, 0x8D, 0x5E, 0x20, 0xD8,
		0x46, 0x14, 0x53, 0x8D, 0x4C, 0x24, 0x3C, 0x57, 0xD9, 0x5E, 0x14, 0x51,
		0xD9, 0x44, 0x24, 0x40, 0xD8, 0x46, 0x18, 0xD9, 0x5E, 0x18, 0xE8, 0x07,
		0x1C, 0xE8, 0xFF,
	};
	static_assert(gta::kGlassPaneSpinCalls[2] + 5u - gta::kGlassPaneSpinBlock == sizeof(expected));
	uint8_t patch[sizeof(expected)];
	std::memcpy(patch, expected, sizeof(patch));
	for (const uintptr_t call : gta::kGlassPaneSpinCalls) {
		const auto rel = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&hkGlassPaneCrossProduct) - (call + 5u));
		std::memcpy(patch + (call - gta::kGlassPaneSpinBlock) + 1u, &rel, sizeof(rel));
	}

	installed = IsExecutableCodeAddr(gta::kGlassPaneCrossProduct) &&
	            IsReadableRange(reinterpret_cast<const void *>(gta::kTimerTimeStep), sizeof(float)) &&
	            PatchBytes(gta::kGlassPaneSpinBlock, expected, patch, sizeof(patch));
	if (installed)
		LogInfo("GlassPaneTiming: spin scaled by the game timestep");
	else
		LogWarn("GlassPaneTiming: stock spin block unavailable");
}

} // namespace mc::sim
