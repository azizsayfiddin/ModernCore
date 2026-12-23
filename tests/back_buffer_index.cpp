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

namespace {
using namespace mc::gfx;
using Device = ProxyD3D11Device9;
struct Fixture {
	friend void SetMain(Fixture, Device *, D11Surface9 *);
};
template<auto Main>
struct Access {
	friend void SetMain(Fixture, Device *dev, D11Surface9 *surf) { dev->*Main = surf; }
};
template struct Access<&Device::m_mainColor>;

int failures;
void Check(bool ok, const char *msg)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", msg);
	if (!ok) ++failures;
}

void Expect(Device *dev, UINT chain, UINT idx, IDirect3DSurface9 *want, const char *msg)
{
	IDirect3DSurface9 *got = nullptr;
	const HRESULT hr = dev->GetBackBuffer(chain, idx, D3DBACKBUFFER_TYPE_MONO, &got);
	Check(got == want && hr == (want ? D3D_OK : D3DERR_INVALIDCALL), msg);
	if (got) got->Release();
}
}

int main()
{
	D3DSURFACE_DESC sd{};
	sd.Format = D3DFMT_A8R8G8B8;
	sd.Width = sd.Height = 8u;
	D11Surface9 main(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 0, sd, false, true);
	for (UINT count = 0u; count <= 2u; ++count) {
		D3DPRESENT_PARAMETERS pp{};
		pp.BackBufferCount = count;
		auto *dev = new Device(nullptr, nullptr, pp, 0, D3DDEVTYPE_HAL, 0);
		SetMain(Fixture{}, dev, &main);
		Expect(dev, 0u, 0u, &main, "the first back buffer");
		Expect(dev, 0u, 1u, count == 2u ? &main : nullptr, "the second one exists only when asked for");
		Expect(dev, 0u, 2u, nullptr, "a back buffer past the end");
		Expect(dev, 1u, 0u, nullptr, "another swap chain");
		SetMain(Fixture{}, dev, nullptr);
		dev->Release();
	}
	return failures != 0;
}
