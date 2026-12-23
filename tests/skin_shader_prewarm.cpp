// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/core/skin_shader_prewarm.h"

#include <algorithm>
#include <cstdio>

using namespace mc;

namespace {
RwVertexShaderEntry g_entries[256];
uint32_t g_count = 0;
unsigned g_calls = 0;
bool g_store = true;
uint32_t g_received = 0;
bool g_ours = true;

bool Has(uint32_t key)
{
	return std::any_of(g_entries, g_entries + g_count, [&](const auto &e) { return e.key == key; });
}

// Same contract as RW: keep the table sorted and build only what is absent.
void *__cdecl Get(const uint32_t *key, uint8_t *)
{
	++g_calls;
	if (g_ours) ++g_received;
	if (!g_store || Has(*key)) return nullptr;
	auto *at = std::lower_bound(g_entries, g_entries + g_count, *key, [](const auto &e, uint32_t k) { return e.key < k; });
	std::move_backward(at, g_entries + g_count, g_entries + g_count + 1);
	*at = { *key, 0u, nullptr, {} };
	++g_count;
	return nullptr;
}

bool Check(const char *name, bool ok)
{
	std::printf("%s: %s\n", name, ok ? "PASS" : "FAIL");
	return ok;
}

bool RequestShader(RwVertexShaderCache::GetFn get, uint32_t key)
{
	uint8_t constants[8]{};
	get(&key, constants);
	return true;
}
}

int main()
{
	const RwVertexShaderCache cache{ g_entries, &g_count, &Get };
	bool ok = true;

	SkinShaderPrewarm warm;
	ok &= Check("Does not ask RenderWare to compile when async reservation fails",
	            !warm.Step(cache, g_received, [](RwVertexShaderCache::GetFn, uint32_t) { return false; }) && g_calls == 0u);
	ok &= Check("One shader per frame", warm.Step(cache, g_received, RequestShader) && g_calls == 1u && Has(0x01661001u));
	while (warm.Step(cache, g_received, RequestShader) && g_calls < 1000u) {}
	bool all = g_count == 21u;
	for (const uint32_t skin : kPedSkinKeys)
		for (uint32_t n = 1u; n <= 7u; ++n) all &= Has(skin | n);
	ok &= Check("Every stock ped shader for 1..7 lights", all);

	const unsigned before = g_calls;
	for (int i = 0; i < 100; ++i) warm.Step(cache, g_received, RequestShader);
	ok &= Check("Idle once complete", g_calls == before);

	uint32_t key = 0x00661003u; // A new skin material, and a shader without bones.
	Get(&key, nullptr);
	key = 0x01401002u;
	Get(&key, nullptr);
	while (warm.Step(cache, g_received, RequestShader) && g_calls < 1000u) {}
	all = g_count == 21u + 7u + 1u;
	for (uint32_t n = 1u; n <= 7u; ++n) all &= Has(0x00661000u | n);
	ok &= Check("New skin completes, static shader does not", all);

	g_count = 0u; // RW drops the table with the device.
	while (warm.Step(cache, g_received, RequestShader) && g_calls < 1000u) {}
	ok &= Check("Rebuilds after a device loss", g_count == 21u);

	g_count = 0u;
	g_store = false;
	const unsigned refused = g_calls;
	for (int i = 0; i < 100; ++i) warm.Step(cache, g_received, RequestShader);
	ok &= Check("Never repeats a refused key", g_calls == refused + 1u);

	g_store = true;
	g_count = 0u;
	g_ours = false; // RW draws through a device that never calls ours.
	SkinShaderPrewarm foreign;
	const unsigned lost = g_calls;
	for (int i = 0; i < 100; ++i) foreign.Step(cache, g_received, RequestShader);
	ok &= Check("Leaves a foreign device alone", g_calls == lost + 1u && foreign.Stopped());

	g_ours = true;
	SkinShaderPrewarm full;
	for (uint32_t i = 0; i < kRwVsCacheLimit; ++i) g_entries[i] = { i << 4, 0u, nullptr, {} };
	g_count = kRwVsCacheLimit;
	ok &= Check("Never evicts live shaders", !full.Step(cache, g_received, RequestShader) && g_count == kRwVsCacheLimit);
	return ok ? 0 : 1;
}
