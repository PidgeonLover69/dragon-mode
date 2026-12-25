#include "slots.h"

#include <cstring>

namespace slots {
bool write(void** slot, void* value) {
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, value);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

namespace {
const IMAGE_THUNK_DATA64* names(BYTE* base, DWORD at) { return reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + at); }
void** named(BYTE* base, DWORD table, DWORD slots, const char* name) {
    const IMAGE_THUNK_DATA64* n = names(base, table);
    for (int i = 0; n[i].u1.AddressOfData; ++i)
        if (!(n[i].u1.Ordinal & IMAGE_ORDINAL_FLAG64) && !strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + n[i].u1.AddressOfData)->Name, name)) return reinterpret_cast<void**>(base + slots) + i;
    return nullptr;
}
}  // namespace

void** import(HMODULE module, const char* from, const char* name) {
    if (!module) return nullptr;
    BYTE* const base = reinterpret_cast<BYTE*>(module);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY* dir = nt->OptionalHeader.DataDirectory;
    if (const DWORD at = dir[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress)   // libraries that are loaded at the first call
        for (auto d = reinterpret_cast<const IMAGE_DELAYLOAD_DESCRIPTOR*>(base + at); d->DllNameRVA; ++d)
            if (d->Attributes.RvaBased && !_stricmp(reinterpret_cast<const char*>(base + d->DllNameRVA), from))
                if (void** const slot = named(base, d->ImportNameTableRVA, d->ImportAddressTableRVA, name)) return slot;
    const DWORD at = dir[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!at) return nullptr;
    const HMODULE dll = GetModuleHandleA(from);
    void* const wanted = dll ? reinterpret_cast<void*>(GetProcAddress(dll, name)) : nullptr;
    for (auto d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + at); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(base + d->Name), from)) continue;
        if (d->OriginalFirstThunk)
            if (void** const slot = named(base, d->OriginalFirstThunk, d->FirstThunk, name)) return slot;
        for (auto slot = reinterpret_cast<void**>(base + d->FirstThunk); wanted && *slot; ++slot) if (*slot == wanted) return slot;   // imported by its number
    }
    return nullptr;
}

bool Tables::take(void* object, const Hook* hooks, int n) {
    if (knows(object)) return true;
    void** const table = *static_cast<void***>(object);
    AcquireSRWLockExclusive(&lock_);
    bool ok = knows(object);
    const int i = used_.load(std::memory_order_relaxed);
    if (!ok && i < kMost) {
        known_[i].table = table;
        memcpy(known_[i].was, table, size_t(count_) * sizeof(void*));
        used_.store(i + 1, std::memory_order_release);
        ok = true;
        for (int k = 0; k < n && ok; ++k) ok = write(table + hooks[k].slot, hooks[k].to);
        if (!ok) for (int k = 0; k < n; ++k) write(table + hooks[k].slot, known_[i].was[hooks[k].slot]);
    }
    ReleaseSRWLockExclusive(&lock_);
    return ok;
}
}  // namespace slots
