// Exercise the actual callbacks after all image checks, with only local stand-ins.
// The last pass deliberately changes native answers to exercise mismatch handling.
namespace combatcheck {
using namespace combatwork_runtime;
bool mismatch;
int started, settingsCalls, containsCalls;
combatwork::Row ships[6], records[6];
uint8_t idlerFlag, *idlerPtr = &idlerFlag;
uint32_t ids[32];

template <class T> void Put(uint8_t* addr, int offset, T value) {
    memcpy(addr + offset, &value, sizeof(value));
}
void __fastcall Fill(const Range* range, void**, void*, void*, void*) {
    started = range->start;
    for (int i = started; i < range->end; ++i) {
        ships[i].bytes[0] = i < 5 ? 7 : 9;
        records[i].bytes[0] = mismatch && i == 0 ? 1 : 2;
    }
}
bool TargetRows(bool verify) {
    targetStats.verify = verify;
    nativeParallel = &Fill;
    uint8_t participants[0xb0]{};
    Put(participants, 0x80, &ships[0]);
    Put(participants, 0x98, &records[0]);
    for (int off : {0x88, 0x8c, 0xa0, 0xa4})
        Put(participants, off, 6);
    void* functor[] = {participants + 0x78, participants, participants};
    for (int i = 0; i < 6; ++i) {
        ships[i].bytes[0] = records[i].bytes[0] = 0;
        Put(ships[i].bytes, 56, i < 5 ? UINT32_MAX : 123u);
        Put(records[i].bytes, 56, targets.initialType);
    }
    Range range{nullptr, 1, 0, 6, 2, 1, 1};
    ParallelHook(&range, functor, nullptr, nullptr, nullptr);
    return range.start == 0 && started == (verify ? 0 : 4) && ships[0].bytes[0] == 7 && ships[5].bytes[0] == 9 &&
           records[0].bytes[0] == (mismatch ? 1 : 2) && targetStats.disabled.load() == mismatch;
}

uint16_t __fastcall Flags(const void*, const void*) {
    return ++settingsCalls == 3 && mismatch ? 43 : 42;
}
void* __fastcall BuildRows(void* out, const void* fleet) {
    if (SettingsHook(out, ships) != 42)
        return nullptr;
    if (fleet && !BuildHook(out, nullptr))
        return nullptr;
    // The third native call is the inner hit. The outer hit must go native after it.
    return SettingsHook(out, ships) == (mismatch && !fleet ? 43 : 42) ? out : nullptr;
}
bool Controllers(bool verify, bool multiplayer) {
    nativeSettings = &Flags;
    nativeBuild = &BuildRows;
    controllers.idler = &idlerPtr;
    controllers.multiplayer = 0;
    idlerFlag = multiplayer;
    controllerStats.verify = verify;
    settingsCalls = 0;
    // A separate inner pass and two outer calls. Null fleet skips the recursion.
    return BuildHook(ids, ships) == ids && !currentControllers && settingsCalls == (verify || multiplayer ? 4 : 2) &&
           controllerStats.disabled.load() == mismatch;
}
bool __fastcall Contains(const uint8_t*, const uint32_t* key) {
    ++containsCalls;
    return std::binary_search(ids, ids + 32, *key) != (mismatch && containsCalls == 7);
}
void* __fastcall FindPath(void* result, void*, void*, void*, void*, void*, void*) {
    uint8_t list[24]{};
    Put(list, 8, &ids[0]);
    Put(list, 16, 32);
    Put(list, 20, 32);
    for (uint32_t key = 0; key < 32; ++key) {
        const bool got = key % 2 ? ContainsHook<1>(list, &key) : ContainsHook<0>(list, &key);
        if (got != ((key % 2 == ids[0]) != (mismatch && key == 6)))
            return nullptr;
    }
    return result;
}
bool SearchIds(bool verify) {
    nativeSearch = &FindPath;
    nativeContains[0] = nativeContains[1] = &Contains;
    bypassStats.verify = verify;
    for (uint32_t parity : {0u, 1u}) {
        for (uint32_t i = 0; i < 32; ++i)
            ids[i] = 2 * i + parity;
        containsCalls = 0;
        if (SearchHook(ids, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ids || currentSearch ||
            containsCalls != (verify ? 32 : 6) || bypassStats.disabled.load() != mismatch)
            return false;
    }
    return true;
}
template <class Check> void Run(Check check) {
    check(Controllers(false, true), "controller cache inactive in multiplayer");
    for (bool verify : {false, true}) {
        check(TargetRows(verify), verify ? "verify full target range" : "skip repeated target rows");
        check(Controllers(verify, false), verify ? "verify controller flags" : "nested controller passes");
        check(SearchIds(verify), verify ? "verify both bypass endpoints" : "index expires after each search");
    }
    mismatch = true;
    check(TargetRows(true) && !controllerStats.disabled && !bypassStats.disabled, "target mismatch");
    check(Controllers(true, false) && !bypassStats.disabled, "controller mismatch");
    check(SearchIds(true), "bypass mismatch");
}
} // namespace combatcheck
