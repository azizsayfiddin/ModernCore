// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma comment(lib, "build/obj/moderncore_test.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "winhttp.lib")
#include "retained/ped_attach_lock.cpp"
#include <cstdio>

namespace mc::retained {
namespace {

struct TestPed {
	uint8_t header[0x18]{};
	RwClumpHead *clump = nullptr;
};

struct TestSkeleton {
	RwClumpHead clump{};
	rw::RpAtomic atomic{};
	rw::RpHAnimHierarchy *skin = &hierarchy;
	rw::RpHAnimHierarchy hierarchy{};
	rw::RwFrame frame{};

	explicit TestSkeleton(rw::RwMatrix *bones)
	{
		clump.object.type = 2;
		clump.atomicList.next = &atomic.inClumpLink;
		atomic.inClumpLink.next = &clump.atomicList;
		atomic.clump = &clump;
		atomic.object.object.parent = &frame;
		hierarchy.numNodes = kMaxRemoteBones;
		hierarchy.pMatrixArray = bones;
	}
};

bool Check(bool condition, const char *description)
{
	if (!condition) std::printf("FAIL #259: %s\n", description);
	return condition;
}

void Sample(const GtaPool &pool, uint64_t frameId)
{
	g_curFrameId = frameId;
	g_activeCount = 0;
	ResetGrid();
	__try {
		SampleRemotePedPool(pool, nullptr, frameId);
	} __except (EXCEPTION_EXECUTE_HANDLER) {
	}
}

bool TestRemotePedCapacity()
{
	static_assert(sizeof(rw::RwMatrix) * kMaxRemoteBones == 4096u);
	auto *extraBones = static_cast<rw::RwMatrix *>(VirtualAlloc(nullptr, 4096u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
	if (!extraBones) return Check(false, "allocate hierarchy for peds outside the full budget");
	static rw::RwMatrix keptBones[kMaxRemoteBones];
	for (uint32_t bone = 0; bone < kMaxRemoteBones; ++bone) {
		keptBones[bone].right.x = keptBones[bone].up.y = keptBones[bone].at.z = 1.0f;
		keptBones[bone].pos.x = static_cast<float>(bone);
		extraBones[bone] = keptBones[bone];
	}
	TestSkeleton kept(keptBones), extra(extraBones);
	constexpr int count = kMaxRemotePeds + 128;
	TestPed peds[count];
	signed char flags[count]{};
	for (uint32_t i = 0; i < count; ++i)
		peds[i].clump = (i < kMaxRemotePeds) ? &kept.clump : &extra.clump;
	GtaPool pool{reinterpret_cast<uint8_t *>(peds), flags, count};
	g_pedStride = sizeof(TestPed);
	g_skinAtmOff = static_cast<int32_t>(offsetof(TestSkeleton, skin) - offsetof(TestSkeleton, atomic));
	auto &tracker = PedAttachLock::Instance();
	tracker.ResetAll();
	LARGE_INTEGER frequency{}, before{}, after{};
	QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&before);
	for (uint64_t frameId = 1; frameId <= 400; ++frameId)
		Sample(pool, frameId);
	QueryPerformanceCounter(&after);
	std::printf("#259 %d live peds / %u bones: %.3f ms/frame\n", count, kMaxRemoteBones,
	            (after.QuadPart - before.QuadPart) * (1000.0 / 400.0) / frequency.QuadPart);
	DWORD prior = 0;
	bool ok = Check(VirtualProtect(extraBones, 4096u, PAGE_READWRITE | PAGE_GUARD, &prior) != FALSE,
	                "guard the hierarchy of peds outside the full budget");
	Sample(pool, 401);
	MEMORY_BASIC_INFORMATION info{};
	ok &= Check(VirtualQuery(extraBones, &info, sizeof(info)) && (info.Protect & PAGE_GUARD),
	            "a full tracker still reads bones for peds it cannot record");
	const auto key = [&](uint32_t i) { return reinterpret_cast<uintptr_t>(&peds[i]); };
	const auto *lastKept = FindExistingPed(key(kMaxRemotePeds - 1));
	ok &= Check(g_activeCount == kMaxRemotePeds && lastKept && lastKept->hasPrev &&
	            lastKept->currBones[kMaxRemoteBones - 1].pos[0] == kMaxRemoteBones - 1 &&
	            !FindExistingPed(key(kMaxRemotePeds)), "retain the same peds and their previous poses at capacity");
	VirtualProtect(extraBones, 4096u, PAGE_READWRITE, &prior);
	flags[0] = -1;
	Sample(pool, 402);
	const auto *admitted = FindExistingPed(key(kMaxRemotePeds));
	ok &= Check(g_activeCount == kMaxRemotePeds && admitted && !admitted->hasPrev && admitted->lastFrame == 402,
	            "reuse room for the next eligible ped when an earlier ped leaves");
	tracker.ResetAll();
	VirtualFree(extraBones, 0, MEM_RELEASE);
	return ok;
}

} // namespace
} // namespace mc::retained

int main()
{
	return mc::retained::TestRemotePedCapacity() ? 0 : 1;
}
