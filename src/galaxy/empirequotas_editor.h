// The "Empire Quotas" tab of the galaxy setup screen, without game access: what it shows, what a click
// does, and how its rules go back into the ini (empirequotas_tab.inl has the game's side).
//
// The editor has three screens: the list of rules, one rule, and one part of a rule (its ethics,
// authorities, civics, origins or species classes). Render() gives the cells of the current screen for
// a panel's size; Click() takes a cell's action. After a click that changed the settings, Changed() is
// true once: the tab then writes Settings() to the ini (RewriteIni) and uses them for the next galaxy.
#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "empirequotas.h"

namespace empirequotas {

constexpr int kMaxRuleLines = 64; // rule1 .. rule64

// --- The ini --------------------------------------------------------------------------------

// A rule as its ini line; ParseRule reads the same rule back.
inline std::string FormatRule(const Rule& rule) {
    std::string out;
    auto word = [&](const std::string& key, const std::string& value) {
        if (!out.empty())
            out += ' ';
        out += key + "=" + value;
    };
    if (!rule.name.empty())
        word("name", rule.name);
    if (rule.min > 0)
        word("min", std::to_string(rule.min));
    if (rule.max >= 0)
        word("max", std::to_string(rule.max));
    if (rule.percent >= 0) {
        char text[32];
        snprintf(text, sizeof(text), "%.10g", rule.percent);
        word("percent", text);
    }
    auto list = [&](const std::string& key, const Keys& keys) {
        std::string value;
        for (const std::string& k : keys)
            value += (value.empty() ? "" : ",") + k;
        if (!value.empty())
            word(key, value);
    };
    for (int p = 0; p < kParts; ++p) {
        const std::string part = PartName(p);
        list(part, rule.want.all[p]);
        list(IsMulti(p) ? part + "_any" : part, rule.want.any[p]);
        list("not_" + part, rule.want.none[p]);
    }
    if (rule.want.nomadic >= 0)
        word("nomadic", rule.want.nomadic ? "yes" : "no");
    return out;
}

// What the tab edits: [empire_quotas]' switches and rule lines.
struct IniSettings {
    bool enabled = false;
    bool includePlayer = true;
    std::vector<std::string> rules;
};

// The host's settings as text for the other players of a multiplayer game (empirequotas_mp.inl).
inline std::string MakeHostText(const IniSettings& s) {
    std::string out = std::string("sef-quotas-1 ") + (s.enabled ? "1 " : "0 ") + (s.includePlayer ? "1\n" : "0\n");
    for (const std::string& rule : s.rules)
        out += rule + "\n";
    return out;
}
inline bool ReadHostText(std::string_view text, IniSettings& s) {
    constexpr std::string_view head = "sef-quotas-1 ";
    s = {};
    auto flag = [&](size_t at) { return text[at] == '0' || text[at] == '1'; };
    if (text.size() < head.size() + 4 || text.substr(0, head.size()) != head || text.back() != '\n' ||
        !flag(head.size()) || text[head.size() + 1] != ' ' || !flag(head.size() + 2) || text[head.size() + 3] != '\n')
        return false;
    s.enabled = text[head.size()] == '1';
    s.includePlayer = text[head.size() + 2] == '1';
    for (size_t pos = head.size() + 4; pos < text.size();) {
        const size_t nl = text.find('\n', pos);
        s.rules.emplace_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }
    return s.rules.size() <= static_cast<size_t>(kMaxRuleLines);
}

namespace detail {

inline bool SameText(std::string_view a, std::string_view b) {
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return lower(x) == lower(y); });
}

// "rule12" -> 12; 0 for any other key.
inline int RuleNumber(std::string_view key) {
    int n = 0;
    if (key.size() < 5 || !SameText(key.substr(0, 4), "rule") || !ParseCount(key.substr(4), n) || key[4] == '0')
        return 0;
    return n;
}

} // namespace detail

// The ini's text with [empire_quotas]' enabled, include_player and rule lines replaced; every other
// line, comments included, stays as it is. The section is added at the end when there is none. New
// rule lines go where the first old one was, else after the section's last line.
inline std::string RewriteIni(std::string_view text, const IniSettings& s) {
    const std::string eol = text.find("\r\n") != std::string_view::npos || text.find('\n') == std::string_view::npos
                                ? "\r\n"
                                : "\n";
    std::vector<std::string> lines; // without their line ends
    for (size_t pos = 0; pos < text.size();) {
        size_t nl = text.find('\n', pos);
        std::string_view line = text.substr(pos, nl == std::string_view::npos ? nl : nl - pos);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        lines.emplace_back(line);
        pos = nl == std::string_view::npos ? text.size() : nl + 1;
    }
    // The first section of the name, as the reader takes it: [begin, end).
    size_t begin = 0, end = lines.size();
    bool found = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string_view line = lines[i];
        if (i == 0 && line.substr(0, 3) == "\xEF\xBB\xBF")
            line.remove_prefix(3);
        line = detail::Trim(line);
        size_t close = line.empty() || line[0] != '[' ? std::string_view::npos : line.find(']');
        if (close == std::string_view::npos)
            continue;
        if (found) {
            end = i;
            break;
        }
        if (detail::SameText(detail::Trim(line.substr(1, close - 1)), "empire_quotas")) {
            found = true;
            begin = i + 1;
        }
    }
    if (!found) {
        if (!lines.empty() && !detail::Trim(lines.back()).empty())
            lines.emplace_back();
        lines.emplace_back("[empire_quotas]");
        begin = end = lines.size();
    }
    std::vector<std::string> body;
    size_t ruleAt = std::string::npos;
    bool enabledDone = false, playerDone = false;
    for (size_t i = begin; i < end; ++i) {
        std::string_view line = detail::Trim(lines[i]);
        size_t eq = line.empty() || line[0] == ';' || line[0] == '#' ? std::string_view::npos : line.find('=');
        std::string_view key = eq == std::string_view::npos ? std::string_view{} : detail::Trim(line.substr(0, eq));
        if (detail::RuleNumber(key)) {
            if (ruleAt == std::string::npos)
                ruleAt = body.size();
        } else if (detail::SameText(key, "enabled")) {
            if (!enabledDone)
                body.push_back(std::string("enabled=") + (s.enabled ? "1" : "0"));
            enabledDone = true;
        } else if (detail::SameText(key, "include_player")) {
            if (!playerDone)
                body.push_back(std::string("include_player=") + (s.includePlayer ? "1" : "0"));
            playerDone = true;
        } else {
            body.push_back(lines[i]);
        }
    }
    if (ruleAt == std::string::npos) {
        ruleAt = body.size();
        while (ruleAt > 0 && detail::Trim(body[ruleAt - 1]).empty())
            --ruleAt;
    }
    std::vector<std::string> added;
    if (!enabledDone)
        added.push_back(std::string("enabled=") + (s.enabled ? "1" : "0"));
    if (!playerDone && !s.includePlayer)
        added.push_back("include_player=0");
    for (size_t i = 0; i < s.rules.size(); ++i)
        added.push_back("rule" + std::to_string(i + 1) + "=" + s.rules[i]);
    body.insert(body.begin() + static_cast<std::ptrdiff_t>(ruleAt), added.begin(), added.end());

    std::string out;
    auto put = [&](const std::string& line) { out += line + eol; };
    for (size_t i = 0; i < begin; ++i)
        put(lines[i]);
    for (const std::string& line : body)
        put(line);
    for (size_t i = end; i < lines.size(); ++i)
        put(lines[i]);
    return out;
}

// --- The editor -----------------------------------------------------------------------------

// What a part can be, by key, with the name the player reads. Sorted by name by whoever fills it.
struct Option {
    std::string key, name;
};
struct Catalog {
    std::vector<Option> parts[kParts];

    std::string Name(int part, const std::string& key) const {
        for (const Option& o : parts[part])
            if (o.key == key)
                return o.name;
        return key; // from a mod that is not loaded
    }
};

// What tells the keys of options [first, last) apart, in words: civic_machine_warbots and
// civic_individual_machine_warbots give "machine" and "individual machine".
inline std::vector<std::string> DistinctKeyParts(const std::vector<Option>& options, size_t first, size_t last) {
    std::vector<std::vector<std::string>> words;
    size_t shortest = SIZE_MAX;
    for (size_t i = first; i < last; ++i) {
        std::vector<std::string> w(1);
        for (char c : options[i].key) {
            if (c == '_')
                w.emplace_back();
            else
                w.back() += c;
        }
        shortest = (std::min)(shortest, w.size());
        words.push_back(std::move(w));
    }
    auto same = [&](size_t n, bool fromEnd) {
        for (const auto& w : words)
            if (w[fromEnd ? w.size() - 1 - n : n] != words[0][fromEnd ? words[0].size() - 1 - n : n])
                return false;
        return true;
    };
    size_t front = 0, back = 0;
    while (front + 1 < shortest && same(front, false))
        ++front;
    while (front + back + 1 < shortest && same(back, true))
        ++back;
    std::vector<std::string> parts;
    for (const auto& w : words) {
        std::string text;
        for (size_t i = front; i + back < w.size(); ++i)
            text += (text.empty() ? "" : " ") + w[i];
        parts.push_back(std::move(text));
    }
    return parts;
}

// Sorts each part by name and tells options with the same name apart by their keys.
inline void FinishCatalog(Catalog& catalog) {
    for (std::vector<Option>& part : catalog.parts) {
        std::sort(part.begin(), part.end(), [](const Option& a, const Option& b) {
            auto lower = [](std::string s) {
                for (char& c : s)
                    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
                return s;
            };
            const std::string x = lower(a.name), y = lower(b.name);
            return x != y ? x < y : a.key < b.key;
        });
        for (size_t i = 0; i < part.size();) {
            size_t end = i + 1;
            const std::string name = part[i].name;
            while (end < part.size() && detail::SameText(part[end].name, name))
                ++end;
            const std::vector<std::string> own = DistinctKeyParts(part, i, end);
            for (size_t k = i; end - i > 1 && k < end; ++k)
                part[k].name += " (" + own[k - i] + ")";
            i = end;
        }
    }
}

struct EditorRect {
    int x = 0, y = 0, w = 0, h = 0;
};

inline bool Overlap(const EditorRect& a, const EditorRect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// Where the setup screen's three tab buttons go: ours one step after the second when that fits, else
// all three spread over the settings' width, shrunk when they are wider than a third of it.
struct TabPlaces {
    int x[3] = {};
    float scale = 1;
    bool moved = false; // the game's two as well
};
inline TabPlaces PlaceTabs(int first, int second, int width, int left, int right) {
    TabPlaces p;
    const int step = second - first;
    if (step >= width && second + step + width <= right) {
        p.x[0] = first, p.x[1] = second, p.x[2] = second + step;
        return p;
    }
    const int third = (right - left) / 3;
    p.moved = true;
    p.scale = (std::min)(1.0f, static_cast<float>(third - 4) / static_cast<float>((std::max)(width, 1)));
    const int shown = static_cast<int>(static_cast<float>(width) * p.scale);
    for (int i = 0; i < 3; ++i)
        p.x[i] = left + i * third + (third - shown) / 2;
    return p;
}

enum class CellRole { Label, Action, Row };
enum class CellColour { Plain, Good, Warn, Bad };

enum class Do {
    Nothing,
    Toggle,   // list
    Player,
    Add,
    Open,     // arg: item
    PrevPage, // list and pick
    NextPage,
    MinDown,  // rule
    MinUp,
    MaxDown,
    MaxUp,
    ShareDown,
    ShareUp,
    Nomads,
    Part,     // arg: part
    Delete,
    Back,     // rule and pick
    Choose,   // pick; arg: option
    Clear,
};

struct Cell {
    CellRole role = CellRole::Label;
    EditorRect rect;
    std::string text;
    Do action = Do::Nothing;
    int arg = 0;
    CellColour colour = CellColour::Plain;
};

// Whose quotas the tab shows: the player's own on the single-player screen; in a multiplayer lobby the
// host's own, or for the other players what the host sent, which they can only read.
enum class Place { Single, Host, Guest };

class Editor {
  public:
    // Goes back to the list when it changes.
    void SetPlace(Place place) {
        if (place != place_)
            Home();
        place_ = place;
    }

    // `lines`: the ini's rule lines in order. A line that can't be read is kept and shown as such.
    void Load(const IniSettings& s) {
        const Place place = place_;
        *this = Editor{};
        place_ = place;
        enabled_ = s.enabled;
        includePlayer_ = s.includePlayer;
        for (const std::string& line : s.rules) {
            Item item;
            if (!ParseRule(line, item.rule, item.error)) {
                item.raw = line;
                item.rule = Rule{};
            }
            items_.push_back(std::move(item));
        }
    }

    // What to write to the ini. Rules that ask for nothing yet are left out.
    IniSettings Settings() const {
        IniSettings s;
        s.enabled = enabled_;
        s.includePlayer = includePlayer_;
        for (const Item& item : items_) {
            if (!item.error.empty())
                s.rules.push_back(item.raw);
            else if (!item.rule.want.Empty())
                s.rules.push_back(FormatRule(item.rule));
        }
        return s;
    }

    bool Changed() {
        bool was = changed_;
        changed_ = false;
        return was;
    }

    // Shown under the list until the next click (a failed write, for example).
    void SetNotice(std::string text) { notice_ = std::move(text); }

    // Back to the list, as when the setup screen opens.
    void Home() {
        DropEmpty();
        screen_ = Screen::List;
        page_ = 0;
        confirmDelete_ = false;
    }

    // The current screen's cells for a panel of this size.
    std::vector<Cell> Render(int width, int height, const Catalog& catalog) {
        cells_.clear();
        width_ = (std::max)(width, 300);
        height_ = (std::max)(height, kMinHeight);
        switch (screen_) {
        case Screen::List:
            RenderList(catalog);
            break;
        case Screen::Rule:
            RenderRule(catalog);
            break;
        case Screen::Pick:
            RenderPick(catalog);
            break;
        }
        return cells_;
    }

    void Click(Do action, int arg, const Catalog& catalog) {
        const bool confirming = confirmDelete_;
        confirmDelete_ = false;
        notice_.clear();
        if (action == Do::PrevPage || action == Do::NextPage) {
            page_ += action == Do::NextPage ? 1 : -1; // clamped when drawn
            return;
        }
        if (screen_ == Screen::List) {
            if (place_ != Place::Guest)
                ClickList(action, arg);
            return;
        }
        if (item_ < 0 || item_ >= static_cast<int>(items_.size())) {
            Home();
            return;
        }
        Item& item = items_[item_];
        if (screen_ == Screen::Pick) {
            ClickPick(item.rule.want, action, arg, catalog);
            return;
        }
        if (action == Do::Delete) {
            if (!confirming) {
                confirmDelete_ = true;
                return;
            }
            const bool saved = !item.error.empty() || !item.rule.want.Empty();
            items_.erase(items_.begin() + item_);
            changed_ |= saved;
            Home();
            return;
        }
        if (action == Do::Back) {
            const int page = listPage_;
            Home();
            page_ = page;
            return;
        }
        if (!item.error.empty())
            return;
        ClickRule(item.rule, action, arg, catalog);
    }

    static constexpr int kMinHeight = 12 * 34; // of a panel: the rule screen's lines

    // One line for a rule: how many empires, then what they must have.
    static std::string Summary(const Rule& rule, const Catalog& catalog) { return Amount(rule) + ": " + Wants(rule, catalog); }

  private:
    static constexpr int kLine = 34, kButton = 30, kGap = 6;
    static constexpr int kPickColumns = 2;

    enum class Screen { List, Rule, Pick };
    struct Item {
        Rule rule;
        std::string raw, error; // a line that can't be read
    };

    // --- Text ---
    static std::string Number(double v) {
        char text[32];
        snprintf(text, sizeof(text), "%.10g", v);
        return text;
    }

    static std::string Amount(const Rule& r) {
        std::string out = r.percent >= 0 ? Number(r.percent) + "%" : "";
        auto add = [&](const std::string& s) { out += (out.empty() ? "" : ", ") + s; };
        if (r.max >= 0 && r.max == r.min)
            add(r.max == 0 ? "none" : "exactly " + std::to_string(r.max));
        else {
            if (r.min > 0)
                add("at least " + std::to_string(r.min));
            if (r.max >= 0)
                add(r.max == 0 ? "none" : "at most " + std::to_string(r.max));
        }
        return out.empty() ? "no amount set" : out;
    }

    static std::string PartText(const Criterion& c, int p, const Catalog& catalog) {
        std::string out;
        auto add = [&](const std::string& s) { out += (out.empty() ? "" : ", ") + s; };
        for (const std::string& k : c.all[p])
            add(catalog.Name(p, k));
        std::string any;
        for (const std::string& k : c.any[p])
            any += (any.empty() ? "" : " or ") + catalog.Name(p, k);
        if (!any.empty())
            add(any);
        for (const std::string& k : c.none[p])
            add("not " + catalog.Name(p, k));
        return out;
    }

    static std::string Wants(const Rule& r, const Catalog& catalog) {
        std::string out = r.want.nomadic == 1 ? "Nomads" : r.want.nomadic == 0 ? "no Nomads" : "";
        for (int p = 0; p < kParts; ++p) {
            std::string part = PartText(r.want, p, catalog);
            if (!part.empty())
                out += (out.empty() ? "" : ", ") + part;
        }
        return out.empty() ? "nothing chosen yet" : out;
    }

    // Text that fits `width` pixels, cut between UTF-8 characters.
    static std::string Fit(const std::string& s, int width) {
        const size_t limit = static_cast<size_t>((std::max)(width / 8, 4));
        size_t chars = 0;
        size_t cut = s.size();
        for (size_t i = 0; i < s.size(); ++i) {
            if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80)
                continue;
            if (chars == limit - 3)
                cut = i;
            ++chars;
        }
        return chars <= limit ? s : s.substr(0, cut) + "...";
    }

    static const char* PartTitle(int p) {
        static const char* const titles[kParts] = {"Ethics", "Authority", "Civics", "Origin", "Species class"};
        return titles[p];
    }

    // --- Drawing ---
    void Put(CellRole role, int x, int y, int w, std::string text, Do action = Do::Nothing, int arg = 0,
             CellColour colour = CellColour::Plain) {
        cells_.push_back({role, {x, y, w, kButton}, Fit(text, w - 12), action, arg, colour});
    }

    // Prev, "page / pages" and next, centred; clamps page_. Nothing when one page is enough.
    void Pager(int y, int count, int perPage) {
        const int pages = (std::max)(1, (count + perPage - 1) / perPage);
        page_ = (std::min)((std::max)(page_, 0), pages - 1);
        if (pages < 2)
            return;
        const int middle = width_ / 2;
        Put(CellRole::Action, middle - 130, y, 60, "<", Do::PrevPage);
        Put(CellRole::Label, middle - 64, y, 128, std::to_string(page_ + 1) + " / " + std::to_string(pages));
        Put(CellRole::Action, middle + 70, y, 60, ">", Do::NextPage);
    }

    void RenderList(const Catalog& catalog) {
        const int third = (width_ - 2 * kGap) / 3;
        const bool guest = place_ == Place::Guest;
        const CellRole button = guest ? CellRole::Label : CellRole::Action;
        const char* const whose = place_ == Place::Single ? "My random empire: " : "Players' random: ";
        Put(button, 0, 0, third, enabled_ ? "Quotas: On" : "Quotas: Off", guest ? Do::Nothing : Do::Toggle, 0,
            enabled_ ? CellColour::Good : CellColour::Bad);
        Put(button, third + kGap, 0, third, std::string(whose) + (includePlayer_ ? "Yes" : "No"),
            guest ? Do::Nothing : Do::Player);
        if (!guest && static_cast<int>(items_.size()) < kMaxRuleLines)
            Put(CellRole::Action, 2 * (third + kGap), 0, third, "Add quota", Do::Add);
        const int rows = (std::max)(1, (height_ - 3 * kLine) / kLine);
        const int count = static_cast<int>(items_.size());
        Pager(height_ - 2 * kLine, count, rows);
        bool bad = false, idle = false;
        for (const Item& item : items_) {
            bad = bad || !item.error.empty();
            idle = idle || (item.error.empty() && !HasAmount(item.rule));
        }
        for (int i = page_ * rows, y = kLine; i < count && i < (page_ + 1) * rows; ++i, y += kLine) {
            const Item& item = items_[i];
            std::string text = item.error.empty() ? Summary(item.rule, catalog) : "Can't read: " + item.raw;
            Put(CellRole::Row, 0, y, width_, std::move(text), guest ? Do::Nothing : Do::Open, i,
                !item.error.empty() ? CellColour::Bad
                : HasAmount(item.rule) ? CellColour::Plain
                                       : CellColour::Warn);
        }
        std::string status = "Quotas for the galaxy's random empires. Click one to change it.";
        CellColour colour = CellColour::Plain;
        if (!notice_.empty()) {
            status = notice_;
            colour = guest ? CellColour::Plain : CellColour::Bad;
        } else if (guest) {
            status = "The host sets the quotas for this galaxy.";
        } else if (bad) {
            status = "Delete the quotas that can't be read: until then none apply.";
            colour = CellColour::Bad;
        } else if (!items_.empty() && !enabled_) {
            status = "Quotas are off: the game picks every random empire.";
            colour = CellColour::Warn;
        } else if (idle) {
            status = "A quota without an amount does nothing.";
            colour = CellColour::Warn;
        } else if (items_.empty()) {
            status = "No quotas: the game picks every random empire.";
        }
        Put(CellRole::Label, 0, height_ - kLine, width_, status, Do::Nothing, 0, colour);
    }

    static bool HasAmount(const Rule& r) { return r.percent >= 0 || r.min > 0 || r.max >= 0; }

    void RenderRule(const Catalog& catalog) {
        if (item_ < 0 || item_ >= static_cast<int>(items_.size())) {
            screen_ = Screen::List;
            RenderList(catalog);
            return;
        }
        const Item& item = items_[item_];
        const Rule& r = item.rule;
        int y = 0;
        std::string title = "Quota " + std::to_string(item_ + 1);
        if (!r.name.empty())
            title += " (" + r.name + ")";
        Put(CellRole::Label, 0, y, width_, title);
        y += kLine;
        if (!item.error.empty()) {
            Put(CellRole::Label, 0, y, width_, item.raw);
            Put(CellRole::Label, 0, y + kLine, width_, item.error, Do::Nothing, 0, CellColour::Bad);
        } else {
            const int label = width_ / 2 - kGap, step = 50, value = width_ - label - 2 * step - 3 * kGap;
            auto spin = [&](const char* what, const std::string& text, Do down, Do up) {
                Put(CellRole::Label, 0, y, label, what);
                Put(CellRole::Action, label + kGap, y, step, "-", down);
                Put(CellRole::Label, label + step + 2 * kGap, y, value, text);
                Put(CellRole::Action, width_ - step, y, step, "+", up);
                y += kLine;
            };
            spin("Share of random empires", r.percent >= 0 ? Number(r.percent) + "%" : "not set", Do::ShareDown, Do::ShareUp);
            spin("At least", r.min > 0 ? std::to_string(r.min) : "not set", Do::MinDown, Do::MinUp);
            spin("At most", r.max < 0 ? "no limit" : r.max == 0 ? "none" : std::to_string(r.max), Do::MaxDown, Do::MaxUp);
            Put(CellRole::Row, 0, y, width_,
                std::string("Nomads: ") + (r.want.nomadic < 0 ? "any" : r.want.nomadic ? "only nomad empires" : "never"),
                Do::Nomads, 0, r.want.nomadic < 0 ? CellColour::Plain : CellColour::Good);
            y += kLine;
            for (int p = 0; p < kParts; ++p, y += kLine) {
                std::string text = PartText(r.want, p, catalog);
                Put(CellRole::Row, 0, y, width_, std::string(PartTitle(p)) + ": " + (text.empty() ? "any" : text), Do::Part,
                    p, text.empty() ? CellColour::Plain : CellColour::Good);
            }
            if (r.want.Empty())
                Put(CellRole::Label, 0, y, width_, "Choose what these empires must have.", Do::Nothing, 0, CellColour::Warn);
        }
        const int half = (width_ - kGap) / 2;
        Put(CellRole::Action, 0, height_ - kLine, half, confirmDelete_ ? "Click again to delete" : "Delete quota",
            Do::Delete, 0, CellColour::Bad);
        Put(CellRole::Action, half + kGap, height_ - kLine, half, "Back to all quotas", Do::Back);
    }

    enum class Mark { Off, All, Any, None };
    static Mark MarkOf(const Criterion& c, int p, const std::string& key) {
        return Has(c.all[p], key) ? Mark::All : Has(c.any[p], key) ? Mark::Any : Has(c.none[p], key) ? Mark::None : Mark::Off;
    }

    void RenderPick(const Catalog& catalog) {
        if (item_ < 0 || item_ >= static_cast<int>(items_.size())) {
            screen_ = Screen::List;
            RenderList(catalog);
            return;
        }
        const Criterion& c = items_[item_].rule.want;
        Put(CellRole::Label, 0, 0, width_,
            std::string(PartTitle(part_)) + (IsMulti(part_) ? ": click for all of, one of, never, any"
                                                            : ": click for one of, never, any"));
        const int rows = (std::max)(1, (height_ - 3 * kLine) / kLine), perPage = rows * kPickColumns;
        const int count = static_cast<int>(order_.size());
        Pager(height_ - 2 * kLine, count, perPage);
        const int w = (width_ - (kPickColumns - 1) * kGap) / kPickColumns;
        for (int i = page_ * perPage, n = 0; i < count && n < perPage; ++i, ++n) {
            const std::string& key = order_[i];
            const Mark mark = MarkOf(c, part_, key);
            const char* prefix = mark == Mark::All   ? "All of: "
                                 : mark == Mark::Any ? "One of: "
                                 : mark == Mark::None ? "Never: "
                                                      : "";
            Put(CellRole::Row, (n / rows) * (w + kGap), kLine + (n % rows) * kLine, w, prefix + catalog.Name(part_, key),
                Do::Choose, i,
                mark == Mark::Off    ? CellColour::Plain
                : mark == Mark::None ? CellColour::Bad
                : mark == Mark::Any  ? CellColour::Warn
                                     : CellColour::Good);
        }
        const int half = (width_ - kGap) / 2;
        Put(CellRole::Action, 0, height_ - kLine, half, "Clear", Do::Clear);
        Put(CellRole::Action, half + kGap, height_ - kLine, half, "Done", Do::Back);
    }

    // --- Clicks ---
    void ClickList(Do action, int arg) {
        if (action == Do::Toggle) {
            enabled_ = !enabled_;
            changed_ = true;
        } else if (action == Do::Player) {
            includePlayer_ = !includePlayer_;
            changed_ = true;
        } else if (action == Do::Add && static_cast<int>(items_.size()) < kMaxRuleLines) {
            enabled_ |= items_.empty(); // the first quota is meant to apply
            Item item;
            item.rule.min = 1;
            items_.push_back(std::move(item));
            OpenItem(static_cast<int>(items_.size()) - 1);
        } else if (action == Do::Open && arg >= 0 && arg < static_cast<int>(items_.size())) {
            OpenItem(arg);
        }
    }

    void OpenItem(int index) {
        listPage_ = page_;
        item_ = index;
        screen_ = Screen::Rule;
    }

    void ClickRule(Rule& r, Do action, int arg, const Catalog& catalog) {
        const Rule before = r;
        switch (action) {
        case Do::ShareUp: // the next multiple of 5
            r.percent = r.percent < 0 ? 5 : (std::min)(100.0, (std::floor(r.percent / 5) + 1) * 5);
            break;
        case Do::ShareDown:
            r.percent = r.percent <= 5 ? -1 : (std::ceil(r.percent / 5) - 1) * 5;
            break;
        case Do::MinUp:
            r.min = (std::min)(r.min + 1, 200);
            if (r.max >= 0 && r.max < r.min)
                r.max = r.min;
            break;
        case Do::MinDown:
            r.min = (std::max)(r.min - 1, 0);
            break;
        case Do::MaxUp:
            r.max = r.max < 0 ? (std::max)(r.min, 1) : (std::min)(r.max + 1, 200);
            break;
        case Do::MaxDown: // 0 (none) comes before no limit
            if (r.max >= 0)
                --r.max;
            if (r.max >= 0 && r.min > r.max)
                r.min = r.max;
            break;
        case Do::Nomads:
            r.want.nomadic = r.want.nomadic < 0 ? 1 : r.want.nomadic == 1 ? 0 : -1;
            break;
        case Do::Part:
            if (arg >= 0 && arg < kParts)
                OpenPart(r.want, arg, catalog);
            return;
        default:
            return;
        }
        // Until the rule asks for something it is not written, so nothing changed for the ini.
        if (!before.want.Empty() || !r.want.Empty())
            changed_ = true;
    }

    // The part's options, the chosen ones first; the order stays while the screen is open.
    void OpenPart(const Criterion& c, int part, const Catalog& catalog) {
        part_ = part;
        screen_ = Screen::Pick;
        page_ = 0;
        order_.clear();
        for (const Keys* keys : {&c.all[part], &c.any[part], &c.none[part]})
            detail::AddUnique(order_, *keys);
        for (const Option& o : catalog.parts[part])
            if (MarkOf(c, part, o.key) == Mark::Off)
                order_.push_back(o.key);
    }

    void ClickPick(Criterion& c, Do action, int arg, const Catalog&) {
        if (action == Do::Back) {
            screen_ = Screen::Rule;
            page_ = 0;
            return;
        }
        auto drop = [](Keys& keys, const std::string& key) {
            keys.erase(std::remove(keys.begin(), keys.end(), key), keys.end());
        };
        if (action == Do::Clear) {
            changed_ |= !c.all[part_].empty() || !c.any[part_].empty() || !c.none[part_].empty();
            c.all[part_].clear();
            c.any[part_].clear();
            c.none[part_].clear();
            return;
        }
        if (action != Do::Choose || arg < 0 || arg >= static_cast<int>(order_.size()))
            return;
        const std::string& key = order_[arg];
        const Mark mark = MarkOf(c, part_, key);
        drop(c.all[part_], key);
        drop(c.any[part_], key);
        drop(c.none[part_], key);
        if (mark == Mark::Off)
            (IsMulti(part_) ? c.all : c.any)[part_].push_back(key);
        else if (mark == Mark::All)
            c.any[part_].push_back(key);
        else if (mark == Mark::Any)
            c.none[part_].push_back(key);
        changed_ = true;
    }

    // Rules left without a requirement are not kept.
    void DropEmpty() {
        items_.erase(std::remove_if(items_.begin(), items_.end(),
                                    [](const Item& i) { return i.error.empty() && i.rule.want.Empty(); }),
                     items_.end());
        item_ = -1;
    }

    bool enabled_ = false, includePlayer_ = true, changed_ = false, confirmDelete_ = false;
    std::vector<Item> items_;
    std::string notice_;
    Screen screen_ = Screen::List;
    Place place_ = Place::Single;
    int page_ = 0, listPage_ = 0, item_ = -1, part_ = 0;
    int width_ = 0, height_ = 0;
    Keys order_; // the picker's keys, as listed
    std::vector<Cell> cells_;
};

} // namespace empirequotas
