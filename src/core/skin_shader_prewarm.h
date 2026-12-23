// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <cstdint>

namespace mc {

// RenderWare builds one skinning vertex shader per number of lights reaching the ped, and only when a ped is
// first drawn with that number. The number is part of the 32-bit key, so the missing ones can be named early.
struct RwVertexShaderEntry {
	uint32_t key;
	uint32_t lastFrame;
	void    *shader;
	uint8_t  constants[8];
};
static_assert(sizeof(void *) != 4u || sizeof(RwVertexShaderEntry) == 0x14u);

constexpr uint32_t kSkinKeyLights    = 0x0000000Fu;
constexpr uint32_t kSkinKeyWeights   = 0x000E0000u;
constexpr uint32_t kSkinMaxLights    = 7u; // The sun and pExtraDirectionals[6].
constexpr uint32_t kRwVsCacheLimit   = 200u; // RW evicts at 256 entries.
constexpr uint32_t kPedSkinKeys[]    = { 0x01661000u, 0x01681000u, 0x01E81000u }; // Stock ped materials.

// The next key to build, or zero when every known skin has all of its light counts.
inline uint32_t NextMissingSkinKey(const RwVertexShaderEntry *entries, uint32_t count) noexcept
{
	if (!entries || count >= kRwVsCacheLimit) return 0u;
	const auto has = [&](uint32_t key) {
		for (uint32_t i = 0; i < count; ++i)
			if (entries[i].key == key) return true;
		return false;
	};
	for (uint32_t lights = 1u; lights <= kSkinMaxLights; ++lights) {
		for (const uint32_t skin : kPedSkinKeys)
			if (!has(skin | lights)) return skin | lights;
	}
	for (uint32_t i = 0; i < count; ++i) {
		const uint32_t skin = entries[i].key & ~kSkinKeyLights;
		if (!(skin & kSkinKeyWeights) || !(entries[i].key & kSkinKeyLights)) continue;
		for (uint32_t lights = 1u; lights <= kSkinMaxLights; ++lights)
			if (!has(skin | lights)) return skin | lights;
	}
	return 0u;
}

struct RwVertexShaderCache {
	using GetFn = void *(__cdecl *)(const uint32_t *key, uint8_t *constants);
	const RwVertexShaderEntry *entries;
	const uint32_t            *count;
	GetFn                      get;
};

const RwVertexShaderCache *GetRwSkinShaderCache();

// Builds at most one missing shader per call, on the thread that owns RenderWare.
class SkinShaderPrewarm {
public:
	// Returns true when a shader was requested. 'received' counts the shaders our device was asked to create:
	// other mods put their own device in front of RW, so its pointer does not tell whose device it is.
	template <typename Request>
	bool Step(const RwVertexShaderCache &cache, const uint32_t &received, Request request)
	{
		const uint32_t count = *cache.count;
		if (m_stopped || count == m_completeCount) return false;
		const uint32_t key = NextMissingSkinKey(cache.entries, count);
		if (!key) {
			m_completeCount = count;
			return false;
		}
		const uint32_t before = received;
		if (!request(cache.get, key)) return false;
		// Never retry a key RW refuses to store, nor warm a device that is not ours.
		m_stopped = *cache.count == count || received == before;
		++m_built;
		return true;
	}
	uint32_t Built() const noexcept { return m_built; }
	bool     Stopped() const noexcept { return m_stopped; }

private:
	uint32_t m_completeCount = ~0u;
	uint32_t m_built = 0;
	bool     m_stopped = false;
};

} // namespace mc
