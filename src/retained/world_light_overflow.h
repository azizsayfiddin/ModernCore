// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include "world_lighting.h"

namespace mc::retained {

constexpr uint32_t kStockPointLights = 32u;

inline float EyeDistanceSq(const GamePointLight &s, const float eye[3])
{
	const float x = s.pos[0] - eye[0], y = s.pos[1] - eye[1], z = s.pos[2] - eye[2];
	return x*x + y*y + z*z;
}

// Only build a heap if the render-side budget is exhausted. Ties must not depend
// on which sector or vehicle GTA happened to pre-render first.
struct WorldLightSet {
	GamePointLight lights[gfx::kWorldLightCount];
	uint32_t count = 0;
	bool heap = false;

	void Clear() { count = 0; heap = false; }

	void Push(const GamePointLight &s, const float eye[3])
	{
		gfx::WorldLight test;
		if (!PackWorldLight(s, test)) return;
		if (count < gfx::kWorldLightCount) {
			lights[count++] = s;
			return;
		}
		auto nearer = [eye](const GamePointLight &a, const GamePointLight &b) {
			const float da = EyeDistanceSq(a, eye), db = EyeDistanceSq(b, eye);
			if (da != db) return da < db;
			for (int c = 0; c < 3; ++c) if (a.pos[c] != b.pos[c]) return a.pos[c] < b.pos[c];
			if (a.radius != b.radius) return a.radius > b.radius;
			for (int c = 0; c < 3; ++c) if (a.rgb[c] != b.rgb[c]) return a.rgb[c] > b.rgb[c];
			if (a.type != b.type) return a.type < b.type;
			if (a.type == 1) for (int c = 0; c < 3; ++c) if (a.dir[c] != b.dir[c]) return a.dir[c] < b.dir[c];
			return a.entity < b.entity;
		};
		if (!heap) {
			std::make_heap(lights, lights + count, nearer);
			heap = true;
		}
		if (!nearer(s, lights[0])) return;
		std::pop_heap(lights, lights + count, nearer);
		lights[count - 1] = s;
		std::push_heap(lights, lights + count, nearer);
	}
};

// [SimThread] GTA keeps the first registered lights, not the nearest. The original
// table stays authoritative for accepted requests, including any external changes.
struct WorldLightOverflow {
	WorldLightSet lamps;
	uint64_t frameId = 0;
	uint32_t nativeCount = 0;
	float eye[3]{};

	void Reset() { nativeCount = 0; lamps.Clear(); }
	bool Matches(uint64_t frame, uint32_t n) const { return n && n == nativeCount && frame == frameId; }

	void Add(uint64_t frame, uint32_t n, const float camera[3], GamePointLight s)
	{
		if (!Matches(frame, n)) {
			lamps.Clear();
			frameId = frame;
			nativeCount = n;
			std::memcpy(eye, camera, sizeof(eye));
		}
		if (n < kStockPointLights || s.type > 1 || !(s.radius > 0.f)) return;
		// GTA 1.0 US AddLight: the capacity check precedes the spherical test and distance fade.
		const float reach = s.radius + 15.f, d2 = EyeDistanceSq(s, eye);
		if (!(d2 < reach * reach) || !ValidLightFloat(d2)) return;
		if (d2 > .5625f * reach * reach) {
			const float fade = 4.f * (1.f - std::sqrt(d2) / reach);
			for (float &v : s.rgb) v *= fade;
		}
		lamps.Push(s, eye);
	}

	void Build(gfx::WorldLightFrame &out, uint64_t frame, const GamePointLight *native,
	           uint32_t n, WorldLightSet &scratch) const
	{
		if (!native || !lamps.count || !Matches(frame, n)) {
			BuildWorldLights(out, native, n);
			return;
		}
		scratch.Clear();
		for (uint32_t i = 0; i < n; ++i) scratch.Push(native[i], eye);
		for (uint32_t i = 0; i < lamps.count; ++i) scratch.Push(lamps.lights[i], eye);
		BuildWorldLights(out, scratch.lights, scratch.count);
	}
};

} // namespace mc::retained
