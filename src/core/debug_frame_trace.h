// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "debug_session.h"

#include <charconv>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

namespace mc {

// [SimThread, RenderThread] The caller serializes writes with g_extraLock.
// A row is published before SubmitSlot. Replays refer to the same sequence.
class DebugFrameTrace {
public:
	static constexpr uint32_t kCapacity = 8192;
	static constexpr size_t kBodyLimit = 1024u * 1024u;

	void Reset(bool manual)
	{
		*this = {};
		m_manual = manual;
		if (manual) m_rows.reset(new (std::nothrow) Row[kCapacity]);
	}

	bool Enabled() const { return m_rows != nullptr; }

	void Sim(const DebugSimCpuSample &s, uint32_t elapsedUs)
	{
		if (!m_rows) return;
		// Present finalizes replay eligibility after Sim(). Attribute it on the following tick only.
		if (m_count && s.frameId && s.previousReplayBlock && s.previousReplayBlock != UINT32_MAX) {
			auto &previous = m_rows[(m_count - 1) % kCapacity];
			if (previous.id == s.frameId - 1) previous.block = s.previousReplayBlock;
		}
		m_steps += s.activity.sectors.steps;
		m_stepUs += s.activity.sectors.stepUs;
		m_held += s.activity.sectors.deferred;
		auto &r = m_rows[m_count++ % kCapacity];
		r = {};
		r.us = elapsedUs;
		r.id = s.frameId;
		r.seq = s.frameSeq;
		r.drive.sim = s.drive;
		m_drive |= s.targetHz == 20 || s.drive.flags != 0 || s.vehicleStepCm >= 0;
		r.work = Us(s.workMs);
		r.game = Us(s.gameMs);
		r.scene = Us(s.sceneMs);
		r.post = Us(s.endToPreMs);
		r.pace = Us(s.paceMs);
		r.wait = Us(s.waitSlotMs);
		r.present = Us(s.presentMs);
		r.create = Us(s.texCrMs);
		r.upload = Us(s.texUpMs);
		r.rb = s.readbacks.count;
		r.rbUs = Us(s.readbacks.totalMs);
		r.mapUs = Us(s.readbacks.mapMs);
		r.target = s.targetHz;
		r.camera = s.cameraMode;
		r.gap = s.longGap;
		r.valid = s.sceneEndQpc > s.sceneBeginQpc;
		r.rigid = s.rigid;
		r.skin = s.skinned;
		r.im3d = s.im3d;
		r.pass = s.pass;
		r.text = s.worldText;
		r.capture = s.skin;
		memcpy(r.op, s.activity.us, sizeof(r.op));
		r.moveX = s.activity.moveX;
		r.moveY = s.activity.moveY;
		r.input = s.activity.inputMask;
		r.shaderKey = s.activity.shaderKey;
		r.shaderMax = s.activity.shaderMaxUs;
		r.cfMode = -1;
		r.vb = s.readbacks.vertex;
		r.ib = s.readbacks.index;
		r.failed = s.readbacks.failed;
		r.before = Us(s.readbacks.beforeCopyMs);
		r.step = s.vehicleStepCm >= 0 && s.vehicleStepCm < 214748364.0f
			? static_cast<int32_t>(s.vehicleStepCm * 10.0 + 0.5) : -1;
		r.cuts = (s.vehicleCut ? 1u : 0u) | (s.cameraCut ? 2u : 0u);
	}

	void Exec(const DebugExecSnapshot &s)
	{
		if (!m_rows) return;
		// Bound lookup even on an old pinned replay. Never associate by nearest time.
		for (uint32_t i = 0; i < m_count && i < 16; ++i) {
			auto &r = m_rows[(m_count - 1 - i) % kCapacity];
			if (r.seq != s.frameSeq) continue;
			if (s.clAbort) { ++r.aborts; return; }
			if (!s.prepSkip) {
				if (g_driveExec && g_driveExec->seq == s.frameSeq &&
				    g_driveExec->capture == g_debugCaptureId.load(std::memory_order_acquire)) {
					r.drive.Observe(*g_driveExec);
					m_drive = true;
				}
				r.cfMode = s.cfValid ? s.cfMode : 0;
				for (int c = 0; c < 3; ++c) {
					const float value = s.cfKRgb[c];
					r.cf[c] = s.cfValid && value >= -100 && value <= 100 ? static_cast<int32_t>(value * 10000.0f) : 0;
				}
			}
			if (s.clExec && !s.clRecord) { ++r.cached; return; }
			if (s.prepSkip) { ++r.prep; return; }
			if (s.isReplay) ++r.replays;
			else ++r.direct;
			r.render.submitted += s.skin.submitted;
			r.render.culled += s.skin.culled;
			r.render.rejected += s.skin.rejected;
			r.hud += s.hudSpans;
			r.width = s.rtW;
			r.height = s.rtH;
			return;
		}
		++m_unmatched;
	}

	// [Report worker] Keep a contiguous suffix and leave room for the other sections
	// in the uploader's 2 MiB tail. Report both ring and byte-budget losses.
	void Append(std::string &out) const
	{
		if (!m_manual) return;
		if (!m_rows) {
			out += "[MC_TRACE_V1 error=allocation]\n";
			return;
		}
		std::unique_ptr<char[]> body(new (std::nothrow) char[kBodyLimit]);
		if (!body) {
			out += "[MC_TRACE_V1 error=allocation]\n";
			return;
		}
		char *end = body.get() + kBodyLimit;
		char *begin = end;
		uint32_t kept = 0;
		while (kept < kCapacity && kept < m_count) {
			const auto &r = m_rows[(m_count - kept - 1) % kCapacity];
			char line[640];
			char *p = line;
			auto add = [&](auto value) {
				if (line + sizeof(line) - p < 22) return;
				p = std::to_chars(p, line + sizeof(line), value).ptr;
				*p++ = ',';
			};
			add(r.us); add(r.id); add(r.seq); add(r.work); add(r.game); add(r.scene);
			add(r.post); add(r.pace); add(r.wait); add(r.present); add(r.create); add(r.upload);
			add(r.rb); add(r.rbUs); add(r.mapUs); add(r.target); add(r.camera); add(r.gap); add(r.valid);
			add(r.rigid); add(r.skin); add(r.im3d); add(r.pass); add(r.text);
			add(r.capture.accepted); add(r.capture.native); add(r.capture.empty);
			add(r.capture.failedItems); add(r.capture.bones);
			add(r.direct); add(r.prep); add(r.replays); add(r.cached); add(r.aborts);
			add(r.render.submitted); add(r.render.culled); add(r.render.rejected);
			add(r.hud); add(r.width); add(r.height);
			add(r.capture.alphaZero); add(r.capture.noIndices); add(r.capture.geometryFallback);
			add(r.capture.poseFallback); add(r.capture.textureFallback); add(r.capture.offscreenNative);
			add(r.capture.emptyVerts); add(r.capture.emptyBones);
			p[-1] = '\n';
			if (p - line > begin - body.get()) break;
			begin -= p - line;
			memcpy(begin, line, p - line);
			++kept;
		}
		char header[160];
		sprintf_s(header, "[MC_TRACE_V1 total=%u kept=%u omitted=%u unmatchedExec=%u]\n",
		          m_count, kept, m_count - kept, m_unmatched);
		out += header;
		out += "elapsed_us,frame,seq,work_us,game_us,scene_us,post_us,pace_us,slot_us,present_us,create_us,upload_us,"
		       "readbacks,readback_us,map_us,target_hz,camera,gap,scene_valid,rigid,skin_items,im3d,pass,world_text,"
		       "skin_accepted,skin_native,skin_empty,skin_failed_items,bones,direct,prep,replay,cl_reuse,cl_abort,"
		       "skin_submitted,skin_culled,skin_rejected,hud_spans,rt_w,rt_h,"
		       "alpha_zero,no_indices,geometry_fallback,pose_fallback,texture_fallback,offscreen_native,empty_verts,empty_bones\n";
		out.append(begin, end);
		out += "[/MC_TRACE_V1]\n";
		// Reuse the worker's scratch buffer. A separate table preserves older CSV parsers.
		const size_t available = static_cast<size_t>(begin - body.get());
		const size_t limit = available < 162u * 1024u ? 160u * 1024u :
		                     available > 514u * 1024u ? 512u * 1024u : available - 2048u;
		char *activity = end;
		uint32_t rows = 0;
		while (rows < kept) {
			const auto &r = m_rows[(m_count - 1 - rows) % kCapacity];
			char line[448];
			char *p = line;
			auto add = [&](auto value) {
				p = std::to_chars(p, line + sizeof(line), value).ptr;
				*p++ = ',';
			};
			static_assert(2 * 21 + (TickActivity::Count + 15) * 12 < sizeof(line));
			add(r.id); add(r.seq);
			for (unsigned k = 0; k <= TickActivity::ShaderMiss; ++k) add(r.op[k]);
			add(r.vb); add(r.ib); add(r.failed); add(r.before); add(r.step); add(r.cuts);
			add(r.moveX); add(r.moveY); add(r.input); add(r.shaderKey); add(r.shaderMax);
			add(r.cfMode); add(r.cf[0]); add(r.cf[1]); add(r.cf[2]);
			add(r.op[TickActivity::RemotePeds]); add(r.op[TickActivity::RemotePedsFull]);
			add(r.op[TickActivity::SubtickWorld]); add(r.op[TickActivity::SubtickAudio]);
			p[-1] = '\n';
			if (static_cast<size_t>(end - activity + (p - line)) > limit) break;
			activity -= p - line;
			memcpy(activity, line, p - line);
			++rows;
		}
		sprintf_s(header, "[MC_ACTIVITY_V1 kept=%u omitted=%u times=us]\n", rows, m_count - rows);
		out += header;
		out += "frame,seq,world,pre_render,hud,subtick,sync,submit,main_pause,game_event,pads,shader_hit,shader_miss,"
		       "vb,ib,failed,before_copy,vehicle_step_mm,cut_mask,"
		       "move_x,move_y,input_mask,shader_key,shader_max,cf_mode,cf_r,cf_g,cf_b,remote_peds,remote_peds_full,subtick_world,subtick_audio\n";
		out.append(activity, end);
		out += "[/MC_ACTIVITY_V1]\n";
		const size_t before = out.size();
		if (m_steps || m_held) {
			sprintf_s(header, "[MC_STREAM_TOTAL steps=%llu stepUs=%llu heldForIdleEnd=%llu]\n", m_steps, m_stepUs, m_held);
			out += header;
		}
		// A normal sim interval can still contain an entire missed replay window.
		unsigned blocks = 0;
		for (unsigned i = 0; i < kept; ++i) {
			const auto &r = m_rows[(m_count - i - 1) % kCapacity];
			if (!r.block) continue;
			if (++blocks > 8) continue;
			sprintf_s(header, "[MC_REPLAY_BLOCK frame=%llu mask=0x%X readbacks=%u readbackUs=%u]\n",
			          r.id, r.block, r.rb, r.rbUs);
			out += header;
		}
		if (blocks > 8) {
			sprintf_s(header, "[MC_REPLAY_BLOCK omitted=%u]\n", blocks - 8);
			out += header;
		}
		if (!m_drive) return;
		// Reuse the space left by both CSV tables. Preserve the previous suffix budget
		// when those tables fill the body, including on high-frequency captures.
		const size_t used = static_cast<size_t>(end - activity) + 2048u + (out.size() - before);
		constexpr size_t kDriveSuffix = 192u * 1024u;
		const size_t driveLimit = available > used + kDriveSuffix ? available - used : kDriveSuffix;
		char *drive = end;
		uint32_t n = 0;
		while (n < kept) {
			const auto &r = m_rows[(m_count - 1 - n) % kCapacity];
			char line[640];
			const size_t size = r.drive.Write(line, r.id, r.seq);
			if (static_cast<size_t>(end - drive) + size > driveLimit) break;
			drive -= size;
			memcpy(drive, line, size);
			++n;
		}
		sprintf_s(header, "[MC_DRIVE_V1 kept=%u omitted=%u]\n", n, m_count - n);
		out += header;
		out += DebugDriveRow::kColumns;
		out.append(drive, end);
		out += "[/MC_DRIVE_V1]\n";
	}

private:
	static uint32_t Us(float ms)
	{
		if (!(ms > 0.0f)) return 0;
		return ms < 4294967.0f ? static_cast<uint32_t>(ms * 1000.0 + 0.5) : UINT32_MAX;
	}

	struct Row {
		DebugDriveRow drive;
		uint64_t id;
		uint32_t us, seq, work, game, scene, post, pace, wait, present, create, upload;
		uint32_t rb, rbUs, mapUs, target, gap, valid, rigid, skin, im3d, pass, text;
		int camera;
		DebugSkinCapture capture;
		uint32_t direct, prep, replays, cached, aborts, block;
		DebugSkinRender render;
		uint32_t hud, width, height;
		uint32_t op[TickActivity::Count], vb, ib, failed, before, cuts;
		int32_t step;
		int16_t moveX, moveY;
		uint32_t input, shaderMax;
		uint64_t shaderKey;
		int32_t cfMode, cf[3];
	};
	std::unique_ptr<Row[]> m_rows;
	uint32_t m_count = 0, m_unmatched = 0;
	uint64_t m_steps = 0, m_stepUs = 0, m_held = 0;
	bool m_manual = false;
	bool m_drive = false;
};

} // namespace mc
