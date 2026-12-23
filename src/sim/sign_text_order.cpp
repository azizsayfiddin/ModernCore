// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sign_text_order.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"
#include "../core/rw_types.h"
#include <cstring>

namespace mc::sim {
namespace {

using SceneFn     = void(__cdecl *)();
using DrawSignFn  = void *(__cdecl *)(void *atomic, const float *cameraPos);
using SetStateFn  = int(__cdecl *)(int state, void *value);
using GetStateFn  = int(__cdecl *)(int state, void *value);

// The three E8 calls: RenderScene -> RenderRoads, RenderScene -> RenderEverythingBarRoads,
// CEntity::RenderEffects -> CCustomRoadsignMgr::RenderRoadsignAtomic.
struct SignTextSites {
	uintptr_t roads, objects, sign;
	void (*prepareStates)(bool begin); // Same states and lights as at the start of RenderRoads, then the old ones back.
};

struct QueuedSign {
	void *atomic;
	float cameraPos[3];
};

constexpr uint32_t kMaxQueuedSigns = 256u;

// [SimThread] The game renders the scene on one thread.
SignTextSites g_sites{};
SceneFn       g_origRoads = nullptr, g_origObjects = nullptr;
DrawSignFn    g_origSign = nullptr;
QueuedSign    g_queue[kMaxQueuedSigns];
uint32_t      g_queued = 0u;
bool          g_deferring = false;

bool ReadCall(uintptr_t site, uint8_t (&bytes)[5], uintptr_t &target)
{
	if (!SafeReadBytes(reinterpret_cast<const void *>(site), bytes, 5) || bytes[0] != 0xE8u) return false;
	int32_t rel = 0;
	memcpy(&rel, bytes + 1, 4);
	target = site + 5u + static_cast<uintptr_t>(rel);
	return true;
}

// Keeps whatever the site calls now (samp.dll wraps two of them) as the original.
template <typename Fn>
bool ChainCall(uintptr_t site, Fn hook, Fn &original)
{
	uint8_t bytes[5]{};
	uintptr_t target = 0u;
	if (!ReadCall(site, bytes, target) || !IsExecutableCodeAddr(target)) return false;
	original = reinterpret_cast<Fn>(target);
	uint8_t patch[5] = { 0xE8u };
	const auto rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(hook) - (site + 5u));
	memcpy(patch + 1, &rel, 4);
	if (PatchBytes(site, bytes, patch, 5)) return true;
	original = nullptr;
	return false;
}

template <typename Fn>
bool CallsHook(uintptr_t site, Fn hook)
{
	uint8_t bytes[5]{};
	uintptr_t target = 0u;
	return ReadCall(site, bytes, target) && target == reinterpret_cast<uintptr_t>(hook);
}

void *__cdecl hkDrawSign(void *atomic, const float *cameraPos)
{
	if (!g_deferring || !atomic || !cameraPos || g_queued >= kMaxQueuedSigns) return g_origSign(atomic, cameraPos);
	QueuedSign &sign = g_queue[g_queued++];
	sign.atomic = atomic;
	memcpy(sign.cameraPos, cameraPos, sizeof(sign.cameraPos));
	return atomic;
}

void __cdecl hkRenderObjects()
{
	g_origObjects();
	g_deferring = false;
	if (g_queued == 0u) return;
	g_sites.prepareStates(true);
	for (uint32_t i = 0; i < g_queued; ++i) g_origSign(g_queue[i].atomic, g_queue[i].cameraPos);
	g_sites.prepareStates(false);
	g_queued = 0u;
}

void __cdecl hkRenderRoads()
{
	// samp.dll writes its own calls while the game boots, so take the other two sites on the first scene.
	static bool s_tried = false;
	if (!s_tried) {
		s_tried = true;
		const bool ok = ChainCall(g_sites.objects, &hkRenderObjects, g_origObjects) &&
		                ChainCall(g_sites.sign, &hkDrawSign, g_origSign);
		LogInfo("SignTextOrder: %s", ok ? "road sign text is drawn after the opaque world" : "call sites unavailable");
	}
	g_queued = 0u;
	// Queue only while the flush is certain to run: another mod may have replaced the call since.
	g_deferring = g_origSign && CallsHook(g_sites.objects, &hkRenderObjects);
	g_origRoads();
}

bool HookSignText(const SignTextSites &sites)
{
	g_sites = sites;
	return ChainCall(sites.roads, &hkRenderRoads, g_origRoads);
}

void PrepareGameStates(bool begin)
{
	struct State { int id; uintptr_t value; };
	static constexpr State kStates[] = {
		{ 6, 1u },    // z test
		{ 8, 1u },    // z write
		{ 12, 1u },   // vertex alpha
		{ 14, 1u },   // fog
		{ 20, 2u },   // cull back faces
		{ 30, 100u }, // alpha test reference, RenderRoadsignAtomic leaves its own value behind
	};
	static uintptr_t s_saved[_countof(kStates)]{};
	static rw::RpLight *s_ambient = nullptr, *s_directional = nullptr;
	static rw::RwRGBAReal s_ambientColor{};
	static uint8_t s_ambientPrivateFlags = 0u, s_directionalFlags = 0u;
	const auto *engine = *reinterpret_cast<const uint8_t *const *>(gta::kRwEngineInstance);
	const auto set = *reinterpret_cast<const SetStateFn *>(engine + 0x20u);
	const auto get = *reinterpret_cast<const GetStateFn *>(engine + 0x24u);
	for (size_t i = 0; i < _countof(kStates); ++i) {
		if (begin) get(kStates[i].id, &s_saved[i]);
		set(kStates[i].id, reinterpret_cast<void *>(begin ? kStates[i].value : s_saved[i]));
	}
	if (begin) {
		s_ambient = *reinterpret_cast<rw::RpLight *const *>(gta::kLightAmbient);
		s_directional = *reinterpret_cast<rw::RpLight *const *>(gta::kLightDirect);
		if (s_directional) {
			s_directionalFlags = s_directional->object.object.flags;
			reinterpret_cast<SceneFn>(gta::kDeActivateDirectional)();
		}
		if (s_ambient) {
			s_ambientColor = s_ambient->color;
			s_ambientPrivateFlags = s_ambient->object.object.privateFlags;
			reinterpret_cast<SceneFn>(gta::kSetAmbientColours)();
		}
	} else {
		if (s_directional) s_directional->object.object.flags = s_directionalFlags;
		if (s_ambient) {
			s_ambient->color = s_ambientColor;
			s_ambient->object.object.privateFlags = s_ambientPrivateFlags;
		}
	}
}

} // namespace

void InstallSignTextOrder()
{
	if (g_origRoads || !IsGta10US()) return;
	if (!HookSignText({ gta::kSceneRenderRoadsCall, gta::kSceneRenderObjectsCall, gta::kEntityRenderSignCall, &PrepareGameStates }))
		LogInfo("SignTextOrder: RenderScene call unavailable");
}

} // namespace mc::sim
