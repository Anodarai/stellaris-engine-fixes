// The species list's search, expansion memory and refresh pace (src/interface/specieslist).
#include <cstdio>
#include "../src/interface/specieslist/specieslist.h"

using namespace specieslist;
static int failures = 0;
static void Check(const char* what, bool ok) {
    if (!ok) {
        printf("FAIL %s\n", what);
        ++failures;
    }
}
static std::wstring Q(const char32_t* s) {
    size_t n = 0;
    while (s[n])
        ++n;
    return Query(reinterpret_cast<const uint32_t*>(s), n);
}

int main() {
    Check("a blank box is no search", Q(U"").empty() && Q(U"   ").empty());
    Check("spaces are trimmed", Q(U"  dark   elf ") == L"dark elf");
    Check("outside the BMP", Q(U"\U0001F600") == L"\xD83D\xDE00");
    Check("no query matches all", Matches(L"", "Human") && Matches(L"", ""));
    Check("part of a name", Matches(L"uma", "Human"));
    Check("case", Matches(L"HUMAN", "human") && Matches(L"human", "HUMAN"));
    Check("accents in the name", Matches(L"zoldar", "Z\xC3\xB6ldar"));
    Check("accents in the query", Matches(Q(U"Z\u00F6l"), "Zoldar"));
    Check("not a match", !Matches(L"blorg", "Human") && !Matches(L"human", ""));
    Check("colour codes don't split a name", Matches(L"human", "\xC2\xA7YHu\xC2\xA7!man"));
    Check("nor count as text", !Matches(L"y", "\xC2\xA7YHu\xC2\xA7!man"));
    Check("Cyrillic", Matches(Q(U"\u043B\u044E\u0434"), "\xD0\x9B\xD1\x8E\xD0\xB4\xD0\xB8"));
    Check("longer than the name", !Matches(L"humans", "Human"));

    Expansion e;
    e.Remember({1, 2});
    Check("nothing to do yet", !e.Pending());
    e.Changed(true);
    Check("a search opens what it finds", e.Pending() && e.ShouldOpen(9, 0));
    e.Applied();
    e.Remember({9}); // the search's own rows
    Check("applied once", !e.Pending());
    e.Changed(true);
    e.Applied();
    e.Changed(false);
    Check("clearing restores", e.Pending() && e.ShouldOpen(1, 0) && e.ShouldOpen(2, 0) && !e.ShouldOpen(9, 0));
    Check("and opens the selected row's group", e.ShouldOpen(9, 9));
    e.Applied();
    e.Remember({3});
    e.Changed(false);
    Check("remembers again after", e.ShouldOpen(3, 0) && !e.ShouldOpen(1, 0));

    Pace p(500);
    Check("the first refresh is due", p.Due(0));
    p.Ran(1000);
    Check("then waits", !p.Due(1000) && !p.Due(1499) && p.Due(1500));

    puts(failures ? "specieslist: FAILED" : "specieslist: all passed");
    return failures != 0;
}
