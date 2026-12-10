// Repeating espionage operations ([interface] espionage_repeat). Stores which spy networks should
// automatically relaunch an operation once the previous one finishes, with its target and
// Auto-Proceed setting. Nothing here touches game memory.
#pragma once
#include <cstdint>
#include <map>
#include <sstream>
#include <string>
#include <string_view>

namespace espionagerepeat {
inline constexpr size_t kMaxNetworks = 2048;
inline constexpr size_t kMaxKeyLength = 128;

struct Entry {
    uint32_t owner = UINT32_MAX;
    std::string operationKey;
    int32_t targetScopeType = 0;
    uint32_t targetObjectId = 0;
    bool autoAccept = false;

    bool operator==(const Entry& o) const {
        return owner == o.owner && operationKey == o.operationKey && targetScopeType == o.targetScopeType &&
               targetObjectId == o.targetObjectId && autoAccept == o.autoAccept;
    }
};

inline bool ValidKey(std::string_view key) {
    if (key.empty() || key.size() > kMaxKeyLength)
        return false;
    for (unsigned char c : key) {
        if (c <= 0x20 || c >= 0x7f)
            return false;
    }
    return true;
}

struct Schedule {
    std::map<uint32_t, Entry> networks; // spy network TPdxRef id -> repeat entry

    const Entry* Find(uint32_t networkId) const {
        auto it = networks.find(networkId);
        return it == networks.end() ? nullptr : &it->second;
    }

    bool Matches(uint32_t networkId, uint32_t owner, std::string_view operationKey) const {
        const auto* e = Find(networkId);
        return e && e->owner == owner && e->operationKey == operationKey;
    }

    bool Set(uint32_t networkId, Entry entry) {
        if (networkId == UINT32_MAX || entry.owner == UINT32_MAX || !ValidKey(entry.operationKey))
            return false;
        if (!networks.count(networkId) && networks.size() >= kMaxNetworks)
            return false;
        networks[networkId] = std::move(entry);
        return true;
    }

    bool Clear(uint32_t networkId) {
        return networks.erase(networkId) > 0;
    }

    bool SetAutoAccept(uint32_t networkId, uint32_t owner, bool autoAccept) {
        auto it = networks.find(networkId);
        if (it == networks.end() || it->second.owner != owner)
            return false;
        if (it->second.autoAccept == autoAccept)
            return false;
        it->second.autoAccept = autoAccept;
        return true;
    }

    std::string Serialize() const {
        std::ostringstream out;
        out << "SEF_ESPREPEAT_1 " << networks.size();
        for (const auto& [id, e] : networks) {
            out << ' ' << id << ' ' << e.owner << ' ' << e.operationKey << ' ' << e.targetScopeType << ' '
                << e.targetObjectId << ' ' << (e.autoAccept ? 1 : 0);
        }
        return out.str();
    }

    // Transactional: on failure the current schedule is unchanged.
    bool Deserialize(const std::string& text) {
        if (text.size() > 1024 * 1024)
            return false;
        std::istringstream in(text);
        std::string magic;
        size_t count = 0;
        if (!(in >> magic >> count) || magic != "SEF_ESPREPEAT_1" || count > kMaxNetworks)
            return false;
        std::map<uint32_t, Entry> parsed;
        for (size_t i = 0; i < count; ++i) {
            std::string idToken, ownerToken, keyToken, objToken;
            int32_t scopeType = 0;
            int autoFlag = 0;
            if (!(in >> idToken >> ownerToken >> keyToken >> scopeType >> objToken >> autoFlag))
                return false;
            auto parseU32 = [](const std::string& s, uint32_t& out) {
                if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
                    return false;
                uint64_t v = 0;
                for (char c : s) {
                    v = v * 10 + static_cast<uint64_t>(c - '0');
                    if (v > UINT32_MAX)
                        return false;
                }
                out = static_cast<uint32_t>(v);
                return true;
            };
            uint32_t id = 0, owner = 0, objId = 0;
            if (!parseU32(idToken, id) || !parseU32(ownerToken, owner) || !parseU32(objToken, objId))
                return false;
            if (id == UINT32_MAX || owner == UINT32_MAX || !ValidKey(keyToken) || (autoFlag != 0 && autoFlag != 1))
                return false;
            Entry e{owner, std::move(keyToken), scopeType, objId, autoFlag != 0};
            if (!parsed.emplace(id, std::move(e)).second)
                return false;
        }
        in >> std::ws;
        if (!in.eof())
            return false;
        networks.swap(parsed);
        return true;
    }
};

inline std::string TooltipText(const char* unavailable, bool enabled, bool autoAccept) {
    std::string text = "Repeat Operation";
    if (unavailable)
        return text + "\nNot available: " + unavailable;
    if (enabled) {
        return text + ": on\n"
                      "Automatically relaunches this operation on this spy network once the current one finishes"
                      " and costs/cooldowns are met." +
               std::string(autoAccept ? "\nCommence When Ready will stay enabled on relaunch." : "") +
               "\nUncheck or Abort the operation to stop repeating.";
    }
    return text + ": off\n"
                  "Check to automatically relaunch this operation on this spy network whenever it finishes.";
}
} // namespace espionagerepeat
