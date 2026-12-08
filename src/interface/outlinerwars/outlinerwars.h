// The outliner's Wars group (re/outliner_wars.md): what it lists, in which order, and its text.
// Knows nothing about the game: outlinerwars_runtime.inl reads the game into Blocks, BuildRows
// turns them into the rows the group shows.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace outlinerwars {

// What a row is, and the order of the sections inside a war's block.
enum class Kind : uint8_t {
    War,            // a war's title (left click: open or close the block; right click: the war's window)
    Summary,        // war exhaustion, under the title, or a section's "N more"; a click opens the war's window
    Section,        // a section's heading (click: open or close the section); its id is the section's Kind
    Battle,         // a battle in a system, ours against theirs
    Fleet,          // an enemy fleet in our territory
    Incoming,       // an enemy fleet travelling to one of our systems
    Ground,         // one of our planets invaded or bombarded
    OccupiedSystem, // one of our systems whose starbase the enemy holds
    OccupiedPlanet, // one of our planets the enemy controls
    Claim,          // our claim on an enemy system we don't hold
    PastBattle,     // one of the war's last battles
};

// What clicking a row shows.
// Combat: a fleet in the battle, selected so the game shows its combat window, and centred on.
enum class Target : uint8_t { None, Fleet, System, Combat };

// One thing in a war's block before it is sorted into its section.
struct Item {
    Kind kind = Kind::Fleet;
    std::string text;   // left, the main text
    std::string detail; // right, under it (a system, a strength)
    Target target = Target::None;
    uint32_t id = 0xFFFFFFFF;     // fleet or system id
    uint32_t system = 0xFFFFFFFF; // where it is, for the detail text
    int64_t order = 0;            // larger first within a section (strength, date)
    int64_t value = 0;            // a second number for the text (the other side's strength)
};

constexpr size_t kSections = 11; // Kind's values

constexpr uint32_t kHostileBlock = 0xFFFFFFFF; // the block of hostiles we are not at war with

struct Block {
    uint32_t warId = kHostileBlock;
    std::string title;   // the war's name, or "Hostile"
    std::string summary; // exhaustion; empty for the hostile block
    std::vector<Item> items;
    size_t more[kSections] = {}; // items TrimItems dropped, by Kind
};

struct Row {
    Kind kind = Kind::War;
    std::string text;
    std::string detail;
    Target target = Target::None;
    uint32_t id = 0xFFFFFFFF;
    uint32_t warId = kHostileBlock; // the block it belongs to
};

inline const char* SectionTitle(Kind kind) {
    switch (kind) {
    case Kind::Battle:
        return "Battles";
    case Kind::Fleet:
        return "Enemy fleets";
    case Kind::Incoming:
        return "Incoming";
    case Kind::Ground:
        return "Under attack";
    case Kind::OccupiedSystem:
        return "Occupied systems";
    case Kind::OccupiedPlanet:
        return "Occupied planets";
    case Kind::Claim:
        return "Claims";
    case Kind::PastBattle:
        return "Recent battles";
    default:
        return "";
    }
}

// The game's colour codes, as its own text holds them (NWar::GetFormattedWarExhaustion): 0x11
// and a letter from interface/fonts.gfx's textcolors, the text, then 0x11 '!' to end it. (The
// `§R` form is what script and localisation write; the text boxes show that as it is.)
inline std::string Paint(char colour, const std::string& text) {
    if (text.empty())
        return text;
    return std::string("\x11") + colour + text + "\x11!";
}

// `text` without its colour codes, for the log.
inline std::string Plain(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\x11')
            ++i;
        else
            out += text[i];
    }
    return out;
}

// A section heading's colour: what is being taken from us red, what is coming pink, our claims
// green, the record grey.
inline char SectionColour(Kind kind) {
    switch (kind) {
    case Kind::Fleet:
    case Kind::Incoming:
        return 'P';
    case Kind::Claim:
        return 'G';
    case Kind::PastBattle:
        return 'g';
    default:
        return 'R';
    }
}

// An item's right-hand text: strengths red, a raid yellow, a battle's outcome green or red.
inline std::string ItemDetail(const Item& item) {
    switch (item.kind) {
    case Kind::Fleet:
    case Kind::Incoming:
    case Kind::Battle:
        return Paint('R', item.detail);
    case Kind::Ground:
        return Paint('Y', item.detail);
    case Kind::PastBattle:
        return Paint(item.value ? 'G' : 'R', item.detail);
    default:
        return item.detail;
    }
}

constexpr Kind kSectionOrder[] = {Kind::Battle, Kind::Fleet, Kind::Incoming, Kind::Ground,
                                  Kind::OccupiedSystem, Kind::OccupiedPlanet, Kind::Claim, Kind::PastBattle};

// Every item of a block, shown or counted in a "more" row.
inline size_t ItemCount(const Block& block) {
    size_t n = block.items.size();
    for (size_t m : block.more)
        n += m;
    return n;
}

// Most items a section shows; the rest are counted in a last row.
constexpr size_t kMaxPerSection = 12;

// Keeps each section's `max` largest items (by order; ties keep their order) and counts the rest
// in block.more, so only shown items need their text.
inline void TrimItems(Block& block, size_t max = kMaxPerSection) {
    std::stable_sort(block.items.begin(), block.items.end(),
                     [](const Item& a, const Item& b) { return a.order > b.order; });
    size_t kept[kSections] = {};
    std::vector<Item> items;
    for (auto& item : block.items) {
        const size_t k = static_cast<size_t>(item.kind) % kSections;
        if (kept[k] < max) {
            ++kept[k];
            items.push_back(std::move(item));
        } else {
            ++block.more[k];
        }
    }
    block.items = std::move(items);
}

// What the player closed: a war's whole block (Kind::War) or one of its sections, by war id.
inline uint64_t CollapseKey(uint32_t warId, Kind kind) {
    return static_cast<uint64_t>(warId) << 8 | static_cast<uint8_t>(kind);
}

// A war's block title row: the war's name on the left (orange; the hostile block red), cut off
// with "..." by the text box when long; on the right "-" while it is open, or "+" and how many
// items it holds while it is closed. (The left text box holds about 18 characters, the right one
// a few; colour codes take no room.)
inline Row TitleRow(const Block& block, bool open) {
    std::string detail = open ? "-" : "+";
    if (!open && ItemCount(block))
        detail += std::to_string(ItemCount(block));
    const char colour = block.warId == kHostileBlock ? 'R' : 'H';
    return {Kind::War, Paint(colour, block.title), Paint('g', detail), Target::None, block.warId, block.warId};
}

// The rows of all blocks: each block's title, then (unless closed) its summary and each
// non-empty section's heading and items, strongest or newest first. Wars keep the order given.
// A closed section shows only its heading, with "+" and its count.
inline std::vector<Row> BuildRows(std::vector<Block> blocks, const std::set<uint64_t>& collapsed) {
    std::vector<Row> rows;
    for (auto& block : blocks) {
        const bool open = !collapsed.count(CollapseKey(block.warId, Kind::War));
        rows.push_back(TitleRow(block, open));
        if (!open)
            continue;
        if (!block.summary.empty())
            rows.push_back({Kind::Summary, "Exhaustion", block.summary, Target::None, 0xFFFFFFFF, block.warId});
        for (Kind section : kSectionOrder) {
            std::vector<const Item*> items;
            for (const auto& item : block.items)
                if (item.kind == section)
                    items.push_back(&item);
            const size_t more = block.more[static_cast<size_t>(section) % kSections];
            if (items.empty() && !more)
                continue;
            std::stable_sort(items.begin(), items.end(),
                             [](const Item* a, const Item* b) { return a->order > b->order; });
            const bool sectionOpen = !collapsed.count(CollapseKey(block.warId, section));
            const std::string count = std::to_string(items.size() + more);
            rows.push_back({Kind::Section, Paint(SectionColour(section), SectionTitle(section)),
                            sectionOpen ? count : Paint('g', "+" + count), Target::None,
                            static_cast<uint32_t>(section), block.warId});
            if (!sectionOpen)
                continue;
            for (const Item* item : items)
                rows.push_back({item->kind, item->text, ItemDetail(*item), item->target, item->id, block.warId});
            if (more)
                rows.push_back({Kind::Summary, Paint('g', std::to_string(more) + " more"), "", Target::None,
                                0xFFFFFFFF, block.warId});
        }
    }
    return rows;
}

// Fleet power as the game keeps it (binary fixed point, 1.0 = 32768) in the game's short form:
// 950, 12.3k, 4.56M.
inline std::string FormatPower(int64_t raw) {
    const double value = static_cast<double>(raw) / 32768.0;
    char buf[32];
    if (value < 0)
        return "0";
    if (value < 1000)
        snprintf(buf, sizeof(buf), "%.0f", value);
    else if (value < 1e6)
        snprintf(buf, sizeof(buf), "%.1fk", value / 1e3);
    else if (value < 1e9)
        snprintf(buf, sizeof(buf), "%.2fM", value / 1e6);
    else
        snprintf(buf, sizeof(buf), "%.2fB", value / 1e9);
    return buf;
}

// War exhaustion (decimal fixed point, 1.0 = 100000, a share of 1) as a whole percentage.
inline std::string FormatPercent(int64_t raw) {
    if (raw < 0)
        raw = 0;
    if (raw > 0 && raw < 500) // under half a percent: some, but it rounds to none
        return "<1%";
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld%%", static_cast<long long>((raw * 100 + 50000) / 100000));
    return buf;
}

// The colour of a war exhaustion: green under a third, yellow under two thirds, red above. Theirs
// the other way round: high is good for us.
inline char ExhaustionColour(int64_t raw, bool ours) {
    const int level = raw < 33334 ? 0 : raw < 66667 ? 1 : 2;
    static const char kOurs[] = {'G', 'Y', 'R'}, kTheirs[] = {'R', 'Y', 'G'};
    return ours ? kOurs[level] : kTheirs[level];
}

// The war's exhaustion, ours then theirs, for the right-hand text of the row under its title.
inline std::string Summary(int64_t oursRaw, int64_t theirsRaw) {
    return Paint(ExhaustionColour(oursRaw, true), FormatPercent(oursRaw)) + "/" +
           Paint(ExhaustionColour(theirsRaw, false), FormatPercent(theirsRaw));
}

// A game date (hours since the epoch, 360-day years) as Y.MM.DD.
inline std::string FormatDate(int32_t hours) {
    constexpr int32_t kEpochHours = 43800000;
    const int days = (hours - kEpochHours) / 24;
    char buf[32];
    snprintf(buf, sizeof(buf), "%d.%02d.%02d", days / 360, days % 360 / 30 + 1, days % 30 + 1);
    return buf;
}

} // namespace outlinerwars
