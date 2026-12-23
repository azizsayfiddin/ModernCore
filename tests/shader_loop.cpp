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
#include "gfx/d3d11_device9.h"
#include "gfx/d3d11_shaders.h"
#include <cmath>
#include <cstdio>
#include <d3d9types.h>
#include <vector>

using namespace mc::gfx;
template<class Tag, auto member> struct Access {
	Access() { Tag::value = member; }
	static Access inst;
};
template<class Tag, auto member> Access<Tag, member> Access<Tag, member>::inst{};
struct Presenter { inline static D3D11Presenter ProxyD3D11Device9::*value{}; };
struct Gpu { inline static ID3D11Device *D3D11Presenter::*value{}; };
struct Cur { inline static FrameCmdBuffer *ProxyD3D11Device9::*value{}; };
struct Flush { inline static void (ProxyD3D11Device9::*value)(){}; };
template struct Access<Presenter, &ProxyD3D11Device9::m_presenter>;
template struct Access<Gpu, &D3D11Presenter::m_dev>;
template struct Access<Cur, &ProxyD3D11Device9::m_curCmd>;
template struct Access<Flush, &ProxyD3D11Device9::FlushDirtyShaderConsts>;

// Runs a transpiled vertex shader and reads its first texture coordinate back through stream output.
static bool Run(ID3D11Device *dev, ID3D11DeviceContext *ctx, const char *name, const TranspiledShader &ts, float want)
{
	if (!ts.vs) {
		std::printf("FAIL %s: not transpiled\n", name);
		return false;
	}
	const D3D11_SO_DECLARATION_ENTRY so{ 0, "TEXCOORD", 0, 0, 4, 0 };
	const UINT stride = 16, zero = 0;
	ID3D11GeometryShader *gs = nullptr;
	ID3D11Buffer *out = nullptr, *staging = nullptr;
	D3D11_BUFFER_DESC bd{ 256, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT, 0, 0, 0 };
	bool ok = SUCCEEDED(dev->CreateGeometryShaderWithStreamOutput(ts.dxbc.data(), ts.dxbc.size(), &so, 1, &stride, 1,
	                                                              D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &gs)) &&
	          SUCCEEDED(dev->CreateBuffer(&bd, nullptr, &out));
	bd.Usage = D3D11_USAGE_STAGING; bd.BindFlags = 0; bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ok = ok && SUCCEEDED(dev->CreateBuffer(&bd, nullptr, &staging));
	float got = -1.0f;
	if (ok) {
		ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
		ctx->VSSetShader(ts.vs, nullptr, 0);
		ctx->GSSetShader(gs, nullptr, 0);
		ctx->SOSetTargets(1, &out, &zero);
		ctx->Draw(1, 0);
		ID3D11Buffer *none = nullptr;
		ctx->SOSetTargets(1, &none, &zero);
		ctx->CopyResource(staging, out);
		D3D11_MAPPED_SUBRESOURCE map{};
		ok = SUCCEEDED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &map));
		if (ok) { got = *static_cast<const float *>(map.pData); ctx->Unmap(staging, 0); }
	}
	ok = ok && std::fabs(got - want) < 0.01f;
	std::printf("%s %s: %.1f, expected %.1f\n", ok ? "PASS" : "FAIL", name, got, want);
	return ok;
}

static bool Run(ID3D11Device *dev, ID3D11DeviceContext *ctx, const char *name, const std::vector<DWORD> &code, float want)
{
	TranspiledShader ts{};
	TranspileD3D9Shader(dev, code.data(), code.size(), ts);
	return Run(dev, ctx, name, ts, want);
}

// The vertex shader the next draw would use.
static const D11VertexShader9 *DrawShader(ProxyD3D11Device9 *dev)
{
	(dev->*Flush::value)();
	const FrameCmdBuffer &cmd = *(dev->*Cur::value);
	const D11VertexShader9 *vs = nullptr;
	for (size_t at = 0; at < cmd.CmdBytes();) {
		CmdHeader header{};
		memcpy(&header, cmd.CmdData() + at, sizeof(header));
		if (header.op == CmdOp::SetVS) {
			CmdSetVS set{};
			memcpy(&set, cmd.CmdData() + at + sizeof(header), sizeof(set));
			vs = set.vs;
		}
		at += header.size;
	}
	return vs;
}

int main()
{
	ID3D11Device *dev = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) return 2;
	// c[n] = n in every channel.
	static float c[256][4];
	for (int i = 0; i < 256; ++i) for (float &v : c[i]) v = static_cast<float>(i);
	const D3D11_BUFFER_DESC bd{ sizeof(c), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
	const D3D11_SUBRESOURCE_DATA init{ c, 0, 0 };
	ID3D11Buffer *consts = nullptr;
	if (FAILED(dev->CreateBuffer(&bd, &init, &consts))) return 2;
	ctx->VSSetConstantBuffers(0, 1, &consts);

	constexpr DWORD dstR0 = 0x800F0000u, srcR0 = 0x80E40000u, srcC0 = 0xA0E40000u, relative = 1u << 13;
	constexpr DWORD oPos = 0xC00F0000u, oT0 = 0xE00F0000u, i0 = 0xF0E40000u, aL = 0xF0E40800u;
	auto op = [](DWORD code, DWORD params) { return code | (params << 24); };
	auto shader = [&](int count, int start, int step) {
		return std::vector<DWORD>{ D3DVS_VERSION(2, 0),
			op(D3DSIO_DEFI, 5), 0xF00F0000u, static_cast<DWORD>(count), static_cast<DWORD>(start), static_cast<DWORD>(step), 0u,
			op(D3DSIO_MOV, 2), dstR0, srcC0,
			op(D3DSIO_LOOP, 2), aL, i0,
			op(D3DSIO_ADD, 4), dstR0, srcR0, srcC0 | 10u | relative, aL,
			op(D3DSIO_ENDLOOP, 0),
			op(D3DSIO_MOV, 2), oT0, srcR0, op(D3DSIO_MOV, 2), oPos, srcR0, D3DSIO_END };
	};
	bool ok = Run(dev, ctx, "loop 4 from 2 step 1", shader(4, 2, 1), 12.f + 13.f + 14.f + 15.f);
	ok &= Run(dev, ctx, "loop 3 from 0 step 5", shader(3, 0, 5), 10.f + 15.f + 20.f);
	ok &= Run(dev, ctx, "loop 0", shader(0, 0, 1), 0.f);

	// Counts from SetVertexShaderConstantI.
	auto *d9 = new ProxyD3D11Device9(nullptr, nullptr, {}, 0, D3DDEVTYPE_HAL, 0);
	auto *cmd = new FrameCmdBuffer;
	cmd->Reset(1);
	d9->*Cur::value = cmd;
	(d9->*Presenter::value).*Gpu::value = dev;
	const std::vector<DWORD> rep{ D3DVS_VERSION(2, 0), op(D3DSIO_MOV, 2), dstR0, srcC0,
		op(D3DSIO_REP, 1), i0 | 1u, op(D3DSIO_ADD, 3), dstR0, srcR0, srcC0 | 1u, op(D3DSIO_ENDREP, 0),
		op(D3DSIO_MOV, 2), oT0, srcR0, op(D3DSIO_MOV, 2), oPos, srcR0, D3DSIO_END };
	std::vector<DWORD> loop = shader(0, 0, 0);
	loop.erase(loop.begin() + 1, loop.begin() + 7);
	IDirect3DVertexShader9 *repVs = nullptr, *loopVs = nullptr, *bound = nullptr;
	if (FAILED(d9->CreateVertexShader(rep.data(), &repVs)) || FAILED(d9->CreateVertexShader(loop.data(), &loopVs))) return 2;
	const int ints[8] = { 3, 0, 5, 0, 7, 0, 0, 0 }, five[4] = { 5, 0, 0, 0 };
	d9->SetVertexShader(repVs);
	d9->SetVertexShaderConstantI(0, ints, 2);
	const auto *seven = DrawShader(d9);
	ok &= Run(dev, ctx, "rep 7 from SetVertexShaderConstantI", seven->Compiled(), 7.f);
	d9->SetVertexShaderConstantI(1, five, 1);
	ok &= Run(dev, ctx, "rep 5 after a change", DrawShader(d9)->Compiled(), 5.f);
	d9->SetVertexShaderConstantI(1, &ints[4], 1);
	if (DrawShader(d9) != seven) { std::printf("FAIL the first variant is not reused\n"); ok = false; }
	d9->GetVertexShader(&bound);
	if (bound != repVs) { std::printf("FAIL GetVertexShader returns another shader\n"); ok = false; }
	d9->SetVertexShader(loopVs);
	ok &= Run(dev, ctx, "loop 3 from 0 step 5 at run time", DrawShader(d9)->Compiled(), 10.f + 15.f + 20.f);
	std::fflush(stdout);
	ExitProcess(ok ? 0 : 1);
}
