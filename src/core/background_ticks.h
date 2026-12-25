// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc {

// [SimThread] Ticks while the window is in the background. SIM_GAP covers only the focused game, but a client
// that stops ticking there stops sending packets too.
class BackgroundTicks {
public:
	static constexpr float    kGapMs      = 500.0f;
	static constexpr uint32_t kLoggedGaps = 8u;

	struct Event {
		bool     logGap = false, returned = false;
		double   awayMs = 0.0;
		float    worstGapMs = 0.0f;
		uint32_t ticks = 0u, gaps = 0u;
	};

	void Reset()
	{
		m_away = false;
		m_state = {};
	}

	// gapMs is the time since the previous tick.
	Event Advance(bool focused, float gapMs)
	{
		Event e{};
		if (focused && !m_away) return e;
		if (!m_away) {
			// This gap began in focus, SIM_GAP reports it.
			m_away = true;
			m_state = {};
			return e;
		}
		m_state.awayMs += gapMs;
		if (gapMs > m_state.worstGapMs) m_state.worstGapMs = gapMs;
		if (gapMs >= kGapMs) ++m_state.gaps;
		++m_state.ticks;
		e = m_state;
		e.logGap   = gapMs >= kGapMs && m_state.gaps <= kLoggedGaps;
		e.returned = focused;
		m_away     = !focused;
		return e;
	}

private:
	bool  m_away = false;
	Event m_state{};
};

} // namespace mc
