// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma comment(lib, "build/obj/moderncore_test.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "winhttp.lib")
#include "core/patch.h"
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include "core/log.h"
#include <cstdarg>

namespace {
unsigned warnings = 0, idleCalls = 0, eventCalls = 0;
void *lastAudioEngine = nullptr;
unsigned audioCalls = 0;
char lastWarning[512]{};
void CaptureWarning(const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	vsnprintf(lastWarning, sizeof(lastWarning), fmt, args);
	va_end(args);
	++warnings;
}
void __cdecl Idle(void *) { ++idleCalls; }
void __cdecl Event() { ++eventCalls; }
void __fastcall Audio(void *engine, void *) { lastAudioEngine = engine; ++audioCalls; }

BOOL ProtectTestSite(void *, size_t, DWORD, DWORD *old)
{
	*old = PAGE_READWRITE;
	return TRUE;
}
}

#define LogWarn CaptureWarning
#define VirtualProtect ProtectTestSite
#include "sim/subtick_engine.cpp"
#undef VirtualProtect
#undef LogWarn

int main()
{
	using namespace mc::sim;
	bool ok = true;
	auto check = [&](bool condition, const char *msg) {
		if (!condition) { puts(msg); ok = false; }
	};
	uint8_t site[5]{0xE8};
	const auto address = reinterpret_cast<uintptr_t>(site);
	auto setTarget = [&](auto fn) {
		const uint32_t delta = reinterpret_cast<uintptr_t>(fn) - (address + 5u);
		memcpy(site + 1, &delta, sizeof(delta));
	};
	auto target = [&]() { return ReadRel32Target(address, 0xE8); };
	auto reported = [&](const char *name) {
		return strstr(lastWarning, name) && strstr(lastWarning, "chain full") &&
		       strstr(lastWarning, "unchanged") && !strstr(lastWarning, "never ticked") &&
		       !strchr(lastWarning, '\\');
	};

	// The external target remains reachable when the bridge cannot remember another delegate.
	g_idleChainLen = g_gpEventChainLen = kMaxChain;
	setTarget(&Idle);
	const uintptr_t idle = target();
	check(!InstallIdleHook(address) && !InstallIdleHook(address) && target() == idle &&
	      !g_idleHookInstalled && g_idleChainLen == kMaxChain, "FAIL: idle site changed on refusal");
	check(warnings == 1 && reported("idle"), "FAIL: missing or incorrect idle refusal diagnostic");
	if (target() == idle) reinterpret_cast<IdleFn>(target())(nullptr);

	setTarget(&Event);
	const uintptr_t event = target();
	check(!InstallGpEventGuard(address) && !InstallGpEventGuard(address) && target() == event &&
	      !g_gpEventInstalled && g_gpEventChainLen == kMaxChain, "FAIL: event site changed on refusal");
	check(warnings == 2 && reported("gameProcessEvent"), "FAIL: missing or incorrect event refusal diagnostic");
	if (target() == event) reinterpret_cast<VoidFn>(target())();
	check(idleCalls == 1 && eventCalls == 1, "FAIL: active delegates did not run");

	g_gpEventChainLen = 0;
	check(InstallGpEventGuard(address) && InstallGpEventGuard(address) && g_gpEventChainLen == 1 &&
	      g_gpEventChain[0] == &Event && target() == reinterpret_cast<uintptr_t>(&GuardGameProcessEvent),
	      "FAIL: event install did not retain exactly one delegate");
	g_idleChain[2] = &Idle;
	setTarget(&Idle);
	check(InstallIdleHook(address) && g_idleChainLen == kMaxChain - 2 &&
	      g_idleChain[0] == &Idle && target() == reinterpret_cast<uintptr_t>(&HookedIdle),
	      "FAIL: full chain rejected a known idle delegate");

	uint8_t audio[] = {0xB9u, 0x90u, 0xBCu, 0xB6u, 0x01u, 0xE8u, 0u, 0u, 0u, 0u};
	const uintptr_t audioSite = reinterpret_cast<uintptr_t>(audio + 5);
	const uintptr_t audioTarget = reinterpret_cast<uintptr_t>(&Audio);
	const uint32_t audioRel = audioTarget - (audioSite + 5u);
	memcpy(audio + 6, &audioRel, sizeof(audioRel));
	check(!InstallIdleAudioObserver(audioSite) && ReadRel32Target(audioSite, 0xE8) == audioTarget,
	      "FAIL: audio observer accepted a mismatched call site");
	audio[4] = 0;
	const bool observed = InstallIdleAudioObserver(audioSite);
	check(observed && InstallIdleAudioObserver(audioSite) &&
	      ReadRel32Target(audioSite, 0xE8) == reinterpret_cast<uintptr_t>(&ObserveIdleAudioService),
	      "FAIL: audio observer did not chain the existing callback exactly once");
	if (observed) {
		g_inHookedIdle = 1;
		g_lastAudioServiceQpc = 0;
		const auto observer = reinterpret_cast<decltype(&Audio)>(ReadRel32Target(audioSite, 0xE8));
		const int64_t before = QpcNow();
		observer(audio, nullptr);
		check(audioCalls == 1 && lastAudioEngine == audio && g_lastAudioServiceQpc >= before && g_lastAudioServiceQpc <= QpcNow(),
		      "FAIL: native audio was not forwarded and timestamped during Idle");
	}
	if (ok) puts("PASS: both full chains warn once and preserve active delegates");
	return ok ? 0 : 1;
}
