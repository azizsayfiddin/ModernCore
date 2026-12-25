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

#include "core/patch.h"
#include "gfx/live_res_snapshot.h"
#include <cstdio>
#include <cstring>
#include <unordered_set>
#include <windows.h>

namespace {

int g_failures = 0;
void Check(bool ok, const char *msg)
{
	if (!ok) {
		std::printf("FAIL: %s\n", msg);
		++g_failures;
	}
}

void RaiseCxxOomUnderLock(void *)
{
	RaiseException(0xE06D7363u, 0u, 0u, nullptr);
}

void TestSrwLockReleasedOnOomException()
{
	SRWLOCK lock = SRWLOCK_INIT;
	bool caught = false;
	__try {
		mc::gfx::RunSrwExclusiveSehSafe(&lock, &RaiseCxxOomUnderLock, nullptr);
	} __except (GetExceptionCode() == 0xE06D7363u ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
		caught = true;
	}
	Check(caught, "0xE06D7363 exception propagated out of RunSrwExclusiveSehSafe");
	const BOOLEAN reacquired = TryAcquireSRWLockExclusive(&lock);
	Check(reacquired != FALSE, "SRWLOCK must be released by __finally after 0xE06D7363 (#375351)");
	if (reacquired) ReleaseSRWLockExclusive(&lock);
}

struct FakeRes {
	int refs = 1;
	void AddRefPrivate() { ++refs; }
	void ReleasePrivate() { --refs; }
};

void TestLivePtrArrayAndRebuildPolicy()
{
	FakeRes a{}, b{}, c{};
	std::unordered_set<FakeRes *> set{ &a, &b, &c };
	mc::gfx::LivePtrArray<FakeRes> arr;
	arr.SnapshotFrom(set, true);
	Check(set.empty() && arr.size() == 3u && a.refs == 2 && b.refs == 2 && c.refs == 2,
	      "LivePtrArray snapshots pointers with AddRefPrivate and optional clear");
	arr.ReleaseAll();
	Check(arr.empty() && a.refs == 1 && b.refs == 1 && c.refs == 1,
	      "LivePtrArray ReleaseAll restores refcounts and frees buffer");

	Check(!mc::gfx::ShouldAbortDeviceLossRebuild(S_OK, 0u), "healthy rebuild continues");
	Check(!mc::gfx::ShouldAbortDeviceLossRebuild(S_OK, 7u), "below OOM streak limit continues");
	Check(mc::gfx::ShouldAbortDeviceLossRebuild(S_OK, 8u), "8 consecutive OOM fails aborts rebuild");
	Check(mc::gfx::ShouldAbortDeviceLossRebuild(DXGI_ERROR_DEVICE_REMOVED, 1u), "DEVICE_REMOVED aborts rebuild immediately");
	Check(mc::gfx::ShouldAbortDeviceLossRebuild(static_cast<HRESULT>(0x887A0020u), 1u), "0x887A0020 aborts rebuild immediately");

	Check(mc::gfx::IsFseDeviceLossSource("YieldFSE"), "YieldFSE recognized as FSE TDR source");
	Check(mc::gfx::IsFseDeviceLossSource("EnterFSE"), "EnterFSE recognized as FSE TDR source");
	Check(mc::gfx::IsFseDeviceLossSource("ExitFSE"), "ExitFSE recognized as FSE TDR source");
	Check(mc::gfx::IsFseDeviceLossSource("VsyncExitFSE"), "VsyncExitFSE recognized as FSE TDR source");
	Check(!mc::gfx::IsFseDeviceLossSource("CreateTexture"), "CreateTexture is not an FSE TDR source");
}

struct FakeVbCom {
	void *vtable;
	int   releases;
};

ULONG __stdcall FakeVbRelease(FakeVbCom *self)
{
	++self->releases;
	return 0u;
}

struct FakeDynNode {
	uint32_t size;
	uint32_t used;
	FakeVbCom *vb;
};

void TestRwDynVbNullGuard()
{
	// Synthetic function mimicking 0x007F5A36:
	//   push esi; mov esi, [esp+8]
	//   [+5] 8B 46 08 50 8B 08 FF 51 08 (exact 9 bytes at 0x007F5A36)
	//   [+14] C7 46 08 00 00 00 00 (mov dword ptr [esi+8], 0)
	//   [+21] pop esi; ret
	auto *buf = reinterpret_cast<uint8_t *>(
		VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	Check(buf != nullptr, "VirtualAlloc synthetic RwDynVb");
	if (!buf) return;
	static constexpr uint8_t kCode[23] = {
		0x56u, 0x8Bu, 0x74u, 0x24u, 0x08u,
		0x8Bu, 0x46u, 0x08u, 0x50u, 0x8Bu, 0x08u, 0xFFu, 0x51u, 0x08u,
		0xC7u, 0x46u, 0x08u, 0x00u, 0x00u, 0x00u, 0x00u,
		0x5Eu, 0xC3u
	};
	memcpy(buf, kCode, sizeof(kCode));
	FlushInstructionCache(GetCurrentProcess(), buf, sizeof(kCode));

	Check(mc::InstallRwDynVbNullGuardAt(reinterpret_cast<uintptr_t>(buf + 5)),
	      "InstallRwDynVbNullGuardAt succeeds on exact 0x007F5A36 bytes");

	using RunNodeFn = void(__cdecl *)(FakeDynNode *);
	auto fn = reinterpret_cast<RunNodeFn>(buf);

	// 1. NULL vb (TDR/OOM state that used to crash at 0x007F5A3A) must NOT crash.
	FakeDynNode nullNode{ 64u, 0u, nullptr };
	fn(&nullNode);
	Check(nullNode.vb == nullptr, "NULL vb node handled cleanly without AV");

	// 2. Non-null vb with NULL vtable pointer must also skip Release() cleanly.
	FakeVbCom nullVtblCom{ nullptr, 0 };
	FakeDynNode nullVtblNode{ 64u, 0u, &nullVtblCom };
	fn(&nullVtblNode);
	Check(nullVtblNode.vb == nullptr, "NULL vtable vb node handled cleanly without AV");

	// 3. Live vb must still have its COM Release() (vtable+8) called and cleared to nullptr.
	void *vtbl[3] = { nullptr, nullptr, reinterpret_cast<void *>(&FakeVbRelease) };
	FakeVbCom com{ vtbl, 0 };
	FakeDynNode liveNode{ 64u, 0u, &com };
	fn(&liveNode);
	Check(com.releases == 1 && liveNode.vb == nullptr, "live vb node still invokes Release() and clears vb");

	VirtualFree(buf, 0, MEM_RELEASE);
}

} // namespace

int main()
{
	TestSrwLockReleasedOnOomException();
	TestLivePtrArrayAndRebuildPolicy();
	TestRwDynVbNullGuard();
	if (g_failures == 0)
		std::puts("PASS: device_loss_deadlock_regression");
	return g_failures ? 1 : 0;
}
