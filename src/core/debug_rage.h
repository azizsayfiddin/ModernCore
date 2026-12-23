// Copyright (c) 2026 Softik Inquisitor. SPDX-License-Identifier: CC-BY-NC-SA-4.0
#pragma once

#include "debug_jitter.h"
#include "debug_session.h"
#include <array>
#include <charconv>
#include <memory>
#include <new>
#include <windows.h>

namespace mc {

// [Session lock -> report worker] A sequence describes GPU work. A frame describes simulation.
// Present and Execute are not 1:1, so never attach the last execution to a later Present.
class DebugRage {
public:
	static constexpr uint32_t kCapacity = 65536;

	void Start()
	{
		m_rows.reset(new (std::nothrow) Event[kCapacity]);
		m_count = 0;
		LARGE_INTEGER freq{};
		QueryPerformanceFrequency(&freq);
		m_scale = 1e6 / freq.QuadPart;
		QueryPerformanceCounter(&m_origin);
	}

	bool Enabled() const { return m_rows != nullptr; }

	void Sim(uint64_t frame, float dt, float pace, float present, uint32_t target,
	         float create, float upload, uint32_t rb, uint32_t fonts)
	{
		auto &e = Next('S', frame);
		const auto us = DebugJitter::Us;
		e.data = {us(dt), us(pace), us(present), target, us(create), us(upload), rb, fonts};
	}

	void Display(const DebugDisplayFrame &d, bool replay, float dt, float exec, float present,
	             float gpu, uint32_t bytes)
	{
		auto &e = Next('P', d.frameId);
		const auto us = DebugJitter::Us;
		e.data = {us(dt), us(exec), us(present), us(d.gpuPaceMs), us(gpu), bytes, replay, d.focused};
	}

	void SubmitReadback(uint64_t frame, uint32_t seq, uint32_t width, uint32_t height, bool ok,
	                     const ReadbackPhaseTicks &phases)
	{
		auto &e = Next('R', frame);
		e.data = {seq, width, height, ok};
		for (unsigned i = 0; i < phases.ticks.size(); ++i)
			e.data[i + 4] = ReadbackPhaseTicks::ToUs(phases.ticks[i], m_scale);
	}

	void Exec(const DebugExecSnapshot &s)
	{
		auto &e = Next('E', s.frameSeq);
		const uint32_t flags = static_cast<uint32_t>(s.isReplay) | (s.prepSkip << 1) | (s.clRecord << 2) | (s.clExec << 3) |
		                       (s.clAbort << 4) | (s.directToBb << 5) | (s.reusesOffscreenRt << 6) |
		                       (s.bindsMainAsSrv << 7) | (s.overwritesMainFirst << 8);
		const auto *d = g_driveExec;
		const bool valid = d && d->seq == s.frameSeq && d->capture == g_debugCaptureId.load(std::memory_order_relaxed);
		e.data = {flags, s.rtW, s.rtH, s.passDraws, s.hudSpans, s.skin.submitted, s.skin.culled, s.skin.rejected,
		          s.cfValid ? s.cfMode : 0u, valid ? 1u : 0u};
		if (valid) {
			e.alpha = DriveMilli(d->alpha);
			e.yaw = DriveMilli(d->yaw);
			e.pose = DriveMilli(d->poseAlpha);
			e.data[10] = d->live;
			e.data[11] = d->pose;
			e.data[12] = d->applied;
			e.data[13] = d->reasons;
			e.data[14] = DebugJitter::Us(d->ageMs);
			e.data[15] = DebugJitter::Us(d->dtMs);
			e.data[16] = DebugJitter::Us(d->stepM);
			e.data[17] = d->reversed;
			e.data[18] = d->radar + d->cachedRadar;
			e.data[19] = d->emptyClip;
			e.data[20] = d->hiZ;
			e.data[21] = d->cpuCut;
		}
	}

	void Index(std::string &out) const
	{
		char line[128];
		const uint32_t kept = m_count < kCapacity ? m_count : kCapacity;
		sprintf_s(line, "[MC_RAGE_INDEX total=%u kept=%u omitted=%u]\n", m_count, kept, m_count - kept);
		out += line;
	}

	// Stream bounded chunks before the regular summary. Large local captures must not evict
	// build identity or the diagnostic tables from the uploader's two MiB suffix.
	bool Write(HANDLE file) const
	{
		if (!m_rows) return false;
		std::string chunk;
		chunk.reserve(66000);
		auto flush = [&]() {
			DWORD written = 0;
			if (!WriteFile(file, chunk.data(), static_cast<DWORD>(chunk.size()), &written, nullptr) ||
			    written != chunk.size()) return false;
			chunk.clear();
			return true;
		};
		chunk += "[MC_RAGE_V1 times=us]\n";
		const uint32_t start = m_count > kCapacity ? m_count - kCapacity : 0;
		for (uint32_t i = start; i < m_count; ++i) {
			const auto &e = m_rows[i % kCapacity];
			char line[384];
			char *p = line;
			*p++ = e.kind;
			auto add = [&](auto v) {
				*p++ = ',';
				p = std::to_chars(p, line + sizeof(line), v).ptr;
			};
			static_assert(1 + 21 + 12 * 27 + 1 <= sizeof(line));
			add(i + 1); add(e.elapsed); add(e.id);
			const int n = e.kind == 'E' ? 22 : e.kind == 'R' ? (4 + ReadbackPhaseTicks::Count) : 8;
			for (int k = 0; k < n; ++k) add(e.data[k]);
			if (e.kind == 'E') { add(e.alpha); add(e.yaw); add(e.pose); }
			*p++ = '\n';
			chunk.append(line, p);
			if (chunk.size() >= 65536 && !flush()) return false;
		}
		chunk += "[/MC_RAGE_V1]\n";
		return flush();
	}

private:
	struct Event {
		uint64_t id;
		uint32_t elapsed;
		std::array<uint32_t, 22> data;
		int32_t alpha, yaw, pose;
		char kind;
	};
	static_assert(sizeof(Event) <= 120);
	Event &Next(char kind, uint64_t id)
	{
		LARGE_INTEGER now{};
		QueryPerformanceCounter(&now);
		auto &e = m_rows[m_count++ % kCapacity];
		e.id = id;
		e.kind = kind;
		e.alpha = e.yaw = e.pose = 0;
		const double timestamp = (now.QuadPart - m_origin.QuadPart) * m_scale;
		e.elapsed = timestamp > 0 && timestamp < UINT32_MAX ? static_cast<uint32_t>(timestamp) : 0;
		return e;
	}

	std::unique_ptr<Event[]> m_rows;
	uint32_t m_count = 0;
	LARGE_INTEGER m_origin{};
	double m_scale = 0;
};

} // namespace mc
