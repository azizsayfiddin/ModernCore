// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include "debug_session.h"
#include <cstdio>

namespace mc {

// [SimThread -> report worker] Keep full-session totals independent of the detailed ring's retention.
struct DebugBreakdown {
	struct Cost {
		uint64_t total = 0, frame = 0;
		uint32_t calls = 0, worst = 0, seq = 0;
	};
	struct Group {
		uint32_t ticks = 0, valid = 0;
		double work = 0, game = 0, scene = 0, post = 0, budget = 0, pace = 0, slot = 0;
		double read = 0, map = 0, before = 0, textures = 0;
		uint32_t surface = 0, vertex = 0, index = 0, failed = 0, untimed = 0;
		uint64_t rigid = 0, skins = 0, bones = 0, pass = 0, text = 0, im3d = 0;
		Cost cost[TickActivity::Count]{};

		void Add(const DebugSimCpuSample &s, double target, bool manual)
		{
			++ticks;
			work += s.workMs;
			budget += target;
			pace += s.paceMs;
			slot += s.waitSlotMs;
			textures += s.texCrMs + s.texUpMs;
			if (s.sceneBeginQpc > 0 && s.sceneEndQpc > s.sceneBeginQpc) {
				++valid;
				game += s.gameMs;
				scene += s.sceneMs;
				post += s.endToPreMs;
			}
			rigid += s.rigid;
			skins += s.skinned;
			bones += s.skin.bones;
			pass += s.pass;
			text += s.worldText;
			im3d += s.im3d;
			const auto &r = s.readbacks;
			surface += r.count - r.vertex - r.index;
			vertex += r.vertex;
			index += r.index;
			failed += r.failed;
			untimed += r.untimedMap;
			read += r.totalMs;
			map += r.mapMs;
			before += r.beforeCopyMs;
			if (!manual) return;
			for (unsigned i = 0; i < TickActivity::Count; ++i) {
				if (!s.activity.calls[i]) continue;
				auto &c = cost[i];
				if (!c.calls || c.worst < s.activity.us[i]) {
					c.worst = s.activity.us[i];
					c.frame = s.frameId;
					c.seq = s.frameSeq;
				}
				c.calls += s.activity.calls[i];
				c.total += s.activity.us[i];
			}
		}
	};

	Group groups[4]{};
	void Record(const DebugSimCpuSample &s, bool manual)
	{
		const double budget = s.targetHz ? 1000.0 / s.targetHz : 0;
		const unsigned group = s.longGap ? 3 : !s.targetHz ? 2 : s.workMs > budget ? 1 : 0;
		groups[group].Add(s, budget, manual);
	}

	// [Report worker] Preserve supporting evidence even when the original row has left both rings.
	static void AppendIncident(std::string &out, const DebugSimCpuSample &s)
	{
		const auto &a = s.activity;
		const auto &p = s.drive.progress;
		char line[768];
		sprintf_s(line, "[MC_INCIDENT frame=%llu seq=%u syncUs=%u submitUs=%u pauseUs=%u worldUs=%u preUs=%u "
		          "hudUs=%u subUs=%u eventUs=%u padsUs=%u shaderKey=%llu shaderMaxUs=%u hitUs=%u missUs=%u "
		          "vb=%u ib=%u failed=%u skin=%u bones=%u empty=%u pass=%u target=%u rtAgeMs=%d "
		          "returnAgeMs=%d acceptedAgeMs=%d frameLo31=%u replay=%d remotePedsUs=%u remotePedsFullUs=%u subtickWorldUs=%u subtickAudioUs=%u]\n",
		          static_cast<unsigned long long>(s.frameId), s.frameSeq, a.us[TickActivity::Sync],
		          a.us[TickActivity::Submit], a.us[TickActivity::MainPause], a.us[TickActivity::World],
		          a.us[TickActivity::PreRender], a.us[TickActivity::Hud], a.us[TickActivity::Subtick],
		          a.us[TickActivity::GameEvent], a.us[TickActivity::Pads], static_cast<unsigned long long>(a.shaderKey),
		          a.shaderMaxUs, a.us[TickActivity::ShaderHit], a.us[TickActivity::ShaderMiss], s.readbacks.vertex,
		          s.readbacks.index, s.readbacks.failed, s.skinned, s.skin.bones, s.skin.empty, s.pass, s.targetHz,
		          p.renderAge, p.attemptAge, p.acceptedAge, p.acceptedFrame, p.replay,
		          a.us[TickActivity::RemotePeds], a.us[TickActivity::RemotePedsFull], a.us[TickActivity::SubtickWorld],
		          a.us[TickActivity::SubtickAudio]);
		out += line;
		if (!s.readbacks.submitTimed) return;
		using Phase = ReadbackPhaseTicks;
		const auto &us = s.readbacks.submitUs;
		sprintf_s(line, "[MC_READBACK_PHASES frame=%llu seq=%u calls=%u enqueueUs=%u queueUs=%u preExecUs=%u "
		          "execUs=%u prepareUs=%u copyUs=%u mapUs=%u finishUs=%u]\n",
		          static_cast<unsigned long long>(s.frameId), s.frameSeq, s.readbacks.submitTimed,
		          us[Phase::Enqueue], us[Phase::Queue], us[Phase::PreExec], us[Phase::Exec],
		          us[Phase::Prepare], us[Phase::Copy], us[Phase::Map], us[Phase::Finish]);
		out += line;
	}

	void Append(std::string &out, bool manual) const
	{
		static constexpr const char *classes[] = {"within", "over", "uncapped", "gap"};
		static constexpr const char *ops[] = {
			"world", "preRender", "hud", "subtick", "sync", "submit", "mainPause", "gameEvent", "pads",
			"shaderHit", "shaderMiss", "remotePeds", "remotePedsFull", "subtickWorld", "subtickAudio"
		};
		static_assert(sizeof(ops) / sizeof(*ops) == TickActivity::Count);
		out += "\n[MC_TIMING_V1 units=ms classBy=nonPaceWall phaseMean=validOnly operations=inclusive]\n";
		out += "  Wait, texture, shader and readback spans may overlap. Missing operations are unobserved.\n";
		char line[512];
		for (unsigned i = 0; i < 4; ++i) {
			const auto &g = groups[i];
			if (!g.ticks) continue;
			const double n = g.ticks;
			const double v = g.valid ? g.valid : 1;
			sprintf_s(line, "[MC_SIM class=%s ticks=%u valid=%u workMs=%.3f gameMs=%.3f sceneMs=%.3f postMs=%.3f "
			          "budgetMs=%.3f paceMs=%.3f slotMs=%.3f textureMs=%.3f]\n",
			          classes[i], g.ticks, g.valid, g.work / n, g.game / v, g.scene / v, g.post / v,
			          g.budget / n, g.pace / n, g.slot / n, g.textures / n);
			out += line;
			sprintf_s(line, "  mean rigid=%.1f skin=%.1f bones=%.1f pass=%.1f im3d=%.1f worldText=%.1f\n",
			          g.rigid / n, g.skins / n, manual ? g.bones / n : -1.0, g.pass / n, g.im3d / n, g.text / n);
			out += line;
			sprintf_s(line, "  reads surface=%u vb=%u ib=%u failed=%u untimedMap=%u totalMs=%.3f beforeCopyMs=%.3f mapMs=%.3f\n",
			          g.surface, g.vertex, g.index, g.failed, g.untimed, g.read, g.before, g.map);
			out += line;
			for (unsigned k = 0; k < TickActivity::Count; ++k) {
				const auto &c = g.cost[k];
				if (!c.calls) continue;
				sprintf_s(line, "  op=%s calls=%u totalUs=%llu worstTickUs=%u frame=%llu seq=%u meanUsPerTick=%.1f\n",
				          ops[k], c.calls, static_cast<unsigned long long>(c.total), c.worst,
				          static_cast<unsigned long long>(c.frame), c.seq, c.total / n);
				out += line;
			}
		}
		out += "[/MC_TIMING_V1]\n";
	}
};

} // namespace mc
