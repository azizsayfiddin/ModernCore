// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc {

// [SimThread] Where an average tick goes. SIM_SPIKE shows single long ticks, not a game that is slow all the time.
class SimPhaseAverage {
public:
	struct Phases {
		float tick = 0.0f, game = 0.0f, scene = 0.0f, endToPresent = 0.0f, present = 0.0f, pace = 0.0f;
	};
	static constexpr uint32_t kMinTicks   = 20u;
	static constexpr uint32_t kMinPauseMs = 30000u;

	void Add(const Phases &p)
	{
		m_sum.tick += p.tick;
		m_sum.game += p.game;
		m_sum.scene += p.scene;
		m_sum.endToPresent += p.endToPresent;
		m_sum.present += p.present;
		m_sum.pace += p.pace;
		++m_ticks;
	}

	// Closes the window. True when the tick rate stayed 15% under the target and a line is due.
	bool Take(uint32_t targetHz, uint32_t nowMs, Phases &average, float &hz)
	{
		const Phases   sum   = m_sum;
		const uint32_t ticks = m_ticks;
		m_sum   = {};
		m_ticks = 0u;
		if (ticks < kMinTicks || targetHz == 0u || sum.tick <= 0.0f) return false;
		const float inv = 1.0f / static_cast<float>(ticks);
		average = { sum.tick * inv, sum.game * inv, sum.scene * inv, sum.endToPresent * inv, sum.present * inv, sum.pace * inv };
		hz      = 1000.0f / average.tick;
		if (hz >= static_cast<float>(targetHz) * 0.85f || (m_logged && nowMs - m_lastMs < kMinPauseMs)) return false;
		m_logged = true;
		m_lastMs = nowMs;
		return true;
	}

private:
	Phases   m_sum{};
	uint32_t m_ticks = 0u, m_lastMs = 0u;
	bool     m_logged = false;
};

} // namespace mc
