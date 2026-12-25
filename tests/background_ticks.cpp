// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "core/background_ticks.h"
#include <cstdio>

int main()
{
	int failures = 0;
	const auto check = [&](bool ok, const char *name) {
		std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
		failures += !ok;
	};
	mc::BackgroundTicks bg;
	auto e = bg.Advance(true, 9000.0f);
	check(!e.logGap && !e.returned, "a focused gap belongs to SIM_GAP");
	e = bg.Advance(false, 700.0f);
	check(!e.logGap && !e.returned, "so does the one that lost focus");
	bg.Advance(false, 10.0f);
	e = bg.Advance(false, 12000.0f);
	check(e.logGap && !e.returned && e.gaps == 1u && e.awayMs == 12010.0f, "a background gap is logged at once");
	e = bg.Advance(true, 10.0f);
	check(e.returned && !e.logGap && e.ticks == 3u && e.gaps == 1u && e.worstGapMs == 12000.0f && e.awayMs == 12020.0f, "the return sums up");
	check(!bg.Advance(true, 10.0f).returned, "only once");
	bg.Advance(false, 10.0f);
	e = bg.Advance(true, 60000.0f);
	check(e.logGap && e.returned && e.ticks == 1u && e.awayMs == 60000.0f, "a game frozen until the return");
	bg.Advance(false, 10.0f);
	uint32_t logged = 0u;
	for (int i = 0; i < 100; ++i) logged += bg.Advance(false, 1000.0f).logGap;
	check(logged == mc::BackgroundTicks::kLoggedGaps, "a long absence does not flood the log");
	check(bg.Advance(true, 10.0f).gaps == 100u, "but every gap is counted");
	return failures != 0;
}
