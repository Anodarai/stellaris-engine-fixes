// Unit tests for armynames.h: CPersistentName::Serialize's text from fake names laid out as the game's
// (key at +8, variables' data +0x48 and count +0x54; a variable 0x40 bytes, key +8, value +0x38).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/performance/armynames.h"

static int g_failures = 0;

static void Expect(const char* what, const std::string& got, const std::string& want) {
    if (got != want) {
        ++g_failures;
        printf("FAIL %s: got \"%s\" (%zu bytes), want \"%s\" (%zu bytes)\n", what, got.c_str(), got.size(),
               want.c_str(), want.size());
    }
}

// A CString holding `text` (inline up to 15 bytes, else on the heap), NUL-terminated as std::string is.
static void SetString(uint8_t* at, const std::string& text, std::vector<std::string>& keep) {
    game::String s{};
    if (text.size() <= 0xF) {
        memcpy(s.buf, text.data(), text.size());
        s.cap = 0xF;
    } else {
        keep.push_back(text);
        s.ptr = keep.back().data();
        s.cap = text.size();
    }
    s.size = text.size();
    memcpy(at, &s, sizeof(s));
}

struct FakeName {
    alignas(8) uint8_t bytes[0x58] = {};
    std::vector<uint8_t> vars;
};

static void SetName(FakeName& n, const std::string& key, std::vector<std::string>& keep) {
    SetString(n.bytes + 0x8, key, keep);
}

static void SetVars(FakeName& n, const std::vector<std::pair<std::string, FakeName*>>& vars,
                    std::vector<std::string>& keep) {
    n.vars.assign(vars.size() * 0x40, 0);
    for (size_t i = 0; i < vars.size(); ++i) {
        SetString(n.vars.data() + i * 0x40 + 0x8, vars[i].first, keep);
        const uint8_t* value = vars[i].second ? vars[i].second->bytes : nullptr;
        memcpy(n.vars.data() + i * 0x40 + 0x38, &value, sizeof(value));
    }
    const uint8_t* data = n.vars.empty() ? nullptr : n.vars.data();
    const int32_t count = static_cast<int32_t>(vars.size());
    memcpy(n.bytes + 0x48, &data, sizeof(data));
    memcpy(n.bytes + 0x54, &count, sizeof(count));
}

static std::string Serialize(const FakeName& n, bool* ok = nullptr) {
    std::string out;
    const bool r = armynames::Append(n.bytes, armynames::Layout{}, out);
    if (ok)
        *ok = r;
    return out;
}

int main() {
    std::vector<std::string> keep;
    keep.reserve(64); // the heap strings must not move

    FakeName empty;
    SetName(empty, "", keep);
    Expect("empty name", Serialize(empty), "");

    FakeName literal;
    SetName(literal, "Home Guard", keep);
    Expect("key only, inline", Serialize(literal), "Home Guard");

    FakeName longKey;
    SetName(longKey, "ARMY_NAME_FORMAT_ASSAULT", keep);
    Expect("key only, on the heap", Serialize(longKey), "ARMY_NAME_FORMAT_ASSAULT");

    // A variable without a value: key, 0x07, "(", 0x07, ")".
    FakeName noValue;
    SetName(noValue, "FMT", keep);
    SetVars(noValue, {{"[ordinal]", nullptr}}, keep);
    Expect("variable without a value", Serialize(noValue), "FMT\x07[ordinal]\x07(\x07)");

    // Nested names, as army names are built: format, then ordinal and planet, the planet named in turn.
    FakeName ordinal, planet, planetName, army;
    SetName(ordinal, "12", keep);
    SetName(planetName, "NAME_Ironhold_Prime", keep);
    SetName(planet, "PLANET_NAME_FORMAT", keep);
    SetVars(planet, {{"NAME", &planetName}}, keep);
    SetName(army, "ARMY_NAME_ASSAULT_FORMAT", keep);
    SetVars(army, {{"[ordinal]", &ordinal}, {"[planet]", &planet}}, keep);
    Expect("nested names", Serialize(army),
           "ARMY_NAME_ASSAULT_FORMAT"
           "\x07[ordinal]\x07(12\x07)"
           "\x07[planet]\x07(PLANET_NAME_FORMAT\x07NAME\x07(NAME_Ironhold_Prime\x07)\x07)");

    // Keys are copied up to their first NUL, as the game's strlen does.
    FakeName withNul;
    SetName(withNul, std::string("AB\0CD", 5), keep);
    SetVars(withNul, {{std::string("K\0EY", 4), nullptr}}, keep);
    Expect("keys stop at a NUL", Serialize(withNul), "AB\x07K\x07(\x07)");

    // Appending keeps what was in the buffer.
    {
        std::string out = "x";
        armynames::Append(literal.bytes, armynames::Layout{}, out);
        Expect("appends", out, "xHome Guard");
    }

    // Too deep: false, so the caller uses the game's function.
    std::vector<FakeName> chain(armynames::kMaxDepth + 3);
    for (size_t i = 0; i < chain.size(); ++i) {
        SetName(chain[i], "N", keep);
        if (i + 1 < chain.size())
            SetVars(chain[i], {{"V", &chain[i + 1]}}, keep);
    }
    bool ok = true;
    Serialize(chain[0], &ok);
    if (ok) {
        ++g_failures;
        printf("FAIL a chain deeper than kMaxDepth was accepted\n");
    }
    Serialize(chain[3], &ok);
    if (!ok) {
        ++g_failures;
        printf("FAIL a chain of kMaxDepth was refused\n");
    }

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("armynames_test: all passed\n");
    return 0;
}
