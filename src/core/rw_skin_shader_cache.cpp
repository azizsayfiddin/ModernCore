// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "skin_shader_prewarm.h"
#include "gta_addrs.h"
#include "patch.h"

#include <cstring>

namespace mc {

const RwVertexShaderCache *GetRwSkinShaderCache()
{
	static const bool supported = [] {
		constexpr uint8_t expected[] = { 0xA1, 0xFC, 0x4B, 0xC9, 0x00, 0x53, 0x55 };
		uint8_t code[sizeof(expected)]{};
		return IsGta10US() &&
		       SafeReadBytes(reinterpret_cast<const void *>(gta::kRwD3D9GetVertexShader), code, sizeof(code)) &&
		       std::memcmp(code, expected, sizeof(code)) == 0 &&
		       IsReadableRange(reinterpret_cast<const void *>(gta::kRwD3D9VertexShaderCache), 256u * sizeof(RwVertexShaderEntry)) &&
		       IsReadableRange(reinterpret_cast<const void *>(gta::kRwD3D9VertexShaderCount), sizeof(uint32_t)) &&
		       IsReadableRange(reinterpret_cast<const void *>(gta::kRwD3D9Device), sizeof(void *));
	}();
	if (!supported || !*reinterpret_cast<const uintptr_t *>(gta::kRwD3D9Device)) return nullptr;
	static const RwVertexShaderCache cache{
		reinterpret_cast<const RwVertexShaderEntry *>(gta::kRwD3D9VertexShaderCache),
		reinterpret_cast<const uint32_t *>(gta::kRwD3D9VertexShaderCount),
		reinterpret_cast<RwVertexShaderCache::GetFn>(gta::kRwD3D9GetVertexShader)
	};
	return &cache;
}

} // namespace mc
