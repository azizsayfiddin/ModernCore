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
};
template<auto Current>
struct Access {
	friend void Record(Fixture, Device *device, FrameCmdBuffer *buffer) { device->*Current = buffer; }
};
template struct Access<&Device::m_curCmd>;

int failures;
void Check(bool ok, const char *msg)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", msg);
	if (!ok) ++failures;
}

DWORD Factor(Device *dev)
{
	DWORD v = 0;
	dev->GetRenderState(D3DRS_TEXTUREFACTOR, &v);
	return v;
}
}

int main()
{
	auto *dev = new Device(nullptr, nullptr, {}, 0, D3DDEVTYPE_HAL, 0);
	auto *cmd = new FrameCmdBuffer;
	cmd->Reset(1);
	Record(Fixture{}, dev, cmd);
	IDirect3DStateBlock9 *saved = nullptr, *other = nullptr, *recorded = nullptr;
	Check(dev->CreateStateBlock(static_cast<D3DSTATEBLOCKTYPE>(0), &other) == D3DERR_INVALIDCALL && !other, "invalid type is refused");
	dev->SetRenderState(D3DRS_TEXTUREFACTOR, 1u);
	if (FAILED(dev->CreateStateBlock(D3DSBT_ALL, &saved)) || !saved) return 2;
	dev->SetRenderState(D3DRS_TEXTUREFACTOR, 2u);

	if (FAILED(dev->BeginStateBlock())) return 3;
	dev->SetRenderState(D3DRS_TEXTUREFACTOR, 3u);
	Check(dev->BeginStateBlock() == D3DERR_INVALIDCALL, "nested BeginStateBlock is refused");
	Check(dev->CreateStateBlock(D3DSBT_ALL, &other) == D3DERR_INVALIDCALL && !other, "CreateStateBlock is refused while recording");
	Check(saved->Capture() == D3DERR_INVALIDCALL, "Capture is refused while recording");
	Check(saved->Apply() == D3DERR_INVALIDCALL, "Apply is refused while recording");
	if (FAILED(dev->EndStateBlock(&recorded)) || !recorded) return 4;

	Check(Factor(dev) == 2u, "recording leaves the device alone");
	Check(SUCCEEDED(recorded->Apply()) && Factor(dev) == 3u, "the first recording survives");
	Check(SUCCEEDED(saved->Apply()) && Factor(dev) == 1u, "the older block keeps its values");
	if (other) other->Release();
	recorded->Release();
	saved->Release();
	cmd->ReleaseRetained();
	Record(Fixture{}, dev, nullptr);
	delete cmd;
	dev->Release();
	return failures != 0;
}
