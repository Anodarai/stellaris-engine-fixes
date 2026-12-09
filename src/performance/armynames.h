// [speed] fast_army_names: the text CPersistentName::Serialize builds, written into one reused buffer
// instead of the game's chain of temporary strings. No game access here, so the tests run without it.
//
// The game hashes every army name of a country each time it names a new army: TakeRandomArmyName and
// TakeSequentialArmyName serialize each owned army's CPersistentName, take strlen of the result and
// PMurHash32 it (re/monthly_update_461.md). The serialization allocates and frees a string per piece.
// The text is the same either way, so the hashes and every later choice are the same.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>

#include "../core/game.h"

namespace armynames {

// Where Serialize reads, taken from its instructions (speed_patterns.h); these are the 4.5.2-4.6.1
// values.
struct Layout {
    int32_t key = 0x8;        // CPersistentName::_Key, a CString
    int32_t varsData = 0x48;  // CPersistentName::_Variables._pData
    int32_t varsSize = 0x54;  // CPersistentName::_Variables._nSize
    int32_t varStride = 0x40; // sizeof(CPersistentName::SVariable)
    int32_t varKey = 0x8;     // SVariable::_Key, a CString
    int32_t varValue = 0x38;  // SVariable::_Value._pPtr, a CPersistentName* or null
};

// Deeper names fall back to the game's function. Army names nest two or three levels.
constexpr int kMaxDepth = 32;

// Appends what CPersistentName::Serialize returns for `name`:
// - the key up to its first NUL (the game assigns it with strlen);
// - for each variable, 0x07 and then SVariable::Serialize: the variable's key up to its first NUL
//   (operator+(const CString&, char) copies it with strlen), 0x07, '(', the value's own Serialize
//   when it has a value, 0x07, ')'.
// So the text never holds a NUL. False when the names nest deeper than kMaxDepth; `out` is then
// incomplete.
inline bool Append(const uint8_t* name, const Layout& l, std::string& out, int depth = 0) {
    if (depth > kMaxDepth)
        return false;
    const auto& key = *reinterpret_cast<const game::String*>(name + l.key);
    out.append(key.data(), strlen(key.data()));
    const uint8_t* var = *reinterpret_cast<const uint8_t* const*>(name + l.varsData);
    const int32_t count = *reinterpret_cast<const int32_t*>(name + l.varsSize);
    for (int32_t i = 0; i < count; ++i, var += l.varStride) {
        const auto& varKey = *reinterpret_cast<const game::String*>(var + l.varKey);
        out += '\x07';
        out.append(varKey.data(), strlen(varKey.data()));
        out += '\x07';
        out += '(';
        if (const uint8_t* value = *reinterpret_cast<const uint8_t* const*>(var + l.varValue))
            if (!Append(value, l, out, depth + 1))
                return false;
        out += '\x07';
        out += ')';
    }
    return true;
}

} // namespace armynames
