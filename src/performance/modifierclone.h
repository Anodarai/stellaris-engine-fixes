// [speed] fast_modifier_clone (4.6.0+): what AddModifierInternal's deep copy of a source modifier
// reads, saved when a shared snapshot is made, and the tests that decide whether the snapshot still
// equals what a fresh copy would be. No game access, so test/modifierclone_test.cpp runs it on
// synthetic modifiers. See re/modifier_clone.md.
//
// The deep copy (Steam 4.6.2 +2D87C0) reads, from its source:
//   - the name holder pointer (+0xA0), two ints (+0xA8, +0xAC) and a byte (+0xB0);
//   - every entry (16 bytes: value, type, a fourth word) at +0x38, count +0x44;
//   - every parent record (32 bytes: refcounted modifier, multiplier, name, category, a flag byte at
//     +0x1C; the rest is padding) at +0x90, count +0x9C.
// It also reads each entry's definition category, which is fixed once the game has loaded. The
// pointers it copies are cloned through their own refcounts, so a snapshot holds a reference to each
// one: none can be freed and reused while the snapshot lives, and equal bytes mean the same objects.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace modclone {
struct Layout {
    uint32_t name = 0xA0, level = 0xA8, mask = 0xAC, flag = 0xB0;
    uint32_t types = 0x10, typeCount = 0x1C;
    uint32_t entries = 0x38, entryCount = 0x44;
    uint32_t records = 0x90, recordCount = 0x9C;
    uint32_t recordSize = 0x20;
};

struct Record {
    uint64_t modifier;
    int64_t mult;
    uint64_t name;
    uint32_t category;
    uint8_t flag;
};

template <class T>
inline T At(const uint8_t* p, uint32_t off) {
    T v;
    memcpy(&v, p + off, sizeof(T));
    return v;
}

inline Record RecordAt(const uint8_t* rec) {
    return {At<uint64_t>(rec, 0), At<int64_t>(rec, 8), At<uint64_t>(rec, 0x10), At<uint32_t>(rec, 0x18),
            At<uint8_t>(rec, 0x1C)};
}

inline bool SameRecord(const Record& a, const Record& b) {
    return a.modifier == b.modifier && a.mult == b.mult && a.name == b.name && a.category == b.category &&
           a.flag == b.flag;
}

// The source as the deep copy reads it. Buffers grow and are reused; they are never freed.
struct State {
    uint64_t name = 0;
    uint32_t level = 0, mask = 0;
    uint8_t flag = 0;
    int entryCount = 0, recordCount = 0;
    uint8_t* entries = nullptr; // entryCount * 16 bytes
    Record* records = nullptr;
    int entryCap = 0, recordCap = 0;
};

// Counts the copy would not take as they are: negative, or absurd for one modifier.
constexpr int kMaxCount = 1 << 20;

inline bool Reserve(State& s, int entries, int records) {
    if (entries > s.entryCap) {
        auto* p = static_cast<uint8_t*>(realloc(s.entries, static_cast<size_t>(entries) * 16));
        if (!p)
            return false;
        s.entries = p;
        s.entryCap = entries;
    }
    if (records > s.recordCap) {
        auto* p = static_cast<Record*>(realloc(s.records, static_cast<size_t>(records) * sizeof(Record)));
        if (!p)
            return false;
        s.records = p;
        s.recordCap = records;
    }
    return true;
}

// Save what the copy reads from `src`. False (nothing usable saved) on odd counts or no memory.
inline bool Save(State& s, const uint8_t* src, const Layout& l) {
    const int n = At<int32_t>(src, l.entryCount), m = At<int32_t>(src, l.recordCount);
    if (n < 0 || m < 0 || n > kMaxCount || m > kMaxCount || !Reserve(s, n, m))
        return false;
    s.name = At<uint64_t>(src, l.name);
    s.level = At<uint32_t>(src, l.level);
    s.mask = At<uint32_t>(src, l.mask);
    s.flag = At<uint8_t>(src, l.flag);
    s.entryCount = n;
    s.recordCount = m;
    if (n)
        memcpy(s.entries, At<const uint8_t*>(src, l.entries), static_cast<size_t>(n) * 16);
    const auto* recs = At<const uint8_t*>(src, l.records);
    for (int i = 0; i < m; ++i)
        s.records[i] = RecordAt(recs + static_cast<size_t>(i) * l.recordSize);
    return true;
}

// Does `src` still read as it did when `s` was saved? Then a fresh copy equals the snapshot.
inline bool Unchanged(const State& s, const uint8_t* src, const Layout& l) {
    if (At<uint64_t>(src, l.name) != s.name || At<uint32_t>(src, l.level) != s.level ||
        At<uint32_t>(src, l.mask) != s.mask || At<uint8_t>(src, l.flag) != s.flag ||
        At<int32_t>(src, l.entryCount) != s.entryCount || At<int32_t>(src, l.recordCount) != s.recordCount)
        return false;
    if (s.entryCount && memcmp(At<const uint8_t*>(src, l.entries), s.entries, static_cast<size_t>(s.entryCount) * 16))
        return false;
    const auto* recs = At<const uint8_t*>(src, l.records);
    for (int i = 0; i < s.recordCount; ++i)
        if (!SameRecord(RecordAt(recs + static_cast<size_t>(i) * l.recordSize), s.records[i]))
            return false;
    return true;
}

// The counts of a snapshot right after it was made; a later change to them means something wrote to
// a modifier that is shared now.
struct Shape {
    int types = 0, entries = 0, records = 0;
};

inline Shape ShapeOf(const uint8_t* mod, const Layout& l) {
    return {At<int32_t>(mod, l.typeCount), At<int32_t>(mod, l.entryCount), At<int32_t>(mod, l.recordCount)};
}

inline bool SameShape(const Shape& a, const Shape& b) {
    return a.types == b.types && a.entries == b.entries && a.records == b.records;
}

// Two copies of one source: equal in everything a reader of the copy sees (header, types, entries
// with their fourth word, and the records' fields). Used by the verify mode, a fresh copy against the
// snapshot. Returns 0 when equal, else the first part that differs.
enum Diff { kEqual = 0, kHeader, kTypeCount, kTypes, kEntryCount, kEntries, kRecordCount, kRecords };

inline Diff Compare(const uint8_t* a, const uint8_t* b, const Layout& l) {
    if (At<uint64_t>(a, l.name) != At<uint64_t>(b, l.name) || At<uint32_t>(a, l.level) != At<uint32_t>(b, l.level) ||
        At<uint32_t>(a, l.mask) != At<uint32_t>(b, l.mask) || At<uint8_t>(a, l.flag) != At<uint8_t>(b, l.flag))
        return kHeader;
    const int t = At<int32_t>(a, l.typeCount);
    if (t != At<int32_t>(b, l.typeCount) || t < 0 || t > kMaxCount)
        return kTypeCount;
    if (t && memcmp(At<const uint8_t*>(a, l.types), At<const uint8_t*>(b, l.types), static_cast<size_t>(t) * 4))
        return kTypes;
    const int n = At<int32_t>(a, l.entryCount);
    if (n != At<int32_t>(b, l.entryCount) || n < 0 || n > kMaxCount)
        return kEntryCount;
    if (n && memcmp(At<const uint8_t*>(a, l.entries), At<const uint8_t*>(b, l.entries), static_cast<size_t>(n) * 16))
        return kEntries;
    const int m = At<int32_t>(a, l.recordCount);
    if (m != At<int32_t>(b, l.recordCount) || m < 0 || m > kMaxCount)
        return kRecordCount;
    const auto *ra = At<const uint8_t*>(a, l.records), *rb = At<const uint8_t*>(b, l.records);
    for (int i = 0; i < m; ++i)
        if (!SameRecord(RecordAt(ra + static_cast<size_t>(i) * l.recordSize),
                        RecordAt(rb + static_cast<size_t>(i) * l.recordSize)))
            return kRecords;
    return kEqual;
}

inline const char* DiffName(Diff d) {
    static const char* names[] = {"equal",   "header",       "type count", "types",
                                  "entry count", "entries", "record count", "records"};
    return names[d];
}

// The per-thread cache: direct-mapped on the source's address.
constexpr unsigned kSlotBits = 8;
constexpr unsigned kSlots = 1u << kSlotBits;

inline unsigned SlotOf(const void* src) {
    return static_cast<unsigned>((reinterpret_cast<uintptr_t>(src) >> 4) * 0x9E3779B97F4A7C15ull >> (64 - kSlotBits));
}
} // namespace modclone
