#include <cassert>
#include <cstdio>
#include <thread>
#include "../src/numeric/fleets/componentmath.h"
#include "../src/numeric/fleets/shipformula.h"

namespace {
using numeric::Integer;
unsigned checks, failures;
void Record(bool match) {
    ++checks;
    if (!match)
        ++failures;
}
void Verify(numeric::FastPath& path) {
    checks = failures = 0;
    path.enabled = true;
    path.verify = Record;
}

void TestTable() {
    struct Key { uint64_t value; };
    shipreuse::Table<Key> table{};
    Key a{1}, b{2};
    while (&table.Find(a) != &table.Find(b))
        ++b.value;
    int calls = 0;
    auto eval = [&](Key k) {
        ++calls;
        return int64_t(k.value);
    };
    numeric::FastPath path;
    auto run = [&](Key k) { return shipreuse::Formula(path, k, eval); };
    assert(run(a) == 1 && run(a) == 1 && calls == 1);
    assert(run(b) == int64_t(b.value) && run(a) == 1 && calls == 3);
    path.enabled = false;
    assert(run(a) == 1 && calls == 4);
    Verify(path);
    assert(run(a) == 1 && checks == 1 && !failures && calls == 5);

    auto changed = [&](Key k) {
        return eval(k) + int64_t(2);
    };
    // Same callable type, different return after insertion.
    int64_t delta = 0;
    auto mutableValue = [&](Key k) { return changed(k) + delta; };
    assert(shipreuse::Formula(path, a, mutableValue) == 3);
    delta = 1;
    assert(shipreuse::Formula(path, a, mutableValue) == 4);
    assert(failures == 1 && !path.Active());
    assert(shipreuse::Formula(path, a, mutableValue) == 4 && failures == 1);
}

void TestPower() {
    Verify(shipreuse::power);
    int64_t values[6]{2, 1, 2, 3, 4, 5}, defs[6]{};
    shipformula::Locations locations;
    for (int i = 0; i < 6; ++i)
        locations.defines[i] = &defs[i];
    numericpatch::Context c{};
    int64_t out;
    c.rcx = reinterpret_cast<uintptr_t>(&out);
    c.rdx = reinterpret_cast<uintptr_t>(values);
    auto run = [&] {
        assert(shipformula::Hook(c, &locations) && c.rax == c.rcx);
    };
    run();
    run();
    assert(out == 512 && checks == 1);
    for (auto& value : values) {
        ++value;
        run();
    }
    for (auto& value : defs) {
        ++value;
        run();
    }
    c.r8 = 1;
    run();
    assert(checks == 1); // every changed word missed
    c.rcx = c.rdx;
    run();
    assert(checks == 2 && !failures && values[0] == out);
}

template <class T> void Put(uint8_t* p, size_t offset, T value) {
    std::memcpy(p + offset, &value, sizeof(value));
}
void TestComponent() {
    Verify(shipreuse::component);
    uint8_t bytes[0x1400]{}, copy[sizeof bytes];
    int64_t defs[10]{};
    componentmath::Locations l;
    for (int i = 0; i < 10; ++i)
        l.defines[i] = &defs[i];
    Put(bytes, 0x1218, int64_t(3));
    Put(bytes, 0x11e0, int64_t(1000000));
    Put(bytes, 0x11f8, int64_t(100000));
    std::memcpy(copy, bytes, sizeof bytes);
    auto damage = [&](bool strike, bool weighted) {
        return componentmath::Damage(l, bytes, strike, weighted);
    };
    assert(damage(false, false) == Integer(3));
    assert(componentmath::Damage(l, copy, false, false) == Integer(3) && checks == 1);
    Put(bytes, 0x1220, int64_t(4));
    assert(damage(false, false) == Integer(5));
    damage(false, true);
    for (auto& value : defs) {
        ++value;
        damage(false, true);
    }
    bytes[0x1330] = 2;
    damage(false, true);
    damage(true, true);
    damage(true, false);
    assert(checks == 1 && !failures);
    Put(bytes, 0x1250, INT64_MAX);
    Put(bytes, 0x11c8, int32_t(2));
    Put(bytes, 0x11e8, int64_t(100000));
    const auto wide = Integer(INT64_MAX) * Integer(2);
    assert(damage(true, false) == wide && damage(true, false) == wide && checks == 1);
}

void TestHull() {
    Verify(shipreuse::hull);
    shipreuse::HullTable table{};
    shipreuse::FleetKey key{1, 2, 3, 4};
    int calls = 0;
    int64_t a, b, current = 4, maximum = 9;
    bool valid = true;
    auto run = [&] {
        return shipreuse::Hull(key, a, b, [&](int64_t& x, int64_t& y) {
            ++calls;
            x = current;
            y = maximum;
            return valid;
        });
    };
    assert(run() && run() && calls == 2 && !checks);
    shipreuse::planning = &table;
    assert(run() && run() && checks == 1 && !failures);
    shipreuse::hull.verify = nullptr;
    a = b = 0;
    assert(run() && a == 4 && b == 9 && calls == 4);
    key.id += 0x1000000;
    assert(run() && calls == 5);
    ++key.fleet;
    assert(run() && calls == 6);
    ++key.ships;
    assert(run() && calls == 7);
    ++key.count;
    valid = false;
    assert(!run() && !run() && calls == 9);
    valid = true;
    assert(run() && calls == 10);
    std::thread worker([] { assert(!shipreuse::planning); });
    worker.join();
    Verify(shipreuse::hull);
    maximum = 10;
    assert(run() && b == 10 && failures == 1 && !shipreuse::hull.Active());
    current = 7;
    assert(run() && a == 7 && failures == 1);
    shipreuse::planning = nullptr;
    assert(shipreuse::component.Active() && shipreuse::power.Active());
}

void TestNeutral() {
    Verify(shipreuse::neutral);
    const auto wide = Integer(INT64_MIN) * Integer(3);
    assert(shipreuse::Scale(wide, Integer(100000)) == wide);
    assert(shipreuse::Scale(wide, Integer()).Zero());
    assert(shipreuse::Scale(Integer(), Integer(13)).Zero());
    assert(shipreuse::Scale(Integer(-3), Integer(50000)) == Integer(-1));
    assert(checks == 3 && !failures);
    shipreuse::neutral.enabled = false;
    assert(shipreuse::Scale(wide, Integer(100000)) == wide && checks == 3);
}
} // namespace

int main() {
    TestTable();
    TestPower();
    TestComponent();
    TestHull();
    TestNeutral();
    puts("ship reuse: collision, verification, wide results, scope, aliasing and fallback passed");
}
