// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <d3d9.h>
#include <stdint.h>
#include <string.h>
#include <vector>

namespace mc::gfx {

// Integer registers used by rep/loop without a defi: their values come from Set*ShaderConstantI.
inline uint32_t RuntimeIntConstMask(const DWORD *bc, size_t n)
{
	if (!bc || n < 2u || ((bc[0] >> 8) & 0xffu) < 2u) return 0u;
	uint32_t used = 0u, defined = 0u;
	for (size_t i = 1; i < n;) {
		const DWORD token = bc[i++], op = token & D3DSI_OPCODE_MASK;
		if (op == D3DSIO_END) break;
		const size_t count = op == D3DSIO_COMMENT ? ((token >> 16) & 0x7fffu) : ((token >> 24) & 0xfu);
		if (count > n - i) break;
		if (op == D3DSIO_REP && count >= 1u) used |= 1u << (bc[i] & 15u);
		else if (op == D3DSIO_LOOP && count >= 2u) used |= 1u << (bc[i + 1u] & 15u);
		else if (op == D3DSIO_DEFI && count >= 5u) defined |= 1u << (bc[i] & 15u);
		i += count;
	}
	return used & ~defined;
}

// The same shader with the current register values written in as defi.
inline std::vector<DWORD> BakeIntConsts(const std::vector<DWORD> &bc, uint32_t mask, const int *ints)
{
	uint32_t regs = 0u;
	for (uint32_t m = mask; m; m &= m - 1u) ++regs;
	std::vector<DWORD> out(bc.size() + regs * 6u);
	DWORD *dst = out.data();
	*dst++ = bc[0];
	for (uint32_t r = 0; r < 16u; ++r) {
		if (!(mask & (1u << r))) continue;
		*dst++ = D3DSIO_DEFI | (5u << 24);
		*dst++ = 0xF00F0000u | r;
		memcpy(dst, &ints[r * 4u], 16u);
		dst += 4;
	}
	memcpy(dst, bc.data() + 1, (bc.size() - 1u) * sizeof(DWORD));
	return out;
}

// Compiled copies of one shader, one per set of integer values. Loop counts take few values, so the list stays short.
template<class Shader>
class IntConstVariants {
public:
	static constexpr size_t kMax = 16u;

	~IntConstVariants()
	{
		for (auto &v : m_list) v.shader->Release();
	}

	// create(bytecode) returns a new shader with one public reference, or nullptr.
	template<class Create>
	Shader *Get(const std::vector<DWORD> &bc, uint32_t mask, const int *ints, Create create)
	{
		int key[16 * 4]{};
		for (uint32_t r = 0; r < 16u; ++r)
			if (mask & (1u << r)) memcpy(&key[r * 4u], &ints[r * 4u], 16u);
		for (auto &v : m_list)
			if (memcmp(v.key, key, sizeof(key)) == 0) return v.shader;
		Shader *made = create(BakeIntConsts(bc, mask, key));
		if (!made) return nullptr;
		if (m_list.size() >= kMax) {
			m_list.front().shader->Release();
			m_list.erase(m_list.begin());
		}
		Entry e{};
		memcpy(e.key, key, sizeof(key));
		e.shader = made;
		m_list.push_back(e);
		return made;
	}

private:
	struct Entry {
		int     key[16 * 4];
		Shader *shader;
	};
	std::vector<Entry> m_list;
};

} // namespace mc::gfx
