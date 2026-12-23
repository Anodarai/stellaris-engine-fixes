// Outliner preferences and campaign-local fleet history. Dates are game hours.
// Only the UI consumes the history. No game objects are retained or modified.
#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "natsort.h"

namespace fleetsort {

enum class Mode { Name, Date, Vanilla };

inline Mode Parse(std::string_view text) {
    return text == "date" ? Mode::Date : text == "vanilla" ? Mode::Vanilla : Mode::Name;
}

// The order the outliner button switches to, and an order's name in its tooltip.
inline Mode Next(Mode mode) {
    return mode == Mode::Name ? Mode::Date : mode == Mode::Date ? Mode::Vanilla : Mode::Name;
}

inline const char* Label(Mode mode) {
    return mode == Mode::Name ? "Name" : mode == Mode::Date ? "Oldest first" : "Game order";
}

struct Key {
    std::string name;
    int32_t created = INT32_MAX;
};

// Vanilla bypasses this comparator entirely. Equal keys retain the input order.
inline bool Less(Mode mode, const Key& a, const Key& b) {
    if (mode == Mode::Date && a.created != b.created)
        return a.created < b.created;
    int cmp = natsort::Compare(a.name, b.name);
    return cmp ? cmp < 0 : a.created < b.created;
}

class Dates {
    // Full reference, including its generation. Sorted for reproducible sidecars.
    std::map<uint32_t, int32_t> dates_;

  public:
    int32_t Get(uint32_t id) const {
        auto it = dates_.find(id);
        return it == dates_.end() ? INT32_MAX : it->second;
    }

    // Always replace on creation, even when a slot's generation wraps. A split
    // also goes through CreateNewFleet, before it copies the parent's ships.
    void Created(uint32_t id, int32_t now) {
        if (id != UINT32_MAX && now > 0 && now < INT32_MAX)
            dates_[id] = now;
    }

    void Merged(uint32_t source, uint32_t target) {
        Created(target, (std::min)(Get(source), Get(target)));
        dates_.erase(source);
    }

    template <class Alive> void Prune(Alive alive) {
        for (auto it = dates_.begin(); it != dates_.end();) {
            if (alive(it->first))
                ++it;
            else
                it = dates_.erase(it);
        }
    }

    std::string Serialize() const {
        std::string text;
        for (auto [id, date] : dates_)
            text += std::to_string(id) + " " + std::to_string(date) + "\n";
        return text;
    }

    // Bad or duplicate entries invalidate the entire snapshot.
    bool Restore(std::string_view text) {
        dates_.clear();
        Dates parsed;
        auto number = [&](auto& value, char delimiter) {
            auto end = text.data() + text.size();
            auto result = std::from_chars(text.data(), end, value);
            if (result.ec != std::errc{} || result.ptr == end || *result.ptr != delimiter)
                return false;
            text.remove_prefix(result.ptr + 1 - text.data());
            return true;
        };
        while (!text.empty()) {
            uint32_t id;
            int32_t date;
            if (!number(id, ' ') || id == UINT32_MAX || !number(date, '\n') || date <= 0 ||
                date == INT32_MAX || !parsed.dates_.emplace(id, date).second)
                return false;
        }
        dates_.swap(parsed.dates_);
        return true;
    }
};

} // namespace fleetsort
