// The species view's list ([interface] species_search and the rest): what does not touch the game.
// Matching names, the expansion state around a search and the refresh pace; specieslist_test.cpp
// runs it without the game. See re/species_list.md.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

#include "../../performance/natsort.h"

namespace specieslist {

inline std::wstring Wide(std::string_view utf8) {
    std::wstring out;
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n > 0) {
        out.resize(static_cast<size_t>(n));
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    }
    return out;
}

// An edit box's text (UTF-32) as a query: outer spaces dropped, runs of them made one.
inline std::wstring Query(const uint32_t* text, size_t length) {
    std::wstring out;
    for (size_t i = 0; i < length; ++i) {
        const uint32_t c = text[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0) {
            if (!out.empty() && out.back() != L' ')
                out += L' ';
        } else if (c < 0x10000) {
            out += static_cast<wchar_t>(c);
        } else if (c < 0x110000) {
            out += static_cast<wchar_t>(0xD800 + ((c - 0x10000) >> 10));
            out += static_cast<wchar_t>(0xDC00 + ((c - 0x10000) & 0x3FF));
        }
    }
    if (!out.empty() && out.back() == L' ')
        out.pop_back();
    return out;
}

// Whether a displayed name (UTF-8, perhaps with colour codes) contains the query; upper and lower
// case and accents make no difference.
inline bool Matches(const std::wstring& query, std::string_view name) {
    if (query.empty())
        return true;
    const std::wstring text = Wide(natsort::StripMarkup(name));
    return !text.empty() &&
           FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC,
                           text.c_str(), static_cast<int>(text.size()), query.c_str(), static_cast<int>(query.size()),
                           nullptr, nullptr, nullptr, 0) >= 0;
}

// Which groups were open before a search. A search opens the groups it finds; clearing it puts
// back what was open, because the game forgets that with the rows it removes.
class Expansion {
  public:
    // The groups open now, by base species; ignored while a search is on.
    void Remember(const std::set<uint32_t>& open) {
        if (!searching_)
            open_ = open;
    }
    // The query changed. Returns whether the next refresh must set the groups' state.
    void Changed(bool searching) {
        searching_ = searching;
        pending_ = true;
    }
    bool Pending() const { return pending_; }
    bool Searching() const { return searching_; }
    // Whether a group should now be open; `selected` is the base species of the selected row.
    bool ShouldOpen(uint32_t base, uint32_t selected) const {
        return searching_ || base == selected || open_.count(base) != 0;
    }
    void Applied() { pending_ = false; }
    void Reset() { *this = {}; }

  private:
    std::set<uint32_t> open_;
    bool searching_ = false;
    bool pending_ = false;
};

// The list's ordinary refresh, at most once per interval. The game's own rule is "when the clock's
// hundredths divide by five", so a frame in five rebuilt the whole list.
class Pace {
  public:
    explicit Pace(uint64_t intervalMs) : interval_(intervalMs) {}
    bool Due(uint64_t nowMs) const { return !ran_ || nowMs - last_ >= interval_; }
    void Ran(uint64_t nowMs) {
        last_ = nowMs;
        ran_ = true;
    }

  private:
    uint64_t interval_;
    uint64_t last_ = 0;
    bool ran_ = false;
};

} // namespace specieslist
