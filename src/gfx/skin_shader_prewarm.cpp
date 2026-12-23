// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "d3d11_device9.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <string.h>

namespace mc::gfx {

void ProxyD3D11Device9::PrewarmSkinShaders()
{
	// A ped that walks under one more lamp needs another shader at once, and the world waits for the compiler.
	// Ask RW for those shaders in advance. CreateVertexShader compiles them on a worker one at a time.
	if (GetCurrentThreadId() != m_simThreadId || m_presenter.MeasuredRenderFps() <= 0.0f || m_presenter.IsDeviceRemoved())
		return;
	static const bool s_supported = [] {
		constexpr uint8_t kExpected[] = { 0xA1, 0xFC, 0x4B, 0xC9, 0x00, 0x53, 0x55 };
		uint8_t code[sizeof(kExpected)]{};
		return SafeReadBytes(reinterpret_cast<const void *>(gta::kRwD3D9GetVertexShader), code, sizeof(code)) &&
		       memcmp(code, kExpected, sizeof(code)) == 0;
	}();
	if (!s_supported || !*reinterpret_cast<IDirect3DDevice9 *const *>(gta::kRwD3D9Device)) return;
	static const RwVertexShaderCache s_cache{
		reinterpret_cast<const RwVertexShaderEntry *>(gta::kRwD3D9VertexShaderCache),
		reinterpret_cast<const uint32_t *>(gta::kRwD3D9VertexShaderCount),
		reinterpret_cast<RwVertexShaderCache::GetFn>(gta::kRwD3D9GetVertexShader)
	};
	if (!m_skinPrewarm.Step(s_cache, m_vsReceived, VertexCompileJob::Idle())) return;
	const uint32_t built = m_skinPrewarm.Built();
	if (m_skinPrewarm.Stopped())
		LogWarn("Skin shader prewarm: stopped after %u, the shader did not reach this device", built);
	else if (built == 1u || built % (_countof(kPedSkinKeys) * kSkinMaxLights) == 0u)
		LogInfo("Skin shader prewarm: %u requested", built);
}

} // namespace mc::gfx
