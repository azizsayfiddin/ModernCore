// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <d3d9.h>
#include <stdint.h>

namespace mc::gfx {

// The real beam position is not available here, so callers must never depend on it to make progress.
// Alternating InVBlank ends both "wait for VBlank" and "wait until VBlank is over" loops without a stall.
inline D3DRASTER_STATUS SimulateRasterStatus(uint32_t call, int64_t qpc, int64_t qpcFreq, uint32_t refreshHz, UINT height)
{
	D3DRASTER_STATUS st{};
	st.InVBlank = (call & 1u) == 0u;
	if (st.InVBlank || qpcFreq <= 0 || refreshHz == 0u || height == 0u) return st;
	const int64_t period = qpcFreq / refreshHz;
	// The line still has to move for code that waits for a part of the screen.
	if (period > 0) st.ScanLine = static_cast<UINT>((qpc % period) * height / period);
	return st;
}

} // namespace mc::gfx
