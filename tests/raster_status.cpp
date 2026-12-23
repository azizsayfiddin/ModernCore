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

#include "gfx/d3d11_device9.h"
#include <cstdio>

int main()
{
	D3DPRESENT_PARAMETERS pp{};
	pp.BackBufferWidth = 1280u;
	pp.BackBufferHeight = 720u;
	auto *dev = new mc::gfx::ProxyD3D11Device9(nullptr, nullptr, pp, 0u, D3DDEVTYPE_HAL, 0u);
	int failures = 0;
	auto check = [&](bool ok, const char *what) {
		if (!ok) { ++failures; std::printf("FAIL %s\n", what); }
	};
	// The limit stands in for a mod that would spin in this loop forever.
	auto waitFor = [&](auto &&done) {
		const ULONGLONG start = GetTickCount64();
		do {
			D3DRASTER_STATUS st{};
			if (FAILED(dev->GetRasterStatus(0u, &st))) return false;
			if (st.ScanLine >= pp.BackBufferHeight || (st.InVBlank && st.ScanLine != 0u)) return false;
			if (done(st)) return true;
		} while (GetTickCount64() - start < 1000u);
		return false;
	};
	for (int i = 0; i < 3; ++i) {
		check(waitFor([](const D3DRASTER_STATUS &s) { return s.InVBlank != FALSE; }), "wait for VBlank");
		check(waitFor([](const D3DRASTER_STATUS &s) { return s.InVBlank == FALSE; }), "wait until VBlank is over");
	}
	check(waitFor([](const D3DRASTER_STATUS &s) { return s.ScanLine >= 360u; }), "wait for the lower half of the screen");
	check(waitFor([](const D3DRASTER_STATUS &s) { return !s.InVBlank && s.ScanLine < 360u; }), "wait for the upper half of the screen");
	check(dev->GetRasterStatus(0u, nullptr) == D3DERR_INVALIDCALL, "null output");
	dev->Release();
	if (!failures) std::puts("PASS raster status loops finish");
	return failures ? 1 : 0;
}
