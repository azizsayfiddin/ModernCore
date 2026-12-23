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
	friend void Record(Fixture, Device *, FrameCmdBuffer *);
	friend bool SlotHas(Fixture, Device *, float);
};
template<auto Current, auto Lights, auto Enabled>
struct Access {
	friend void Record(Fixture, Device *device, FrameCmdBuffer *buffer) { device->*Current = buffer; }
	friend bool SlotHas(Fixture, Device *device, float red)
	{
		int found = 0;
		for (int i = 0; i < 8; ++i)
			found += (device->*Enabled)[i] && (device->*Lights)[i].Diffuse.r == red;
		return found == 1;
	}
};
template struct Access<&Device::m_curCmd, &Device::m_lights, &Device::m_lightEn>;

int failures;
void Check(bool ok, const char *msg)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", msg);
	if (!ok) ++failures;
}
}

int main()
{
	auto *dev = new Device(nullptr, nullptr, {}, 0, D3DDEVTYPE_HAL, 0);
	auto *cmd = new FrameCmdBuffer;
	cmd->Reset(1);
	Record(Fixture{}, dev, cmd);
	auto lit = [&](DWORD i) { return SlotHas(Fixture{}, dev, static_cast<float>(i + 1u)); };
	for (DWORD i = 0; i < 10u; ++i) {
		D3DLIGHT9 light{};
		light.Type = D3DLIGHT_DIRECTIONAL;
		light.Direction.z = 1.0f;
		light.Diffuse.r = static_cast<float>(i + 1u);
		dev->SetLight(i, &light);
	}
	for (DWORD i = 0; i < 8u; ++i) dev->LightEnable(i, TRUE);
	Check(lit(0u) && lit(7u), "eight lights fit");

	dev->LightEnable(8u, TRUE);
	dev->LightEnable(8u, FALSE);
	bool all = true;
	for (DWORD i = 0; i < 8u; ++i) all &= lit(i);
	Check(all && !lit(8u), "the displaced light returns when the ninth goes off");

	dev->LightEnable(8u, TRUE);
	dev->LightEnable(9u, TRUE);
	dev->LightEnable(3u, FALSE);
	dev->LightEnable(9u, FALSE);
	all = true;
	for (DWORD i = 0; i < 9u; ++i) all &= lit(i) == (i != 3u);
	Check(all, "two displaced lights both return");

	for (DWORD i = 0; i < 10u; ++i) dev->LightEnable(i, FALSE);
	bool none = true;
	for (DWORD i = 0; i < 10u; ++i) none &= !lit(i);
	Check(none, "disabled lights do not come back");
	cmd->ReleaseRetained();
	Record(Fixture{}, dev, nullptr);
	delete cmd;
	dev->Release();
	return failures != 0;
}
