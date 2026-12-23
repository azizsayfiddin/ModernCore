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

#include "gfx/d3d11_shaders.h"

#include <cstdio>
#include <cstring>
#include <d3d9types.h>
#include <d3dcompiler.h>
#include <string>
#include <vector>

namespace {

constexpr DWORD RegToken(DWORD type, DWORD num, DWORD swizOrMask = 0xE40000u, bool isDst = false)
{
	const DWORD tLow = type & 0x7u;
	const DWORD tHi  = (type >> 3) & 0x3u;
	const DWORD base = 0x80000000u | (tLow << 28) | (tHi << 11) | (num & 0x7FFu);
	return isDst ? (base | (0xFu << 16)) : (base | swizOrMask);
}

constexpr DWORD InstToken(DWORD op, DWORD paramCount)
{
	return (op & 0xFFFFu) | ((paramCount & 0xFu) << 24);
}

} // namespace

int main()
{
	// Minimal SM 3.0 PS with a 4-iteration REP loop containing texld (gradient op -> direct [unroll], LEVEL1).
	const std::vector<DWORD> ps = {
		D3DPS_VERSION(3, 0),
		// defi i0, 4, 0, 0, 0
		InstToken(D3DSIO_DEFI, 5), RegToken(D3DSPR_CONSTINT, 0, 0, true), 4u, 0u, 0u, 0u,
		// dcl_texcoord0 v0.xy
		InstToken(D3DSIO_DCL, 2), 0x80000005u, RegToken(D3DSPR_INPUT, 0, 0, true),
		// dcl_2d s0
		InstToken(D3DSIO_DCL, 2), 0x90000000u, RegToken(D3DSPR_SAMPLER, 0, 0, true),
		// mov r0, c0
		InstToken(D3DSIO_MOV, 2), RegToken(D3DSPR_TEMP, 0, 0, true), RegToken(D3DSPR_CONST, 0),
		// rep i0
		InstToken(D3DSIO_REP, 1), RegToken(D3DSPR_CONSTINT, 0),
		// texld r1, v0, s0
		InstToken(D3DSIO_TEX, 3), RegToken(D3DSPR_TEMP, 1, 0, true), RegToken(D3DSPR_INPUT, 0), RegToken(D3DSPR_SAMPLER, 0),
		// add r0, r0, r1
		InstToken(D3DSIO_ADD, 3), RegToken(D3DSPR_TEMP, 0, 0, true), RegToken(D3DSPR_TEMP, 0), RegToken(D3DSPR_TEMP, 1),
		// endrep
		InstToken(D3DSIO_ENDREP, 0),
		// mov oC0, r0
		InstToken(D3DSIO_MOV, 2), RegToken(D3DSPR_COLOROUT, 0, 0, true), RegToken(D3DSPR_TEMP, 0),
		D3DPS_END(),
	};

	mc::gfx::TranspiledShader out{};
	if (!mc::gfx::TranspileD3D9Shader(nullptr, ps.data(), ps.size(), out, false)) {
		std::puts("FAIL: TranspileD3D9Shader failed on REP+texld SM3 PS");
		return 1;
	}
	if (out.dxbc.size() < 4 || std::memcmp(out.dxbc.data(), "DXBC", 4) != 0) {
		std::puts("FAIL: missing DXBC magic on base PS");
		return 1;
	}
	if (out.dxbcAlphaTest.size() < 4 || std::memcmp(out.dxbcAlphaTest.data(), "DXBC", 4) != 0) {
		std::puts("FAIL: missing DXBC magic on alpha-test PS");
		return 1;
	}

	// SM 3.0 VS exercising D3DSIO_DST and D3DSIO_SGN (F3.7 regression).
	const std::vector<DWORD> vsDstSgn = {
		D3DVS_VERSION(3, 0),
		// dcl_position0 v0
		InstToken(D3DSIO_DCL, 2), 0x80000000u, RegToken(D3DSPR_INPUT, 0, 0, true),
		// dcl_position0 o0
		InstToken(D3DSIO_DCL, 2), 0x80000000u, RegToken(D3DSPR_OUTPUT, 0, 0, true),
		// dst r0, v0, c0
		InstToken(D3DSIO_DST, 3), RegToken(D3DSPR_TEMP, 0, 0, true), RegToken(D3DSPR_INPUT, 0), RegToken(D3DSPR_CONST, 0),
		// sgn r1, r0, r2, r3
		InstToken(D3DSIO_SGN, 4), RegToken(D3DSPR_TEMP, 1, 0, true), RegToken(D3DSPR_TEMP, 0),
		RegToken(D3DSPR_TEMP, 2), RegToken(D3DSPR_TEMP, 3),
		// mov o0, r1
		InstToken(D3DSIO_MOV, 2), RegToken(D3DSPR_OUTPUT, 0, 0, true), RegToken(D3DSPR_TEMP, 1),
		D3DVS_END(),
	};
	mc::gfx::TranspiledShader outVs{};
	if (!mc::gfx::TranspileD3D9Shader(nullptr, vsDstSgn.data(), vsDstSgn.size(), outVs, false) ||
	    outVs.dxbc.size() < 4 || std::memcmp(outVs.dxbc.data(), "DXBC", 4) != 0) {
		std::puts("FAIL: TranspileD3D9Shader failed on SM3 VS with DST+SGN");
		return 1;
	}

	// SM 1.4 PS exercising D3DSIO_CND (4 params with zeroed SM1 length field, F3.7 regression).
	const std::vector<DWORD> psCnd14 = {
		D3DPS_VERSION(1, 4),
		// cnd r0, r0, c0, c1  (SM 1.x encodes nParam=0 in instruction token; parser must decode 4 params)
		InstToken(D3DSIO_CND, 0), RegToken(D3DSPR_TEMP, 0, 0, true), RegToken(D3DSPR_TEMP, 0),
		RegToken(D3DSPR_CONST, 0), RegToken(D3DSPR_CONST, 1),
		D3DPS_END(),
	};
	mc::gfx::TranspiledShader outCnd{};
	if (!mc::gfx::TranspileD3D9Shader(nullptr, psCnd14.data(), psCnd14.size(), outCnd, false) ||
	    outCnd.dxbc.size() < 4 || std::memcmp(outCnd.dxbc.data(), "DXBC", 4) != 0) {
		std::puts("FAIL: TranspileD3D9Shader failed on SM1.4 PS with CND");
		return 1;
	}

	// SM 1.1 VS exercising GTA:SA RenderWare skinning relative constant addressing (c[a0.x + N]).
	// In vs_1_1, bit 13 (D3DSHADER_ADDRESSMODE_RELATIVE) encodes implicit a0.x with NO extra token in bytecode:
	// - middle operand in `mad r8, v1.y, c[a0.x + 12], r8` must NOT eat `r8` as relTok
	// - trailing operand in `mul` / `m4x3` must NOT drop `hasRel` when `cur == end`
	constexpr DWORD kRelBit = 1u << 13;
	constexpr DWORD kSwizX  = 0x000000u; // .xxxx
	constexpr DWORD kSwizY  = 0x550000u; // .yyyy
	constexpr DWORD kMaskX  = 0x010000u; // .x
	constexpr DWORD kMaskXYZ = 0x070000u; // .xyz
	const auto dstReg = [](DWORD type, DWORD num, DWORD mask) -> DWORD {
		const DWORD tLow = type & 0x7u;
		const DWORD tHi  = (type >> 3) & 0x3u;
		return 0x80000000u | (tLow << 28) | (tHi << 11) | (num & 0x7FFu) | mask;
	};
	const std::vector<DWORD> vs11Skin = {
		D3DVS_VERSION(1, 1),
		// dcl_position0 v0; dcl_blendweight0 v1; dcl_blendindices0 v2
		InstToken(D3DSIO_DCL, 0), 0x80000000u, RegToken(D3DSPR_INPUT, 0, 0, true),
		InstToken(D3DSIO_DCL, 0), 0x80000001u, RegToken(D3DSPR_INPUT, 1, 0, true),
		InstToken(D3DSIO_DCL, 0), 0x80000002u, RegToken(D3DSPR_INPUT, 2, 0, true),
		// mov a0.x, v2.x
		InstToken(D3DSIO_MOV, 0), dstReg(D3DSPR_ADDR, 0, kMaskX), RegToken(D3DSPR_INPUT, 2, kSwizX),
		// mul r8, v1.x, c12[a0.x]  (trailing relative operand -> cur == end)
		InstToken(D3DSIO_MUL, 0), RegToken(D3DSPR_TEMP, 8, 0, true), RegToken(D3DSPR_INPUT, 1, kSwizX),
		RegToken(D3DSPR_CONST, 12) | kRelBit,
		// mul r9, v1.x, c13[a0.x]
		InstToken(D3DSIO_MUL, 0), RegToken(D3DSPR_TEMP, 9, 0, true), RegToken(D3DSPR_INPUT, 1, kSwizX),
		RegToken(D3DSPR_CONST, 13) | kRelBit,
		// mul r10, v1.x, c14[a0.x]
		InstToken(D3DSIO_MUL, 0), RegToken(D3DSPR_TEMP, 10, 0, true), RegToken(D3DSPR_INPUT, 1, kSwizX),
		RegToken(D3DSPR_CONST, 14) | kRelBit,
		// mov a0.x, v2.y
		InstToken(D3DSIO_MOV, 0), dstReg(D3DSPR_ADDR, 0, kMaskX), RegToken(D3DSPR_INPUT, 2, kSwizY),
		// mad r8, v1.y, c12[a0.x], r8  (middle relative operand -> must NOT consume r8 as relTok)
		InstToken(D3DSIO_MAD, 0), RegToken(D3DSPR_TEMP, 8, 0, true), RegToken(D3DSPR_INPUT, 1, kSwizY),
		RegToken(D3DSPR_CONST, 12) | kRelBit, RegToken(D3DSPR_TEMP, 8),
		// mad r9, v1.y, c13[a0.x], r9
		InstToken(D3DSIO_MAD, 0), RegToken(D3DSPR_TEMP, 9, 0, true), RegToken(D3DSPR_INPUT, 1, kSwizY),
		RegToken(D3DSPR_CONST, 13) | kRelBit, RegToken(D3DSPR_TEMP, 9),
		// mad r10, v1.y, c14[a0.x], r10
		InstToken(D3DSIO_MAD, 0), RegToken(D3DSPR_TEMP, 10, 0, true), RegToken(D3DSPR_INPUT, 1, kSwizY),
		RegToken(D3DSPR_CONST, 14) | kRelBit, RegToken(D3DSPR_TEMP, 10),
		// m4x3 r3.xyz, v0, r8
		InstToken(D3DSIO_M4x3, 0), dstReg(D3DSPR_TEMP, 3, kMaskXYZ), RegToken(D3DSPR_INPUT, 0), RegToken(D3DSPR_TEMP, 8),
		// m4x3 r5.xyz, v0, c12[a0.x]  (m4x3 with trailing relative constant)
		InstToken(D3DSIO_M4x3, 0), dstReg(D3DSPR_TEMP, 5, kMaskXYZ), RegToken(D3DSPR_INPUT, 0),
		RegToken(D3DSPR_CONST, 12) | kRelBit,
		// add r3.xyz, r3.xyz, r5.xyz
		InstToken(D3DSIO_ADD, 0), dstReg(D3DSPR_TEMP, 3, kMaskXYZ), RegToken(D3DSPR_TEMP, 3), RegToken(D3DSPR_TEMP, 5),
		// mov r3.w, v0.w
		InstToken(D3DSIO_MOV, 0), dstReg(D3DSPR_TEMP, 3, 0x080000u), RegToken(D3DSPR_INPUT, 0, 0xFF0000u),
		// m4x4 oPos, r3, c0
		InstToken(D3DSIO_M4x4, 0), RegToken(D3DSPR_RASTOUT, 0, 0, true), RegToken(D3DSPR_TEMP, 3), RegToken(D3DSPR_CONST, 0),
		D3DVS_END(),
	};
	mc::gfx::TranspiledShader outSkin11{};
	if (!mc::gfx::TranspileD3D9Shader(nullptr, vs11Skin.data(), vs11Skin.size(), outSkin11, false) ||
	    outSkin11.dxbc.size() < 4 || std::memcmp(outSkin11.dxbc.data(), "DXBC", 4) != 0) {
		std::puts("FAIL: TranspileD3D9Shader failed on vs_1_1 skinning shader");
		return 1;
	}
	if (!outSkin11.usesRelativeConst || outSkin11.maxConstF != 256u) {
		std::printf("FAIL: vs_1_1 skinning lost relative consts (usesRel=%d maxConstF=%u)\n",
		            outSkin11.usesRelativeConst ? 1 : 0, outSkin11.maxConstF);
		return 1;
	}
	ID3DBlob *disasm = nullptr;
	if (FAILED(D3DDisassemble(outSkin11.dxbc.data(), outSkin11.dxbc.size(), 0, nullptr, &disasm)) || !disasm) {
		std::puts("FAIL: D3DDisassemble failed on vs_1_1 skinning DXBC");
		return 1;
	}
	const std::string asmText(static_cast<const char *>(disasm->GetBufferPointer()), disasm->GetBufferSize());
	disasm->Release();
	if (asmText.find("cb0[r") == std::string::npos) {
		std::puts("FAIL: vs_1_1 skinning DXBC did not emit dynamic cb0[r...] bone indexing");
		return 1;
	}
	// A bounded bone index costs most of the compile time, and a cold skinning shader holds the world until it is ready.
	if (asmText.find("imax") != std::string::npos || asmText.find("imin") != std::string::npos) {
		std::puts("FAIL: vs_1_1 skinning DXBC clamps the bone index");
		return 1;
	}

	std::puts("shader_transpile_fast: PASS (REP+texld, SM3 DST+SGN, SM1.4 CND, vs_1_1 skinning)");
	return 0;
}
