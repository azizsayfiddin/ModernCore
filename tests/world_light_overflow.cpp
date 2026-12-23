// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Two vehicles with two strips each share the scene with a headlamp.
// The real render order can change the number of near red samples in the first 32 slots from 22 to 9.
#include "retained/world_light_overflow.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace mc;
using namespace mc::retained;

static int failures;
static void Check(bool ok, const char *why)
{
	if (!ok) { std::printf("FAIL: %s\n", why); ++failures; }
}

static void MakeScene(GamePointLight *a)
{
	for (int i = 0; i < 44; ++i) {
		const int row = i / 11;
		const bool far = row >= 2;
		const float u = .2f * (i % 11 - 5);
		auto &s = a[i];
		s.pos[0] = (far ? -28.f : 0.f) + u;
		s.pos[1] = (far ? 15.f : 0.f) + 2.5f * (row % 2);
		s.pos[2] = .36f;
		s.rgb[0] = .7584f;
		s.rgb[2] = far ? .7584f : 0.f;
		s.radius = 40.f;
		s.entity = far ? 2u : 1u;
	}
	a[44].type = 1u;
	a[44].pos[1] = 19.f;
	a[44].dir[1] = 1.f;
	a[44].rgb[1] = 1.f;
	a[44].radius = 20.f;
}

static int CountNear(const gfx::WorldLightFrame &frame)
{
	int n = 0;
	for (unsigned i = 0; i < frame.count; ++i) {
		const auto &s = frame.grid.lights[i];
		if (s.rgbSpot[0] > .7f && s.rgbSpot[2] == 0.f) ++n;
	}
	return n;
}

static void TestRejectedLights(const GamePointLight *scene)
{
	const float eye[3] = {0.f, -9.f, 2.f};
	static WorldLightOverflow extra;
	static WorldLightSet merged;
	static gfx::WorldLightFrame frame{};
	for (unsigned cap : {32u, 37u}) {
		extra.Reset();
		// Native entries already carry camera fade. Only the rejected tail is faded here.
		for (unsigned i = cap; i < 45u; ++i) extra.Add(77, cap, eye, scene[i]);
		extra.Build(frame, 77, scene, cap, merged);
		Check(frame.count == 45u && CountNear(frame) == 22, "failed to restore the missing registrations");
		extra.Build(frame, 77, scene, cap, merged);
		Check(frame.count == 45u && CountNear(frame) == 22, "same-frame replay changed source count");
		extra.Build(frame, 78, scene, cap, merged);
		Check(frame.count == cap, "overflow leaked to next frame");
		extra.Build(frame, 77, scene, cap - 1, merged);
		Check(frame.count == cap - 1, "overflow survived a table reset");
		extra.Build(frame, 77, nullptr, 0, merged);
		Check(!frame.count && frame.sampled, "empty scene retained overflow");
	}
	GamePointLight source{};
	source.radius = 5.f;
	source.rgb[0] = 1.f;
	source.pos[0] = 17.5f;
	const float origin[3]{};
	extra.Reset();
	extra.Add(1, 32, origin, source);
	Check(extra.lamps.count == 1u && std::abs(extra.lamps.lights[0].rgb[0] - .5f) < 1e-5f, "overflow misses native 75% camera fade");
	source.pos[0] = 20.f;
	extra.Add(1, 32, origin, source);
	Check(extra.lamps.count == 1u, "outside-camera source resurrected");
	source.pos[0] = 1.f;
	source.type = 2;
	extra.Add(1, 32, origin, source);
	Check(extra.lamps.count == 1u, "anti-light resurrected");
	extra.Reset();
	Check(!extra.lamps.count, "device reset left emitters behind");
	static WorldLightSet fwd, rev;
	for (unsigned i = 0; i < 257; ++i) {
		source.type = 0;
		source.pos[0] = float(i);
		fwd.Push(source, origin);
		source.pos[0] = float(256 - i);
		rev.Push(source, origin);
	}
	Check(fwd.count == gfx::kWorldLightCount && rev.count == fwd.count, "render-side budget");
	for (uint32_t i = 0; i < fwd.count; ++i)
		Check(fwd.lights[i].pos[0] < fwd.count && rev.lights[i].pos[0] < rev.count, "submission order evicted a nearer emitter");
}

static void TestRadiusAndCells()
{
	static GamePointLight rows[gfx::kWorldLightCount]{};
	static gfx::WorldLightFrame f{};
	for (unsigned i = 0; i < gfx::kWorldLightCount; ++i) {
		auto &s = rows[i];
		s.pos[0] = 4.f * float(i % 16);
		s.pos[1] = 4.f * float(i / 16);
		s.rgb[0] = 1.f;
		s.radius = 14.f;
	}
	BuildWorldLights(f, rows, gfx::kWorldLightCount);
	Check(f.count == gfx::kWorldLightCount, "world budget");
	for (unsigned i = 0; i < f.count; ++i) {
		const auto &p = f.grid.lights[i].posInvR2;
		const unsigned u = unsigned((p[0] - f.grid.xy[0]) * f.grid.xy[2]);
		const unsigned v = unsigned((p[1] - f.grid.xy[1]) * f.grid.xy[3]);
		Check(u < 16 && v < 16 && (f.grid.cells[16*v+u][i/32] & (1u << (i%32))), "grid word missed light centre");
		Check(std::abs(p[3] * 196.f - 1.f) < 1e-5f, "separated streetlights lost radius");
	}
	rows[1].pos[0] = .2f;
	rows[2].pos[0] = .4f;
	BuildWorldLights(f, rows, 3);
	Check(std::abs(f.grid.lights[0].posInvR2[3] * 196.f - 1.f) < 1e-5f, "nearby lights without ownership lost range");
	for (unsigned i = 0; i < 3; ++i) rows[i].entity = i + 1u;
	BuildWorldLights(f, rows, 3);
	Check(std::abs(f.grid.lights[0].posInvR2[3] * 196.f - 1.f) < 1e-5f, "independent lamps lost range");
	rows[2].rgb[1] = 1.f;
	for (unsigned i = 0; i < 3; ++i) rows[i].entity = 1u;
	BuildWorldLights(f, rows, 3);
	Check(std::abs(f.grid.lights[0].posInvR2[3] * 196.f - 1.f) < 1e-5f, "independent colour or lamp pair lost range");
	for (const auto &cell : f.grid.cells) Check(!(cell[1] | cell[2] | cell[3]), "stale candidates after grid shrank");
	for (unsigned i = 0; i < 3; ++i) { rows[i].type = 1; rows[i].dir[1] = 1.f; rows[i].rgb[1] = 0.f; }
	BuildWorldLights(f, rows, 3);
	Check(std::abs(f.grid.lights[0].posInvR2[3] * 196.f - 1.f) < 1e-5f, "directional cones lost range");
}

int main()
{
	TestRadiusAndCells();
	static GamePointLight scene[45]{};
	static gfx::WorldLightFrame a{}, b{};
	MakeScene(scene);
	std::rotate(scene, scene + 44, scene + 45);
	BuildWorldLights(a, scene, 45u);
	std::rotate(scene + 1, scene + 23, scene + 45);
	BuildWorldLights(b, scene, 45u);
	TestRejectedLights(scene);
	std::printf("Parking orders: %u/%u lights, %d/%d near red\n", a.count, b.count, CountNear(a), CountNear(b));
	Check(a.count == 45u && b.count == 45u, "lost point lights beyond the game's 32 slots");
	Check(CountNear(a) == 22 && CountNear(b) == 22, "camera order changed near illumination");
	for (unsigned i = 0; i < a.count; ++i) {
		const auto &s = a.grid.lights[i];
		const float r = 1.f / std::sqrt(s.posInvR2[3]);
		if (s.rgbSpot[3] > 0.f) Check(r == 20.f, "headlight range changed");
		else {
			Check(std::abs(r - 40.f / std::sqrt(22.f)) < 1e-4f, "dense lamps multiplied the illumination footprint");
			Check(s.rgbSpot[0] == .7584f, "dense lamp lost its peak intensity");
		}
	}
	return failures ? 1 : 0;
}
