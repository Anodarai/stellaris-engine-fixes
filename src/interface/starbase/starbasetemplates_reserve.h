// Pure minimum-stockpile reserve policy, input parsing, serialization and panel model for
// starbase templates. Nothing here touches game memory.
#pragma once
#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdint>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "starbasetemplates_panel.h"

namespace starbasetemplates {

inline constexpr int64_t kFixedScale = 100000;
inline constexpr int kMaxReserveResources = 256;
inline constexpr int64_t kMaxReserveUnits = 1000000000000LL; // 1e12; * 1e5 = 1e17 < INT64_MAX

enum class ReserveUnit { None, Number, Percent };

struct ReserveRule {
    ReserveUnit unit = ReserveUnit::None;
    int64_t value = 0; // Number: whole units [0..kMaxReserveUnits]; Percent: [0..100]
    bool Active() const { return unit != ReserveUnit::None && value > 0; }
    bool operator==(const ReserveRule& o) const {
        if (!Active() && !o.Active())
            return true;
        return unit == o.unit && value == o.value;
    }
    bool operator!=(const ReserveRule& o) const { return !(*this == o); }
};

inline std::string ResourceDisplayName(std::string key) {
    if (key.size() > 3 && key.compare(0, 3, "sr_") == 0)
        key.erase(0, 3);
    std::replace(key.begin(), key.end(), '_', ' ');
    if (!key.empty())
        key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
    return key;
}

inline std::string FormatCompactUnits(int64_t units) {
    if (units < 0)
        return "0";
    if (units >= 1000000 && units % 1000000 == 0)
        return std::to_string(units / 1000000) + "m";
    if (units >= 10000 && units % 1000 == 0)
        return std::to_string(units / 1000) + "k";
    return std::to_string(units);
}

inline std::string FormatRule(const ReserveRule& r) {
    if (!r.Active())
        return "off";
    if (r.unit == ReserveUnit::Percent)
        return std::to_string(r.value) + "%";
    return std::to_string(r.value);
}

inline std::string FormatRuleCompact(const ReserveRule& r) {
    if (!r.Active())
        return "off";
    if (r.unit == ReserveUnit::Percent)
        return std::to_string(r.value) + "%";
    return FormatCompactUnits(r.value);
}

// Effective minimum stockpile in fixed-point units (1.0 = 100000).
// Returns 0 when inactive or when a percentage is requested for an uncapped resource.
inline int64_t EffectiveThresholdFixed(const ReserveRule& rule, int64_t maxStockFixed) {
    if (!rule.Active())
        return 0;
    if (rule.unit == ReserveUnit::Number) {
        const int64_t units = std::clamp<int64_t>(rule.value, 0, kMaxReserveUnits);
        return units * kFixedScale;
    }
    if (rule.unit == ReserveUnit::Percent) {
        if (maxStockFixed <= 0 || maxStockFixed == INT64_MAX)
            return 0;
        const int64_t pct = std::clamp<int64_t>(rule.value, 0, 100);
        return (maxStockFixed / 100) * pct + ((maxStockFixed % 100) * pct) / 100;
    }
    return 0;
}

inline bool ValidResourceKey(const std::string& key) {
    if (key.empty() || key.size() > 128)
        return false;
    for (unsigned char c : key)
        if (c < 0x21 || c > 0x7E)
            return false;
    return true;
}

struct ReserveConfig {
    bool advanced = false;
    std::map<std::string, ReserveRule> rules;

    ReserveRule RuleFor(const std::string& key) const {
        const auto it = rules.find(key);
        return it == rules.end() ? ReserveRule{} : it->second;
    }
    bool SetRule(const std::string& key, ReserveRule rule) {
        if (!ValidResourceKey(key))
            return false;
        if (!rule.Active()) {
            rules.erase(key);
            return true;
        }
        if (rule.unit == ReserveUnit::Percent)
            rule.value = std::clamp<int64_t>(rule.value, 1, 100);
        else if (rule.unit == ReserveUnit::Number)
            rule.value = std::clamp<int64_t>(rule.value, 1, kMaxReserveUnits);
        else
            return false;
        if (!rules.count(key) && rules.size() >= static_cast<size_t>(kMaxReserveResources))
            return false;
        rules[key] = rule;
        return true;
    }
    void Clear(const std::string& key) { rules.erase(key); }
    void ClearAll() { rules.clear(); }
    bool IsDefault() const { return !advanced && rules.empty(); }
    int ActiveCount() const {
        if (!advanced)
            return RuleFor("alloys").Active() ? 1 : 0;
        int n = 0;
        for (const auto& kv : rules)
            if (kv.second.Active())
                ++n;
        return n;
    }
    bool AnyActive() const { return ActiveCount() > 0; }

    std::string Serialize() const {
        std::vector<std::pair<std::string, ReserveRule>> active;
        for (const auto& kv : rules)
            if (kv.second.Active() && ValidResourceKey(kv.first))
                active.push_back(kv);
        std::ostringstream out;
        out << "SEF_RESERVE_1 " << (advanced ? 1 : 0) << ' ' << active.size();
        for (const auto& kv : active)
            out << ' ' << std::quoted(kv.first) << ' ' << (kv.second.unit == ReserveUnit::Percent ? 'P' : 'N') << ' '
                << kv.second.value;
        return out.str();
    }

    bool Deserialize(const std::string& text) {
        if (text.size() > 64 * 1024)
            return false;
        std::istringstream in(text);
        std::string header;
        int adv = 0;
        size_t count = 0;
        if (!(in >> header >> adv >> count) || header != "SEF_RESERVE_1" || (adv != 0 && adv != 1) ||
            count > static_cast<size_t>(kMaxReserveResources))
            return false;
        ReserveConfig parsed;
        parsed.advanced = adv != 0;
        for (size_t i = 0; i < count; ++i) {
            std::string key;
            char unit = 0;
            int64_t value = 0;
            if (!(in >> std::quoted(key) >> unit >> value) || !ValidResourceKey(key) || value <= 0)
                return false;
            ReserveRule rule;
            if (unit == 'P') {
                if (value > 100)
                    return false;
                rule = {ReserveUnit::Percent, value};
            } else if (unit == 'N') {
                if (value > kMaxReserveUnits)
                    return false;
                rule = {ReserveUnit::Number, value};
            } else {
                return false;
            }
            parsed.rules[key] = rule;
        }
        std::string extra;
        if (in >> extra)
            return false;
        *this = std::move(parsed);
        return true;
    }
};

struct ResourceSnapshot {
    std::string key;
    std::string name;
    int64_t stock = 0;    // fixed-point (1.0 = 100000)
    int64_t maxStock = 0; // fixed-point (<= 0 or INT64_MAX means uncapped)
    int64_t cost = 0;     // fixed-point order cost
};

struct ReserveCheckResult {
    bool allowed = true;
    std::string blockedKey;
    std::string blockedName;
    ReserveRule rule;
    int64_t thresholdFixed = 0;
    int64_t remainingFixed = 0;
};

// Checks whether queueing an order with `resources` (stock, maxStock, cost) respects `config`.
// A resource's minimum stockpile blocks ONLY when `cost > 0` for that resource.
inline ReserveCheckResult CheckReserve(const ReserveConfig& config, const std::vector<ResourceSnapshot>& resources) {
    ReserveCheckResult result;
    for (const auto& r : resources) {
        if (r.cost <= 0)
            continue;
        if (!config.advanced && r.key != "alloys")
            continue;
        const auto rule = config.RuleFor(r.key);
        if (!rule.Active())
            continue;
        const int64_t threshold = EffectiveThresholdFixed(rule, r.maxStock);
        if (threshold <= 0)
            continue;
        // Avoid signed overflow if stock is huge negative/positive.
        const int64_t remaining = (r.stock < INT64_MIN + r.cost) ? INT64_MIN : (r.stock - r.cost);
        if (remaining < threshold) {
            result.allowed = false;
            result.blockedKey = r.key;
            result.blockedName = r.name.empty() ? ResourceDisplayName(r.key) : r.name;
            result.rule = rule;
            result.thresholdFixed = threshold;
            result.remainingFixed = remaining;
            return result;
        }
    }
    return result;
}

inline std::string ReserveBlockReason(const ReserveCheckResult& r) {
    if (r.allowed)
        return {};
    return "Waiting: " + r.blockedName + " reserve (" + FormatRuleCompact(r.rule) + ")";
}

inline std::string ReserveButtonLabel(const ReserveConfig& config) {
    if (!config.advanced) {
        const auto alloys = config.RuleFor("alloys");
        return alloys.Active() ? "Reserve: " + FormatRuleCompact(alloys) : std::string("Reserve: off");
    }
    const int n = config.ActiveCount();
    if (n == 0)
        return "Reserve: off (adv)";
    if (n == 1) {
        for (const auto& kv : config.rules)
            if (kv.second.Active())
                return kv.first == "alloys" ? "Reserve: " + FormatRuleCompact(kv.second) + " (adv)"
                                            : std::string("Reserve: 1 set");
    }
    return "Reserve: " + std::to_string(n) + " set";
}

// Parses user input such as "500", "2.5k", "1m", "25%", "0", "off".
inline bool ParseReserveInput(const std::string& raw, ReserveRule& out, std::string& error) {
    size_t a = 0, b = raw.size();
    while (a < b && std::isspace(static_cast<unsigned char>(raw[a])))
        ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(raw[b - 1])))
        --b;
    std::string s = raw.substr(a, b - a);
    std::string lower = s;
    for (char& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower.empty() || lower == "off" || lower == "none" || lower == "-") {
        out = {};
        return true;
    }
    // Percentage: "<int>%"
    if (lower.back() == '%') {
        std::string num = lower.substr(0, lower.size() - 1);
        while (!num.empty() && std::isspace(static_cast<unsigned char>(num.back())))
            num.pop_back();
        if (num.empty()) {
            error = "Enter 0-100% (e.g. 25%) or a number";
            return false;
        }
        int64_t pct = 0;
        for (char c : num) {
            if (!std::isdigit(static_cast<unsigned char>(c))) {
                error = "Percentage must be a whole number 0-100%";
                return false;
            }
            pct = pct * 10 + (c - '0');
            if (pct > 100) {
                error = "Percentage must be between 0% and 100%";
                return false;
            }
        }
        out = pct == 0 ? ReserveRule{} : ReserveRule{ReserveUnit::Percent, pct};
        return true;
    }
    // Number: optional k/m suffix, optional commas/underscores, optional decimal with k/m.
    int64_t mult = 1;
    if (lower.back() == 'k' || lower.back() == 'm') {
        mult = lower.back() == 'k' ? 1000LL : 1000000LL;
        lower.pop_back();
        while (!lower.empty() && std::isspace(static_cast<unsigned char>(lower.back())))
            lower.pop_back();
    }
    if (lower.empty()) {
        error = "Enter a number (e.g. 500, 2k) or % (e.g. 25%)";
        return false;
    }
    bool sawDot = false, sawDigit = false;
    int64_t whole = 0, frac = 0, fracDiv = 1;
    for (char c : lower) {
        if (c == ',' || c == '_')
            continue;
        if (c == '.') {
            if (sawDot || mult == 1) {
                error = "Enter a whole number (e.g. 500, 2.5k) or %";
                return false;
            }
            sawDot = true;
            continue;
        }
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            error = "Enter a number (e.g. 500, 2k) or % (e.g. 25%)";
            return false;
        }
        sawDigit = true;
        if (!sawDot) {
            if (whole > (kMaxReserveUnits / mult)) {
                error = "Value is too large";
                return false;
            }
            whole = whole * 10 + (c - '0');
        } else if (fracDiv < mult) {
            frac = frac * 10 + (c - '0');
            fracDiv *= 10;
        }
    }
    if (!sawDigit || whole > kMaxReserveUnits / mult) {
        error = "Value is too large";
        return false;
    }
    const int64_t total = whole * mult + (frac * (mult / fracDiv));
    if (total > kMaxReserveUnits) {
        error = "Value is too large";
        return false;
    }
    out = total == 0 ? ReserveRule{} : ReserveRule{ReserveUnit::Number, total};
    return true;
}

// ---- Panel view model for Reserve mode ----

struct ReserveRow {
    std::string key;
    std::string label;
    bool selected = false;
    bool isPreset = false;
    ReserveRule preset;
};

struct ReservePageView {
    std::vector<ReserveRow> rows;
    int page = 0, pages = 1;
    std::string selectedKey;
    std::string pageLabel;
    std::string statusLabel;
};

inline std::string FormatResourceRuleSummary(const ReserveRule& rule, int64_t maxStockFixed) {
    if (!rule.Active())
        return "off";
    if (rule.unit == ReserveUnit::Percent) {
        if (maxStockFixed > 0 && maxStockFixed < INT64_MAX) {
            const int64_t keepUnits = EffectiveThresholdFixed(rule, maxStockFixed) / kFixedScale;
            return std::to_string(rule.value) + "% (" + FormatCompactUnits(keepUnits) + ")";
        }
        return std::to_string(rule.value) + "% (uncapped)";
    }
    return FormatCompactUnits(rule.value);
}

inline std::string FormatResourceLiveStatus(const ResourceSnapshot& r, const ReserveRule& rule, size_t limit = 46) {
    const std::string name = r.name.empty() ? ResourceDisplayName(r.key) : r.name;
    const int64_t stockUnits = r.stock / kFixedScale;
    std::string text = name + ": " + FormatCompactUnits(stockUnits);
    if (r.maxStock > 0 && r.maxStock < INT64_MAX)
        text += "/" + FormatCompactUnits(r.maxStock / kFixedScale);
    if (rule.Active()) {
        const int64_t keepUnits = EffectiveThresholdFixed(rule, r.maxStock) / kFixedScale;
        text += " (keep " + FormatCompactUnits(keepUnits) + ")";
    }
    return Ellipsize(text, limit);
}

inline ReservePageView BuildReserveView(const ReserveConfig& config, const std::vector<ResourceSnapshot>& resources,
                                        const std::string& selectedKey, int page, int perPage = 10,
                                        size_t labelBytes = 40, size_t statusBytes = 46) {
    ReservePageView view;
    perPage = (std::max)(1, perPage);
    if (!config.advanced) {
        const auto alloysRule = config.RuleFor("alloys");
        ResourceSnapshot alloysSnap;
        alloysSnap.key = "alloys";
        alloysSnap.name = "Alloys";
        bool foundAlloys = false;
        for (const auto& r : resources) {
            if (r.key == "alloys") {
                alloysSnap = r;
                foundAlloys = true;
                break;
            }
        }
        view.selectedKey = "alloys";
        view.page = 0;
        view.pages = 1;
        view.pageLabel = "Simple mode: Alloys only";
        view.statusLabel = foundAlloys ? FormatResourceLiveStatus(alloysSnap, alloysRule, statusBytes)
                                       : Ellipsize("Alloys min: " + FormatRule(alloysRule), statusBytes);

        // Row 0: current Alloys value (clicking opens custom input dialog)
        ReserveRow custom;
        custom.key = "alloys";
        custom.isPreset = false;
        custom.selected = true;
        custom.label = Ellipsize("Alloys min: " + FormatResourceRuleSummary(alloysRule, alloysSnap.maxStock),
                                 labelBytes);
        view.rows.push_back(std::move(custom));

        static const struct {
            const char* text;
            ReserveRule rule;
        } presets[] = {
            {"Off (no minimum)", {ReserveUnit::None, 0}},
            {"Keep 500", {ReserveUnit::Number, 500}},
            {"Keep 1000", {ReserveUnit::Number, 1000}},
            {"Keep 2500", {ReserveUnit::Number, 2500}},
            {"Keep 5000", {ReserveUnit::Number, 5000}},
            {"Keep 10% of max", {ReserveUnit::Percent, 10}},
            {"Keep 25% of max", {ReserveUnit::Percent, 25}},
            {"Keep 50% of max", {ReserveUnit::Percent, 50}},
        };
        for (const auto& p : presets) {
            if (static_cast<int>(view.rows.size()) >= perPage)
                break;
            ReserveRow row;
            row.key = "alloys";
            row.isPreset = true;
            row.preset = p.rule;
            row.selected = (alloysRule == p.rule);
            row.label = Ellipsize(std::string(row.selected ? "> " : "  ") + p.text, labelBytes);
            view.rows.push_back(std::move(row));
        }
        return view;
    }

    // Advanced mode: every resource in the database (except internal "time"), alloys first,
    // then resources with active rules, then alphabetical by display name.
    std::vector<ResourceSnapshot> list;
    list.reserve(resources.size());
    for (const auto& r : resources) {
        if (r.key.empty() || r.key == "time")
            continue;
        ResourceSnapshot copy = r;
        if (copy.name.empty())
            copy.name = ResourceDisplayName(copy.key);
        list.push_back(std::move(copy));
    }
    auto rank = [&](const ResourceSnapshot& r) {
        if (r.key == "alloys")
            return 0;
        if (config.RuleFor(r.key).Active())
            return 1;
        return 2;
    };
    std::sort(list.begin(), list.end(), [&](const ResourceSnapshot& a, const ResourceSnapshot& b) {
        const int ra = rank(a), rb = rank(b);
        if (ra != rb)
            return ra < rb;
        if (a.name != b.name)
            return a.name < b.name;
        return a.key < b.key;
    });

    const int count = static_cast<int>(list.size());
    view.pages = (std::max)(1, (count + perPage - 1) / perPage);
    view.page = std::clamp(page, 0, view.pages - 1);

    const ResourceSnapshot* selSnap = nullptr;
    for (const auto& r : list)
        if (r.key == selectedKey) {
            selSnap = &r;
            break;
        }
    if (!selSnap && !list.empty())
        selSnap = &list[0];
    view.selectedKey = selSnap ? selSnap->key : std::string();

    const int begin = (std::min)(count, view.page * perPage);
    for (int i = begin; i < count && i < begin + perPage; ++i) {
        const auto& r = list[i];
        const auto rule = config.RuleFor(r.key);
        ReserveRow row;
        row.key = r.key;
        row.selected = (r.key == view.selectedKey);
        row.label = Ellipsize(std::string(row.selected ? "> " : "") + r.name + ": " +
                                  FormatResourceRuleSummary(rule, r.maxStock),
                              labelBytes);
        view.rows.push_back(std::move(row));
    }

    const int active = config.ActiveCount();
    view.pageLabel = count == 0 ? std::string("No resources loaded")
                                : "Page " + std::to_string(view.page + 1) + "/" + std::to_string(view.pages) + " - " +
                                      std::to_string(active) + " active";
    view.statusLabel = selSnap ? FormatResourceLiveStatus(*selSnap, config.RuleFor(selSnap->key), statusBytes)
                               : std::string("Click a resource to set a minimum");
    return view;
}

} // namespace starbasetemplates
