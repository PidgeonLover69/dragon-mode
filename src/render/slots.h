// Function tables of COM objects: single entries are swapped, the rest stays. No code is changed.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <string>
#include <vector>

namespace slots {
struct Hook { int slot; void* to; };
bool write(void** slot, void* value);
void** import(HMODULE module, const char* from, const char* name);   // where a module keeps the address of an imported function

class Tables {
public:
    explicit Tables(int count) : count_(count) {}
    bool take(void* object, const Hook* hooks, int n);   // swaps the entries of the object's table, once for each table
    void* original(void* object, int slot) const {
        void** const table = *static_cast<void***>(object);
        const int n = used_.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i) if (known_[i].table == table) return known_[i].was[slot];
        return known_[0].was[slot];
    }
    bool knows(void* object) const {
        void** const table = *static_cast<void***>(object);
        const int n = used_.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i) if (known_[i].table == table) return true;
        return false;
    }
    std::string state(const Hook* hooks, int n) const {   // for the log: tables, and entries that are not ours any more
        const int used = used_.load(std::memory_order_acquire);
        int lost = 0, first = -1;
        for (int i = 0; i < used; ++i) for (int k = 0; k < n; ++k) if (known_[i].table[hooks[k].slot] != hooks[k].to) ++lost, first = first < 0 ? hooks[k].slot : first;
        return std::to_string(used) + " tables, " + std::to_string(lost) + " entries lost" + (lost ? ", first " + std::to_string(first) : "");
    }
private:
    struct Known { void** table = nullptr; void* was[162] = {}; };
    static constexpr int kMost = 8;
    Known known_[kMost];
    std::atomic<int> used_{0};
    SRWLOCK lock_ = SRWLOCK_INIT;
    int count_;
};
}  // namespace slots
