// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0.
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
#include "sim/sign_text_order.cpp"
#include <cstdio>
#include <string>

// A scene in machine code with the same three calls as GTA: roads (with a sign on a road), then everything else.
namespace {
using namespace mc::sim;
std::string g_log;
uint8_t *g_code = nullptr;
constexpr size_t kRoadsCall = 0x00, kObjectsCall = 0x05, kSignCall = 0x40;
float g_camera[3] = { 1.0f, 2.0f, 3.0f };
int g_signs = 1;

void *__cdecl DrawSign(void *atomic, const float *cam)
{
	g_log += (cam[0] == 1.0f && cam[1] == 2.0f && cam[2] == 3.0f) ? "T" : "?";
	return atomic;
}

void __cdecl DrawRoads()
{
	g_log += "R";
	for (int i = 0; i < g_signs; ++i) {
		g_camera[0] = 1.0f;
		reinterpret_cast<DrawSignFn>(g_code + 0x30)(&g_signs, g_camera);
		g_camera[0] = 9.0f; // the queue must keep its own copy
	}
}

void __cdecl DrawObjects() { g_log += "O"; }
void __cdecl OtherObjects() { g_log += "o"; }
void States(bool begin) { g_log += begin ? "[" : "]"; }

void EmitCall(size_t at, uintptr_t target)
{
	g_code[at] = 0xE8;
	const auto rel = static_cast<int32_t>(target - reinterpret_cast<uintptr_t>(g_code + at + 5));
	memcpy(g_code + at + 1, &rel, 4);
}

std::string Scene()
{
	g_log.clear();
	reinterpret_cast<void(__cdecl *)()>(g_code)();
	return g_log;
}

bool Check(const char *what, const std::string &got, const std::string &want)
{
	printf("%s: %s, want %s\n", what, got.substr(0, 40).c_str(), want.substr(0, 40).c_str());
	return got == want;
}
}

int main()
{
	g_code = static_cast<uint8_t *>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
	if (!g_code) return 2;
	EmitCall(kRoadsCall, reinterpret_cast<uintptr_t>(&DrawRoads));
	EmitCall(kObjectsCall, reinterpret_cast<uintptr_t>(&DrawObjects));
	g_code[0x0A] = 0xC3;
	// push [esp+8]; push [esp+8]; jmp to the call; call sign; add esp, 8; ret
	const uint8_t thunk[] = { 0xFF, 0x74, 0x24, 0x08, 0xFF, 0x74, 0x24, 0x08, 0xEB, 0x06 };
	memcpy(g_code + 0x30, thunk, sizeof(thunk));
	EmitCall(kSignCall, reinterpret_cast<uintptr_t>(&DrawSign));
	const uint8_t tail[] = { 0x83, 0xC4, 0x08, 0xC3 };
	memcpy(g_code + kSignCall + 5, tail, sizeof(tail));

	bool ok = Check("game order", Scene(), "RTO");
	const auto base = reinterpret_cast<uintptr_t>(g_code);
	ok &= HookSignText({ base + kRoadsCall, base + kObjectsCall, base + kSignCall, &States });
	ok &= Check("sign after the board", Scene(), "RO[T]");
	ok &= Check("second frame", Scene(), "RO[T]");
	g_signs = 0;
	ok &= Check("no signs, no state changes", Scene(), "RO");
	g_signs = 300;
	ok &= Check("full queue draws the rest at once", Scene(), "R" + std::string(44, 'T') + "O[" + std::string(256, 'T') + "]");
	g_signs = 1;
	g_log.clear();
	DrawRoads(); // other passes (mirrors, fading entities) do not go through the scene
	ok &= Check("outside the scene", g_log, "RT");
	EmitCall(kObjectsCall, reinterpret_cast<uintptr_t>(&OtherObjects));
	ok &= Check("another mod took the call", Scene(), "RTo");
	return ok ? 0 : 1;
}
