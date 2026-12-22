#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace planorders {

// Until the AI's commands are executed, a colony's queue still looks empty. Remember
// the colonies that passed the game's check for this walk only. Called on AI workers.
class Pass {
    std::vector<const void*> ordered;

public:
    bool Admit(const void* colony) {
        if (!colony || std::find(ordered.begin(), ordered.end(), colony) != ordered.end())
            return false;
        ordered.push_back(colony);
        return true;
    }

    std::size_t Size() const { return ordered.size(); }
    void Clear() { ordered.clear(); }
};

} // namespace planorders
