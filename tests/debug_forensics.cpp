// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Regression test: zero-overhead forensic debug recorders, auto-anomaly flags
// ([VSYNC-LOCK], [REPLAY-BLOCKED], [TEARING-INACTIVE]), Reset ring wrap-around,
// and [7n]/[7o]/[7p]/[7q] report formatting.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <string>

#include "core/config.h"
#include "core/debug_cpu_profiler.h"
#include "core/debug_session.h"
#include "retained/local_live_pose.h"

namespace mc {

Config g_cfg{};
std::atomic<bool> g_debugSessionActive{ false };
uint32_t GetMaxFps() { return g_cfg.maxFps; }
void SetMaxFps(uint32_t fps, bool) { g_cfg.maxFps = fps; }

void StartCpuProfiler(uint32_t) {}
void StopCpuProfiler() {}
void AppendCpuProfilerReport(std::string &, double, const DebugSimCpuSample *, uint32_t) {}

namespace retained {
LocalLivePoseStats ReadLocalLivePoseStats() { return {}; }
void ResetLocalLivePoseStats() {}
} // namespace retained
} // namespace mc

namespace {
const HWND kTestHwnd = reinterpret_cast<HWND>(1);
const HMONITOR kPrimary = reinterpret_cast<HMONITOR>(11);
const HMONITOR kGameMonitor = reinterpret_cast<HMONITOR>(12);

int legacyStyleCalls = 0;
[[maybe_unused]] LONG TestMissingStyle(HWND, int) { ++legacyStyleCalls; return 0; }
BOOL TestWindowInfo(HWND hwnd, WINDOWINFO *info)
{
	if (hwnd != kTestHwnd || info->cbSize != sizeof(*info)) return FALSE;
	info->rcClient = {-2560, 0, 0, 1440};
	info->rcWindow = {-2568, -31, 8, 1448};
	info->dwStyle = WS_POPUP | WS_VISIBLE;
	info->dwExStyle = WS_EX_APPWINDOW;
	return TRUE;
}
HMONITOR TestMonitorFromWindow(HWND hwnd, DWORD)
{
	return hwnd == kTestHwnd ? kGameMonitor : nullptr;
}

BOOL TestEnumMonitors(HDC, LPCRECT, MONITORENUMPROC callback, LPARAM context)
{
	RECT primary{0, 0, 1920, 1080}, secondary{-2560, 0, 0, 1440};
	return callback(kPrimary, nullptr, &primary, context) &&
	       callback(kGameMonitor, nullptr, &secondary, context);
}

BOOL TestMonitorInfo(HMONITOR monitor, LPMONITORINFO info)
{
	if (info->cbSize != sizeof(MONITORINFOEXW)) return FALSE;
	auto *display = reinterpret_cast<MONITORINFOEXW *>(info);
	const bool primary = monitor == kPrimary;
	display->dwFlags = primary ? MONITORINFOF_PRIMARY : 0u;
	wcscpy_s(display->szDevice, primary ? L"TestPrimary" : L"TestSecondary");
	return TRUE;
}

BOOL TestDisplaySettings(LPCWSTR device, DWORD, DEVMODEW *mode)
{
	const bool primary = !device || std::wcscmp(device, L"TestPrimary") == 0;
	mode->dmPelsWidth = primary ? 1920u : 2560u;
	mode->dmPelsHeight = primary ? 1080u : 1440u;
	mode->dmDisplayFrequency = primary ? 240u : 60u;
	return TRUE;
}
} // namespace

// Compile the REAL debug_session_extra.cpp directly into the test binary.
#define GetWindowLongA TestMissingStyle
#define GetWindowInfo TestWindowInfo
#define MonitorFromWindow TestMonitorFromWindow
#define EnumDisplayMonitors TestEnumMonitors
#define GetMonitorInfoW TestMonitorInfo
#define EnumDisplaySettingsW TestDisplaySettings
#include "../src/core/debug_session_extra.cpp"
#undef GetWindowInfo
#undef GetWindowLongA
#undef EnumDisplaySettingsW
#undef GetMonitorInfoW
#undef EnumDisplayMonitors
#undef MonitorFromWindow

namespace {

int g_fails = 0;

void Check(bool cond, const char *fmt, ...)
{
	if (!cond) {
		++g_fails;
		va_list ap; va_start(ap, fmt);
		fprintf(stderr, "[FAIL] "); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n");
		va_end(ap);
	}
}

void TestInactiveZeroOpAndResetRing()
{
	mc::g_debugSessionActive.store(false, std::memory_order_relaxed);
	mc::DebugSessionExtraReset(false);

	// Hot-path calls while inactive must be ignored cleanly.
	mc::DebugSessionRecordPresentDetail(1u, 0u, 16.6f, 2u, true, 180u, false, 60u);
	mc::DebugSessionRecordReplaySkip(4u);
	mc::DebugSessionRecordVisualDraw(true, 3u, 0u, 50.0f, 150.0f, 0xFF6699E6u, 1u, true, true, true);
	mc::DebugSessionRecordMsaaFrame(8u, true, 1920u, 1080u);
	mc::DebugSessionRecordBlitGamma();

	std::string flagsOut;
	int flagCnt = 0;
	mc::DebugSessionExtraAppendFlags(flagsOut, flagCnt);
	Check(flagCnt == 0, "Inactive session must emit 0 anomaly flags (got %d: %s)", flagCnt, flagsOut.c_str());

	// Reset events record persistently even before /mc debug starts (16 events -> ring wraps keeping last 12).
	for (uint32_t i = 0u; i < 16u; ++i)
		mc::DebugSessionRecordResetEvent(2000u + i, 1111u, (i & 1u) == 0u, (i & 1u) != 0u, 0u, "TestReset");
	std::string rep;
	mc::DebugSessionExtraAppendReport(rep);
	Check(rep.find("ResetHistory (total=16, showing last 12)") != std::string::npos,
	      "ResetHistory ring wrap header missing");
	Check(rep.find("2015x1111") != std::string::npos && rep.find("2000x1111") == std::string::npos,
	      "ResetHistory ring did not evict oldest entries cleanly");
}

void TestFullTickBudget()
{
	// #87691 schedules full frames at 250 Hz, with lightweight subticks at 500 Hz.
	mc::g_cfg.simHz = 500u;
	mc::DebugSimBudget slow{};
	slow.Add(250u, 4.63f, 0.14f, 1.05f);
	Check(slow.BelowTarget(), "215.8 Hz must be reported below the 250 Hz full-frame target");
	Check(!slow.CpuBound(), "A blocked submission was charged to simulation CPU work");
	Check(slow.TargetHz() == 250.0, "Subticks inflated the full-frame target");

	mc::DebugSimBudget capped{};
	capped.Add(250u, 4.0f, 0.5f, 0.1f);
	capped.Add(100u, 10.0f, 6.5f, 0.1f);
	Check(!capped.BelowTarget(), "A cap change within the session created a false slowdown");
	Check(capped.TargetHz() > 142.8 && capped.TargetHz() < 142.9, "Targets must be weighted by period");
	mc::DebugSimBudget heavy{};
	heavy.Add(250u, 6.0f, 0.0f, 0.1f);
	Check(heavy.BelowTarget() && heavy.CpuBound(), "Slow CPU work went undetected");
	mc::DebugSimBudget uncapped{};
	uncapped.Add(0u, 16.0f, 0.0f, 0.2f);
	Check(!uncapped.BelowTarget() && uncapped.TargetHz() == 0.0, "Unpaced frames have no missed deadline");
}

void TestTearingEligibility()
{
	mc::g_debugSessionActive.store(true, std::memory_order_relaxed);
	mc::g_cfg.allowTearing = true;
	auto flagged = [](bool exclusive, uint32_t cap, uint32_t flags) {
		mc::DebugSessionExtraReset(false);
		mc::SetMaxFps(cap, false);
		for (int i = 0; i < 60; ++i)
			mc::DebugSessionRecordPresentDetail(0u, flags, 3.30f, 2u, false, 0u, exclusive, 144u);
		std::string out;
		int count = 0;
		mc::DebugSessionExtraAppendFlags(out, count);
		return out.find("[TEARING-INACTIVE]") != std::string::npos;
	};
	Check(!flagged(true, 250u, 0u), "#87691 exclusive fullscreen must omit the windowed tearing flag");
	Check(!flagged(false, 144u, 0u), "Capped at refresh is intentionally tear-free");
	Check(flagged(false, 250u, 0u), "Missing tearing on eligible windowed frames must be reported");
	Check(!flagged(false, 250u, 0x200u), "A working tearing flag triggered an alert");
	mc::g_debugSessionActive.store(false, std::memory_order_relaxed);
}

void TestManualTrace()
{
	for (bool manual : {true, false}) {
		mc::DebugSessionExtraReset(manual);
		mc::g_debugSessionActive.store(true);
		mc::DebugSimCpuSample s{};
		s.frameId = 54511;
		s.frameSeq = 804;
		s.workMs = 46.76f;
		s.gameMs = 10.2f;
		s.sceneMs = 36.24f;
		s.activity.us[mc::TickActivity::RemotePedsFull] = 642;
		s.activity.us[mc::TickActivity::SubtickWorld] = 1740;
		s.activity.us[mc::TickActivity::SubtickAudio] = 240;
		s.skin = {49, 3, 0, 7, 333, 8, 4, 1, 0, 1, 1};
		s.skin.Empty(1340, 46);
		s.skin.Empty(200, 19);
		mc::DebugSessionRecordSimCpu(s);
		mc::DebugExecSnapshot exec{};
		exec.frameSeq = 803;
		mc::DebugSessionTraceExec(exec);
		exec.frameSeq = 804;
		exec.prepSkip = true;
		mc::DebugSessionTraceExec(exec);
		exec.prepSkip = false;
		exec.isReplay = true;
		exec.skin = {78, 9, 4};
		exec.clAbort = true;
		mc::DebugSessionTraceExec(exec);
		exec.clAbort = false;
		exec.clRecord = exec.clExec = true;
		mc::DebugSessionTraceExec(exec);
		exec.clRecord = false;
		mc::DebugSessionTraceExec(exec);
		mc::g_debugSessionActive.store(false);
		std::string out;
		mc::DebugSessionExtraAppendReport(out);
		Check((out.find("[MC_TRACE_V1 ") != std::string::npos) == manual, "Trace must be manual-only");
		Check((out.find(",54511,804,46760,10200,36240,") != std::string::npos) == manual,
		      "Missing per-tick timings linked to frame and submission");
		if (manual) {
			Check(out.find("move_x,move_y,input_mask,shader_key,shader_max,cf_mode,cf_r,cf_g,cf_b") != out.npos,
			      "No movement state, expensive shader or colour filter on tick");
			Check(out.find("cf_b,remote_peds,remote_peds_full,subtick_world,subtick_audio\n") != out.npos &&
			      out.find(",0,642,1740,240\n[/MC_ACTIVITY_V1]") != out.npos, "Missing crowd or subtick timing");
			Check(out.find("alpha_zero,no_indices,geometry_fallback,pose_fallback,texture_fallback,offscreen_native,empty_verts,empty_bones") != std::string::npos,
			      "Empty and native skin decisions are indistinguishable");
			Check(out.find("kept=1 omitted=0 unmatchedExec=1]") != std::string::npos, "Old replay joined to wrong tick");
			Check(out.find(",49,3,2,7,333,0,1,1,1,1,78,9,4,0,0,0,8,4,1,0,1,1,1340,46\n") != std::string::npos,
			      "Incorrect capture, replay or CL reuse attribution");
		}
	}
	mc::DebugFrameTrace ring;
	ring.Reset(true);
	for (uint32_t i = 0; i < mc::DebugFrameTrace::kCapacity + 2; ++i) {
		mc::DebugSimCpuSample s{};
		s.frameId = i;
		s.frameSeq = i;
		ring.Sim(s, i);
	}
	std::string out;
	ring.Append(out);
	Check(out.find("total=8194 kept=8192 omitted=2") != std::string::npos, "Ring loss not reported");
	Check(out.find("\n2,2,2,") < out.find("\n8193,8193,8193,") && out.find("\n1,1,1,") == std::string::npos,
	      "Trace is not chronological after wrapping");
	Check(out.size() < mc::DebugFrameTrace::kBodyLimit + 1024u, "Trace exceeds upload budget");
}

void TestEarlyIncident()
{
	using namespace mc;
	DebugSessionExtraReset(true);
	g_debugSessionActive.store(true);
	DebugSimCpuSample s{};
	s.frameId = 40;
	s.frameSeq = 7;
	s.workMs = 125;
	s.activity.us[TickActivity::Sync] = 73000;
	s.activity.calls[TickActivity::Sync] = 2;
	s.activity.us[TickActivity::RemotePedsFull] = 642;
	s.activity.calls[TickActivity::RemotePedsFull] = 1;
	s.activity.shaderKey = 567;
	s.activity.shaderMaxUs = 32000;
	DebugSessionRecordSimCpu(s);
	s = {};
	s.workMs = 3;
	for (unsigned i = 0; i < 12000; ++i) {
		s.frameId = 41 + i;
		s.frameSeq = 8 + i;
		DebugSessionRecordSimCpu(s);
	}
	g_debugSessionActive.store(false);
	std::string out;
	DebugSessionExtraAppendReport(out);
	Check(out.size() < 2 * 1024 * 1024 && out.find("[MC_INCIDENT frame=40 seq=7 syncUs=73000") != out.npos &&
	      out.find("shaderKey=567 shaderMaxUs=32000") != out.npos, "Wrapped away first stall context");
	Check(out.find("remotePedsUs=0 remotePedsFullUs=642 subtickWorldUs=0 subtickAudioUs=0]") != out.npos &&
	      out.find("op=remotePedsFull calls=1 totalUs=642 worstTickUs=642 frame=40 seq=7") != out.npos,
	      "Wrapped away the worst remote-ped sampling cost");
}

void TestIntervalCosts()
{
	using namespace mc;
	TickTimers timers{};
	timers.Add(TickActivity::Hud, 10);
	timers.Add(TickActivity::Hud, 20);
	timers.Pad(-99, 41, true, false, false);
	timers.shaderKey = 852;
	timers.shaderMax = 40;
	const auto elapsed = timers.Take(10000000);
	Check(elapsed.moveX == -99 && elapsed.moveY == 41 && elapsed.inputMask == 3 &&
	      elapsed.shaderKey == 852 && elapsed.shaderMaxUs == 4 && !timers.inputMask, "Input or shader crossed a tick");
	Check(elapsed.us[TickActivity::Hud] == 3 && elapsed.calls[TickActivity::Hud] == 2 &&
	      timers.Take(10000000).us[TickActivity::Hud] == 0, "HUD spans leaked across ticks");
	FrameReadbacks reads{};
	for (int i = 0; i < 12; ++i)
		reads.Record(77, 100, 200, {110, 125, 175},
		             i < 2 ? ReadbackKind::Surface : i < 7 ? ReadbackKind::Vertex : ReadbackKind::Index, i != 11);
	const auto r = reads.Sample(77, 0.01);
	Check(r.count == 12 && r.vertex == 5 && r.index == 5 && r.failed == 1 && r.mapMs == 6 &&
	      r.totalMs == 12 && !reads.Sample(78, 0.01).count, "Missing or cross-frame GPU readback");
	DebugSessionExtraReset(true);
	g_debugSessionActive.store(true);
	DebugSimCpuSample s{};
	s.frameId = 77;
	s.frameSeq = 107;
	s.targetHz = 100;
	s.workMs = 14;
	s.readbacks = r;
	s.activity = elapsed;
	s.activity.us[TickActivity::Sync] = 12000;
	s.activity.calls[TickActivity::Sync] = 12;
	DebugSessionRecordSimCpu(s);
	DebugExecSnapshot exec{};
	exec.frameSeq = 107;
	exec.cfValid = true;
	exec.cfMode = 2;
	exec.cfKRgb[1] = 0.75f;
	DebugSessionTraceExec(exec);
	g_debugSessionActive.store(false);
	std::string out;
	DebugSessionExtraAppendReport(out);
	Check(out.find("surface=2 vb=5 ib=5 failed=1") != out.npos, "Unclassified buffer reads");
	Check(out.find("op=sync calls=12 totalUs=12000 worstTickUs=12000 frame=77 seq=107") != out.npos,
	      "Zero slot time must not hide a blocked sync");
	Check(out.find(",-99,41,3,852,4,2,0,7500,0,0,0,0,0\n") != out.npos, "Wrong player input, shader or colour filter");
	Check(out.find("\n77,107,0,0,3,0,12000,") != out.npos, "Missing tick-to-activity link");
}

void TestTickCoverage()
{
	using namespace mc;
	for (bool manual : {true, false}) {
		DebugSessionExtraReset(manual);
		g_debugSessionActive.store(true);
		DebugSimCpuSample s{};
		s.frameId = 90;
		s.frameSeq = 40;
		s.targetHz = 100;
		s.workMs = 28;
		s.gameMs = 25;
		s.sceneMs = 3;
		s.sceneBeginQpc = 300;
		s.sceneEndQpc = 330;
		s.skin.bones = 450;
		s.readbacks = {2, 4, 1, 2, 3};
		DebugSessionRecordSimCpu(s);
		++s.frameId;
		++s.frameSeq;
		s.workMs = 6;
		s.gameMs = 3;
		s.paceMs = 4;
		s.readbacks = {};
		DebugSessionRecordSimCpu(s);
		s.longGap = true;
		s.workMs = 660;
		DebugSessionRecordSimCpu(s);
		g_debugSessionActive.store(false);
		std::string out;
		DebugSessionExtraAppendReport(out);
		Check(out.find("[MC_SIM class=over ticks=1 valid=1 workMs=28.000 gameMs=25.000 sceneMs=3.000") != out.npos,
		      "25ms before scene wrongly hidden by scene-only diagnostics");
		Check(out.find("[MC_SIM class=within ticks=1 valid=1 workMs=6.000") != out.npos, "Normal tick lost");
		Check(out.find("[MC_SIM class=gap ticks=1") != out.npos, "Focused gap mixed into ordinary misses");
		Check((out.find("[MC_ACTIVITY_V1") != out.npos) == manual, "Detailed activity must be manual only");
	}
}

void TestActiveForensicsAndAutoFlags()
{
	mc::g_cfg = mc::Config{};
	mc::g_debugSessionActive.store(true, std::memory_order_relaxed);
	mc::DebugSessionExtraReset(false);
	mc::DebugSessionSetDnExtMod(true);

	// Simulate 60Hz VSync lock + blocked Replay (noLiveView) + Amazing fog + MSAA 4x + radar stencil + gamma.
	for (int i = 0; i < 60; ++i) {
		mc::DebugSessionRecordPresentDetail(0u, 0u, 16.5f, 1u, true, 165u, false, 60u);
		mc::DebugSessionRecordReplaySkip(4u); // noLiveView
	}
	mc::DebugSessionRecordVisualDraw(true, 3u, 0u, 50.0f, 150.0f, 0xFF6699E6u, 1u, true, true, false);
	mc::DebugSessionRecordMsaaFrame(4u, true, 1920u, 1080u);
	mc::DebugSessionRecordBlitGamma();

	std::string flagsOut;
	int flagCnt = 0;
	mc::DebugSessionExtraAppendFlags(flagsOut, flagCnt);
	Check(flagsOut.find("[VSYNC-LOCK]") != std::string::npos, "Expected [VSYNC-LOCK] flag, got: %s", flagsOut.c_str());
	Check(flagsOut.find("[REPLAY-BLOCKED]") != std::string::npos && flagsOut.find("topSkip=noLiveView=60") != std::string::npos,
	      "Expected [REPLAY-BLOCKED] with topSkip=noLiveView=60, got: %s", flagsOut.c_str());

	mc::DebugSessionSetHwnd(kTestHwnd);
	std::string rep;
	mc::DebugSessionExtraAppendReport(rep);
	mc::DebugSessionSetHwnd(nullptr);
	Check(legacyStyleCalls == 0, "Background report made %d individual style queries", legacyStyleCalls);
	Check(rep.find("Client=2560x1440 WinRect=(-2568,-31..8,1448) Style=0x90000000 Ex=0x00040000") != std::string::npos,
	      "Missing consistent window geometry and styles");
	Check(rep.find("[7n. PRESENT / FPS-CAP / REPLAY-GATE FORENSICS]") != std::string::npos, "Missing [7n]");
	Check(rep.find("[7o. VISUAL STATE: FOG / GAMMA / MSAA / STENCIL / PRELIGHT]") != std::string::npos, "Missing [7o]");
	Check(rep.find("[7p. DISPLAY / WINDOW / DPI / RESET HISTORY]") != std::string::npos, "Missing [7p]");
	Check(rep.find("1920x1080@240Hz rect=(0,0..1920,1080) primary=1 game=0") != std::string::npos,
	      "Missing primary monitor mode");
	Check(rep.find("2560x1440@60Hz rect=(-2560,0..0,1440) primary=0 game=1") != std::string::npos,
	      "Game's secondary monitor was not reported");
	Check(rep.find("[7q. LOADED MODS / ASI / GAME DLL INVENTORY]") != std::string::npos, "Missing [7q]");
	Check(rep.find("lastRange=50.0..150.0") != std::string::npos, "Missing fog range in [7o]");
	Check(rep.find("mid=165/255") != std::string::npos, "Missing gamma mid in [7o]");
	Check(rep.find("MSAA=4x rt=1920x1080") != std::string::npos, "Missing MSAA state in [7o]");
	Check(rep.find("DnExtMod=1") != std::string::npos, "Missing DnExtMod=1 in [7o]");
	Check(rep.find("BlitGamma=1") != std::string::npos, "Missing BlitGamma=1 in [7o]");
	Check(rep.find("StencilEn(radar)=1") != std::string::npos, "Missing StencilEn(radar)=1 in [7o]");
	mc::g_debugSessionActive.store(false, std::memory_order_relaxed);
}

} // namespace

int main()
{
	TestInactiveZeroOpAndResetRing();
	TestFullTickBudget();
	TestTearingEligibility();
	TestActiveForensicsAndAutoFlags();
	TestManualTrace();
	TestTickCoverage();
	TestIntervalCosts();
	TestEarlyIncident();
	if (g_fails != 0) {
		fprintf(stderr, "debug_forensics: FAILED (%d errors)\n", g_fails);
		return 1;
	}
	printf("debug_forensics: PASS (zero-op inactive guard, ResetHistory ring, [VSYNC-LOCK]/[REPLAY-BLOCKED] flags, [7n]-[7q] sections)\n");
	return 0;
}
