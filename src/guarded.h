#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>

namespace guarded {
// Only reading what is gone is taken care of; any other fault stays the game's. A guard page of a stack is armed again: the
// touch used it up, and its thread would die later.
inline int fault(const EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || r.ExceptionCode == EXCEPTION_IN_PAGE_ERROR) return EXCEPTION_EXECUTE_HANDLER;
    if (r.ExceptionCode != EXCEPTION_GUARD_PAGE || r.NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    MEMORY_BASIC_INFORMATION m{};
    void* const at = reinterpret_cast<void*>(r.ExceptionInformation[1]);
    DWORD old = 0;
    if (VirtualQuery(at, &m, sizeof m) && m.State == MEM_COMMIT) VirtualProtect(at, 1, m.Protect | PAGE_GUARD, &old);
    return EXCEPTION_EXECUTE_HANDLER;
}
inline bool touch(uint64_t p, size_t n, bool write) {
    if (p < 0x10000 || p >= 0x800000000000ull || !n) return false;
#if defined(_MSC_VER)
    __try {
        for (uint64_t q = p;;) {
            if (write) _InterlockedOr8(reinterpret_cast<volatile char*>(q), 0);
            else (void)*reinterpret_cast<const volatile char*>(q);
            const uint64_t next = (q & ~0xFFFull) + 0x1000;
            if (next >= p + n) return true;
            q = next;
        }
    } __except (fault(GetExceptionInformation())) {
        return false;
    }
#else
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & (write ? 0xCC : 0xEE))) return false;
    return true;
#endif
}
// Asks without touching: any committed, writable, unguarded memory, whatever its type. The bytes may lie across regions:
// a data section is split wherever a page was not written yet (WRITECOPY). `seen` keeps the answer that refused.
inline bool mapped(uint64_t p, size_t n, MEMORY_BASIC_INFORMATION* seen = nullptr) {
    MEMORY_BASIC_INFORMATION mi{};
    bool ok = p >= 0x10000 && p < 0x800000000000ull && n;
    for (uint64_t q = p; ok && q < p + n;) {
        mi = MEMORY_BASIC_INFORMATION{};
        ok = VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && (mi.Protect & 0xCC);
        const uint64_t next = reinterpret_cast<uint64_t>(mi.BaseAddress) + mi.RegionSize;
        ok = ok && next > q;
        q = next;
    }
    if (seen) *seen = mi;
    return ok;
}
inline bool readable(uint64_t p, size_t n) { return touch(p, n, false); }
inline bool writable(uint64_t p, size_t n) { return touch(p, n, true); }
}  // namespace guarded
