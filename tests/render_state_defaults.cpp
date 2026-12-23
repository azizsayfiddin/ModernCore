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
	constexpr DWORD kOne = 0x3F800000u, kSixtyFour = 0x42800000u;
	const struct { D3DRENDERSTATETYPE state; DWORD want; const char *name; } cases[] = {
		{ D3DRS_MULTISAMPLEMASK, 0xFFFFFFFFu, "MULTISAMPLEMASK" },
		{ D3DRS_COLORWRITEENABLE1, 0xFu, "COLORWRITEENABLE1" },
		{ D3DRS_COLORWRITEENABLE2, 0xFu, "COLORWRITEENABLE2" },
		{ D3DRS_COLORWRITEENABLE3, 0xFu, "COLORWRITEENABLE3" },
		{ D3DRS_POINTSIZE, kOne, "POINTSIZE" },
		{ D3DRS_POINTSIZE_MIN, kOne, "POINTSIZE_MIN" },
		{ D3DRS_POINTSIZE_MAX, kSixtyFour, "POINTSIZE_MAX" },
		{ D3DRS_POINTSCALE_A, kOne, "POINTSCALE_A" },
		{ D3DRS_POINTSCALE_B, 0u, "POINTSCALE_B" },
		{ D3DRS_POSITIONDEGREE, D3DDEGREE_CUBIC, "POSITIONDEGREE" },
		{ D3DRS_NORMALDEGREE, D3DDEGREE_LINEAR, "NORMALDEGREE" },
		{ D3DRS_MINTESSELLATIONLEVEL, kOne, "MINTESSELLATIONLEVEL" },
		{ D3DRS_MAXTESSELLATIONLEVEL, kOne, "MAXTESSELLATIONLEVEL" },
		{ D3DRS_ADAPTIVETESS_Z, kOne, "ADAPTIVETESS_Z" },
	};
	auto *dev = new mc::gfx::ProxyD3D11Device9(nullptr, nullptr, {}, 0, D3DDEVTYPE_HAL, 0);
	int failures = 0;
	for (const auto &c : cases) {
		DWORD got = 0xDEADBEEFu;
		if (SUCCEEDED(dev->GetRenderState(c.state, &got)) && got == c.want) continue;
		std::printf("FAIL %s: 0x%08lX, expected 0x%08lX\n", c.name, got, c.want);
		++failures;
	}
	dev->Release();
	std::printf("render_state_defaults failures=%d\n", failures);
	return failures != 0;
}
