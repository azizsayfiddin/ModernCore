// Copyright (c) 2026 Softik Inquisitor. SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include <cstdio>
#include "sim/cpu_opt_gta.cpp"

namespace mc {
Config g_cfg{};
void DebugSessionSetDnExtMod(bool) {}
void LogInfo(const char *, ...) {}
void LogWarn(const char *, ...) {}
bool IsReadableRange(const void *, size_t) { return false; }
bool PatchBytes(uintptr_t, const void *, const void *, size_t) { return false; }
bool PatchTrampoline(uintptr_t, size_t, const uint8_t *, void *, void **) { return false; }
bool IsGta10US() { return false; }
DegradeLevel SentinelLevel() { return DegradeLevel::kL3CoupledRetained; }
JobSystem &JobSystem::Instance() { static JobSystem jobs; return jobs; }
void JobSystem::Shutdown() {}
void JobSystem::ParallelFor(uint32_t n, uint32_t, RangeFn fn, void *ctx) { fn(0, n, ctx); }
}

static int failures;
static void Check(bool ok, const char *what)
{
	if (!ok) ++failures;
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
}

static bool Write(uint8_t *p)
{
	__try { *reinterpret_cast<volatile uint8_t *>(p) = 0x90; return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static int systemCalls;
static BOOL WINAPI Counted(LPVOID p, SIZE_T n, DWORD prot, PDWORD old)
{
	++systemCalls;
	return VirtualProtect(p, n, prot, old);
}

int main()
{
	auto *page = static_cast<uint8_t *>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READ));
	if (!page) return 2;
	DWORD old = 0;
	auto unlock = [&] { return mc::sim::HkCachedVirtualProtect(&Counted, page + 5, 5, PAGE_EXECUTE_READWRITE, &old); };
	Check(unlock() && old == PAGE_EXECUTE_READ && Write(page + 5), "first call opens the page");
	Check(unlock() && old == PAGE_EXECUTE_READWRITE && systemCalls == 1, "repeated call uses the cache");
	Check(page[4] == 0 && page[5] == 0x90 && page[6] == 0, "the check does not change the code");
	DWORD other = 0;
	VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &other); // Another module, past our hooks.
	Check(unlock() && old == PAGE_EXECUTE_READ, "the page is opened again");
	Check(Write(page + 5), "and can be written");
	Check(unlock() && systemCalls == 2, "then the cache works as before");
	return failures != 0;
}
