#pragma once
#include <array>
#include <cstddef>

// The two sites are outside the entry-point detour. Keep the allocation alive
// while switching policies so manual generation can still use the same bridge.
struct GeneratorCodePatch {
    unsigned char* clear = nullptr;
    unsigned char* budget = nullptr;
    std::array<unsigned char,5> original_clear{}, modified_clear{};
    std::array<unsigned char,11> original_budget{}, modified_budget{};
    bool active = false;
    bool healthy = true;

    template<class Writer> bool Apply(bool enabled, Writer write) {
        if (!healthy) return false;
        if (active == enabled) return true;
        const auto& next_budget = enabled ? modified_budget : original_budget;
        const auto& next_clear = enabled ? modified_clear : original_clear;
        if (!write(budget, next_budget.data(), next_budget.size()) ||
            !write(clear, next_clear.data(), next_clear.size())) {
            const auto& old_budget = active ? modified_budget : original_budget;
            const auto& old_clear = active ? modified_clear : original_clear;
            const bool budget_restored = write(budget, old_budget.data(), old_budget.size());
            const bool clear_restored = write(clear, old_clear.data(), old_clear.size());
            healthy = budget_restored && clear_restored;
            return false;
        }
        active = enabled;
        return true;
    }
};
