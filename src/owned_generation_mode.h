#pragma once
#include <string_view>

enum class OwnedGenerationMode { Optimized, Disabled, Stock };

inline OwnedGenerationMode ParseOwnedGenerationMode(std::wstring_view value) {
    if (value == L"disabled") return OwnedGenerationMode::Disabled;
    if (value == L"stock") return OwnedGenerationMode::Stock;
    return OwnedGenerationMode::Optimized;
}
inline const wchar_t* OwnedGenerationModeValue(OwnedGenerationMode mode) {
    switch (mode) {
    case OwnedGenerationMode::Disabled: return L"disabled";
    case OwnedGenerationMode::Stock: return L"stock";
    default: return L"optimized";
    }
}
// Disabled only retires expired offers. Stock bypasses offer preservation and
// restores the game's original attempt selection and clear call.
template<class Patch, class Native, class Optimized, class Expire>
bool DispatchOwnedGeneration(OwnedGenerationMode mode, Patch patch, Native native, Optimized optimized, Expire expire) {
    if (mode == OwnedGenerationMode::Disabled) { expire(); return true; }
    if (!patch(mode == OwnedGenerationMode::Optimized)) return false;
    if (mode == OwnedGenerationMode::Stock) native(); else optimized();
    return true;
}
