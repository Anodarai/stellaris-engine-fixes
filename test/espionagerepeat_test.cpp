#include "../src/interface/espionage/espionagerepeat.h"
#include <cstdio>
#include <cstdlib>
using namespace espionagerepeat;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "espionage repeat check failed: %s\n", what);
        std::exit(1);
    }
}

int main() {
    Schedule s;
    Check(s.Find(10) == nullptr, "empty find");
    Check(!s.Matches(10, 1, "operation_gather_information"), "empty matches");
    Check(s.Set(10, Entry{1, "operation_gather_information", 0, 0, true}), "set first");
    Check(s.Matches(10, 1, "operation_gather_information"), "matches");
    Check(!s.Matches(10, 2, "operation_gather_information"), "wrong owner");
    Check(!s.Matches(10, 1, "operation_acquire_asset"), "wrong op");
    Check(s.Set(20, Entry{1, "operation_sabotage_starbase", 12, 42, false}), "set targeted");
    Check(s.networks.size() == 2, "count 2");

    // Auto-accept toggle updates existing entry for matching owner only.
    Check(s.SetAutoAccept(20, 1, true) && s.Find(20)->autoAccept, "set autoAccept true");
    Check(!s.SetAutoAccept(20, 1, true), "set autoAccept unchanged");
    Check(!s.SetAutoAccept(20, 2, false) && s.Find(20)->autoAccept, "set autoAccept wrong owner");

    // Validation on Set.
    Check(!s.Set(UINT32_MAX, Entry{1, "op", 0, 0, false}), "invalid net id");
    Check(!s.Set(30, Entry{UINT32_MAX, "op", 0, 0, false}), "invalid owner");
    Check(!s.Set(30, Entry{1, "", 0, 0, false}), "empty key");
    Check(!s.Set(30, Entry{1, "bad key", 0, 0, false}), "space in key");
    Check(!s.Set(30, Entry{1, "bad\nkey", 0, 0, false}), "control char in key");

    // Round trip and transactional deserialization.
    const std::string text = s.Serialize();
    Check(text == "SEF_ESPREPEAT_1 2 10 1 operation_gather_information 0 0 1 20 1 operation_sabotage_starbase 12 42 1",
          "serialize format");
    Schedule t;
    Check(t.Deserialize(text) && t.networks == s.networks && t.Serialize() == text, "round trip");
    Check(t.Deserialize("SEF_ESPREPEAT_1 0") && t.networks.empty(), "empty deserialize");

    t = s;
    for (const char* bad : {"", "SEF_ESPREPEAT_2 0", "SEF_ESPREPEAT_1 1 10 1 op 0 0",
                            "SEF_ESPREPEAT_1 1 10 1 op 0 0 2", "SEF_ESPREPEAT_1 1 -1 1 op 0 0 1",
                            "SEF_ESPREPEAT_1 2 10 1 op 0 0 1 10 1 op2 0 0 0",
                            "SEF_ESPREPEAT_1 0 trailing", "SEF_ESPREPEAT_1 99999"}) {
        Check(!t.Deserialize(bad) && t.networks == s.networks, bad);
    }

    // Clear and capacity limit.
    Check(s.Clear(10) && !s.Clear(10) && s.networks.size() == 1, "clear");
    Schedule full;
    for (uint32_t i = 0; i < kMaxNetworks; ++i)
        full.networks[i] = Entry{1, "op", 0, 0, false};
    Check(!full.Set(kMaxNetworks, Entry{1, "op", 0, 0, false}), "capacity limit");
    Check(full.Set(5, Entry{1, "op2", 0, 0, true}), "overwrite at capacity");

    // Tooltip text.
    Check(TooltipText(nullptr, true, true).find(": on\n") != std::string::npos, "tooltip on");
    Check(TooltipText(nullptr, true, true).find("Commence When Ready") != std::string::npos, "tooltip auto");
    Check(TooltipText(nullptr, false, false).find(": off\n") != std::string::npos, "tooltip off");
    Check(TooltipText("not your spy network", false, false).find("Not available: not your spy network") !=
              std::string::npos,
          "tooltip unavailable");

    std::puts("espionage repeat: PASS");
    return 0;
}
