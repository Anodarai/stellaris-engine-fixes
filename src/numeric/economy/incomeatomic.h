// Native atomic table boundaries. The pass registry is populated only after the
// engine has resized every table and before its graph dispatch starts workers.
#pragma once
#include <map>
#include "incomeaccumulator.h"
#include "../numericpatch.h"
#include "atomiclifetime_patterns.h"
#include "atomicread_patterns.h"
namespace incomeatomic {
template <class T> T Read(const uint8_t* p, size_t offset) {
    return *reinterpret_cast<const T*>(p + offset);
}
struct Locations {
    uint8_t* roots[2]{};
    uint8_t* getters[2]{};
    uint8_t* tables[2]{};
    uint8_t* dispatch[2]{};
    uint8_t** jobs[2]{};
    uint8_t* graph = nullptr;
    uint8_t* add = nullptr;
    uint8_t* drain = nullptr;
    uint8_t* categorizedDrain = nullptr;
    uint8_t* store = nullptr;
    uint8_t** resources = nullptr;
    uint8_t** nullResource = nullptr;
    uint8_t* readResource = nullptr;
    uint8_t** categoryManager = nullptr;
    uint8_t** nullCategory = nullptr;
    size_t resourceIndex = 0x18, resourceList = 8, resourceCount = 0x14;
    size_t categoryList = 0x50, categoryCount = 0x5c;
    size_t categoryChildren = 0x80, categoryChildCount = 0x8c, categoryVisibility = 0x134;
    size_t unavailable = 0;
    bool borealis = false;
    bool countryReset = false;
};
inline void TableRanges(uint8_t* table, std::vector<incomeaccumulator::Range>& ranges) {
    int count = Read<int>(table, 0x14);
    if (count < 0)
        throw std::runtime_error("invalid atomic resource count");
    if (count)
        ranges.push_back({Read<int64_t*>(table, 8), size_t(count)});
}
inline std::vector<incomeaccumulator::Range> Ranges(const Locations& l) {
    std::vector<incomeaccumulator::Range> ranges;
    for (auto array : l.tables) {
        int count = Read<int>(array, 0x14);
        if (count < 0)
            throw std::runtime_error("invalid economic country count");
        auto data = Read<uint8_t*>(array, 8);
        for (int i = 0; i < count; ++i) {
            auto country = data + size_t(i) * 0x30;
            TableRanges(country, ranges);
            int categories = Read<int>(country, 0x2c);
            if (categories < 0)
                throw std::runtime_error("invalid economic category count");
            auto category = Read<uint8_t*>(country, 0x20);
            for (int j = 0; j < categories; ++j)
                TableRanges(category + size_t(j) * 0x18, ranges);
        }
    }
    return ranges;
}
struct DrainEntry {
    int64_t* source;
    int64_t* destination;
};
inline void PlanDrain(const Locations& l, uint8_t* source, uint8_t* destination, std::vector<DrainEntry>& plan) {
    int count = Read<int>(source, 0x14);
    if (count < 0)
        throw std::runtime_error("invalid atomic drain count");
    auto input = Read<int64_t*>(source, 8);
    auto array = Read<uint8_t*>(destination, 0);
    auto output = Read<int64_t*>(array, 0);
    int outputCount = Read<int>(array, 12);
    auto manager = *l.resources;
    auto resourceData = Read<uint8_t**>(manager, l.resourceList);
    int resourceCount = Read<int>(manager, l.resourceCount);
    for (int i = 0; i < count; ++i) {
        auto resource = i < resourceCount ? resourceData[i] : *l.nullResource;
        if (l.unavailable && Read<uint8_t>(resource, l.unavailable))
            resource = *l.nullResource;
        int index = Read<int>(resource, l.resourceIndex);
        if (index < 0 || index >= outputCount)
            throw std::runtime_error("invalid atomic drain resource index");
        plan.push_back({input + i, output + index});
    }
}
inline std::vector<DrainEntry> Plan(const Locations& l, uint8_t* source, uint8_t* destination, bool categorized) {
    std::vector<DrainEntry> result;
    if (categorized) {
        int count = Read<int>(source, 0x2c);
        if (count < 0)
            throw std::runtime_error("invalid atomic category drain count");
        auto input = Read<uint8_t*>(source, 0x20);
        auto output = Read<uint8_t*>(destination, 0x28);
        for (int i = 0; i < count; ++i)
            PlanDrain(l, input + size_t(i) * 0x18, output + size_t(i) * 0x20, result);
    }
    PlanDrain(l, source, destination, result);
    return result;
}
inline void Drain(incomeaccumulator::Pass& pass, const std::vector<DrainEntry>& plan, bool& writing) {
    // Allocate and validate all destinations before resetting any source. In the
    // native ownership model source atomic arrays and destination ordinary arrays
    // are disjoint; reject an invalid alias before crossing the mutation boundary.
    std::map<int64_t*, numeric::Sum> totals;
    for (const auto& item : plan)
        totals.try_emplace(item.destination);
    for (const auto& item : plan)
        if (totals.find(item.source) != totals.end())
            throw std::runtime_error("aliased atomic drain buffers");
    for (auto& item : totals)
        item.second.Add(*item.first);
    writing = true;
    for (const auto& item : plan) {
        numeric::Sum value;
        if (!pass.Take(item.source, value))
            value.Add(InterlockedExchange64(reinterpret_cast<volatile LONG64*>(item.source), 0));
        totals.find(item.destination)->second.Merge(value);
    }
    for (const auto& item : totals)
        *item.first = item.second.Clamp();
}
inline numeric::Sum ReadValue(incomeaccumulator::Pass& pass, uint8_t* table, int index) {
    int count = Read<int>(table, 0x14);
    if (index < 0 || index >= count)
        throw std::runtime_error("invalid atomic resource read index");
    auto address = Read<int64_t*>(table, 8) + index;
    numeric::Sum value;
    if (!pass.Read(address, value))
        value.Add(InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(address), 0, 0));
    return value;
}
inline numeric::Sum ReadResource(const Locations& l, incomeaccumulator::Pass& pass, uint8_t* table, uint8_t* resource) {
    int index = Read<int>(resource, l.resourceIndex);
    auto value = ReadValue(pass, table, index);
    int count = Read<int>(table, 0x2c);
    if (count < 0)
        throw std::runtime_error("invalid atomic category read count");
    auto data = Read<uint8_t*>(table, 0x20);
    for (int i = 0; i < count; ++i)
        value.Merge(ReadValue(pass, data + size_t(i) * 0x18, index));
    return value;
}
inline numeric::Sum Category(const Locations& l, incomeaccumulator::Pass& pass, uint8_t* table, int index, uint8_t* category,
                             size_t depth = 0) {
    int count = Read<int>(table, 0x2c), id = Read<int>(category, 8);
    if (count < 0 || id < 0 || id >= count || depth > size_t(count))
        throw std::runtime_error("invalid economic category tree");
    auto value = ReadValue(pass, Read<uint8_t*>(table, 0x20) + size_t(id) * 0x18, index);
    int children = Read<int>(category, l.categoryChildCount);
    if (children < 0)
        throw std::runtime_error("invalid category child count");
    auto data = Read<uint8_t**>(category, l.categoryChildren);
    for (int i = 0; i < children; ++i)
        value.Merge(Category(l, pass, table, index, data[i], depth + 1));
    return value;
}
inline numeric::Sum VisibleCategory(const Locations& l, incomeaccumulator::Pass& pass, uint8_t* table, int index, uint8_t* category,
                                    int ordinal, uint8_t level) {
    int count = Read<int>(table, 0x2c);
    if (ordinal < 0 || ordinal >= count)
        throw std::runtime_error("invalid visible category index");
    auto value = ReadValue(pass, Read<uint8_t*>(table, 0x20) + size_t(ordinal) * 0x18, index);
    int children = Read<int>(category, l.categoryChildCount);
    if (children < 0)
        throw std::runtime_error("invalid visible category children");
    auto data = Read<uint8_t**>(category, l.categoryChildren);
    for (int i = 0; i < children; ++i)
        if (Read<uint8_t>(data[i], l.categoryVisibility) > level)
            value.Merge(Category(l, pass, table, index, data[i]));
    return value;
}
inline numeric::Sum FormattedResource(const Locations& l, incomeaccumulator::Pass& pass, uint8_t* table,
                                      uint8_t* resource, uint8_t* tooltip) {
    int index = Read<int>(resource, l.resourceIndex);
    auto total = ReadValue(pass, table, index);
    int count = Read<int>(table, 0x2c);
    if (count < 0)
        throw std::runtime_error("invalid formatted category count");
    auto manager = *l.categoryManager;
    auto categories = Read<uint8_t**>(manager, l.categoryList);
    int available = Read<int>(manager, l.categoryCount);
    uint8_t level = Read<uint8_t>(tooltip, 0x21);
    for (int i = 0; i < count; ++i) {
        auto category = i < available ? categories[i] : *l.nullCategory;
        if (l.unavailable && Read<uint8_t>(category, l.unavailable))
            category = *l.nullCategory;
        if (Read<uint8_t>(category, l.categoryVisibility) <= level)
            total.Merge(VisibleCategory(l, pass, table, index, category, i, level));
    }
    return total;
}
inline uint8_t* Relative(uint8_t* p, size_t offset) {
    return locate::RelTarget(p + offset, p + offset + 4);
}
inline bool Locate(const locate::Image& image, Locations& l, std::string& error) {
    using namespace numericpatterns;
    auto legacy = locate::FindInCode(image, kIncomePassTables, 2);
    auto borealis = locate::FindInCode(image, kIncomePassTables460, 2);
    auto reset = locate::FindInCode(image, kIncomePassTables461, 2);
    const size_t matches = legacy.size() + borealis.size() + reset.size();
    if (matches != 1) {
        error = matches ? "income table pass: ambiguous" : "income table pass: not found";
        return false;
    }
    l.countryReset = !reset.empty();
    const bool is460 = legacy.empty();
    l.borealis = is460;
    l.roots[0] = l.countryReset ? reset.front() : is460 ? borealis.front() : legacy.front();
    l.roots[1] = l.countryReset
                     ? locate::FindOneOf(image, "income budget pass", kIncomePassBudget461, kIncomePassBudget462, error)
                     : locate::FindOne(image, "income budget pass", is460 ? kIncomePassBudget460 : kIncomePassBudget, error);
    // 4.6.2's budget pass saves one more register (its operands sit 6 bytes later) and runs a serial
    // country pass after the parallel one.
    const size_t b =
        l.roots[1] && l.countryReset && !locate::MatchAt(l.roots[1], locate::Parse(kIncomePassBudget461)) ? 6 : 0;
    l.graph = locate::FindOne(image, "joined economic graph", kIncomeExecuteGraph, error);
    l.add = locate::FindOne(image, "atomic resource table add", kAtomicAddTable, error);
    l.drain = locate::FindOne(image, "atomic resource table drain", is460 ? kAtomicDrain460 : kAtomicDrain, error);
    l.categorizedDrain =
        locate::FindOne(image, "atomic categorized drain", is460 ? kAtomicCategorizedDrain460 : kAtomicCategorizedDrain, error);
    l.store = locate::FindOne(image, "atomic resource store", is460 ? kAtomicStore460 : kAtomicStore, error);
    l.readResource = locate::FindOne(image, "atomic resource read", is460 ? kAtomicReadResource460 : kAtomicReadResource, error);
    if (!l.roots[0] || !l.roots[1] || !l.graph || !l.add || !l.drain || !l.categorizedDrain || !l.store ||
        !l.readResource)
        return false;
    l.categoryManager = reinterpret_cast<uint8_t**>(Relative(l.readResource, 0x353));
    l.nullCategory = reinterpret_cast<uint8_t**>(Relative(l.readResource, is460 ? 0x371 : 0x369));
    if (is460) {
        auto sizeTables = locate::FindOne(image, "economic table sizing", kIncomeTablesSize460, error);
        l.tables[0] = Relative(l.roots[0], 0x37);
        l.tables[1] = Relative(l.roots[0], 0x43);
        if (!sizeTables || l.tables[0] == l.tables[1] ||
            Relative(l.roots[1], b + 0x3e) != l.tables[0] || Relative(l.roots[1], b + 0x4a) != l.tables[1] ||
            Relative(l.roots[0], 0x3c) != sizeTables || Relative(l.roots[0], 0x48) != sizeTables ||
            Relative(l.roots[1], b + 0x43) != sizeTables || Relative(l.roots[1], b + 0x4f) != sizeTables) {
            error = "economic table sizing calls or arrays disagree";
            return false;
        }
        if (l.countryReset) {
            auto* resetTables = Relative(l.roots[0], 0x60);
            if (locate::FunctionStart(image, resetTables) != resetTables ||
                Relative(l.roots[1], b + 0x67) != resetTables ||
                Relative(l.roots[0], 0x56) != l.tables[0] || Relative(l.roots[0], 0x4f) != l.tables[1] ||
                Relative(l.roots[1], b + 0x5d) != l.tables[0] || Relative(l.roots[1], b + 0x56) != l.tables[1]) {
                error = "economic country reset calls or arrays disagree";
                return false;
            }
        }
        l.resourceList = l.drain[0x35];
        l.resourceCount = l.drain[0x2f];
        l.unavailable = l.drain[0x3c];
        l.resourceIndex = l.drain[0x60];
        l.categoryList = l.readResource[0x35f];
        l.categoryCount = l.readResource[0x359];
        l.categoryVisibility = locate::Disp32(l.readResource + 0x37f);
        l.categoryChildren = locate::Disp32(l.readResource + 0x3c3);
        l.categoryChildCount = locate::Disp32(l.readResource + 0x39e);
        if (Relative(l.categorizedDrain, 0xdc) != l.drain || l.readResource[0x391] != l.resourceIndex ||
            l.readResource[0x36a] != l.unavailable) {
            error = "economic drain and resource reader layouts disagree";
            return false;
        }
    } else {
        l.getters[0] = Relative(l.roots[0], 0x35);
        l.getters[1] = Relative(l.roots[0], 0x45);
        for (int i = 0; i < 2; ++i) {
            if (!locate::MatchAt(l.getters[i], locate::Parse(kIncomeTablesGetter))) {
                error = "economic table getter cross-check failed";
                return false;
            }
            l.tables[i] = Relative(l.getters[i], 0x23);
            if (Relative(l.getters[i], 0x2f) != l.tables[i]) {
                error = "economic array getter globals disagree";
                return false;
            }
        }
        if (Relative(l.roots[1], 0x3b) != l.getters[0] || Relative(l.roots[1], 0x47) != l.getters[1]) {
            error = "economic pass getter cross-check failed";
            return false;
        }
    }
    l.dispatch[0] = l.roots[0] + (l.countryReset ? 0xed : is460 ? 0xcd : 0xde);
    l.dispatch[1] = l.roots[1] + (b ? 0xfb : l.countryReset ? 0xec : is460 ? 0xdb : 0xdc);
    for (int i = 0; i < 2; ++i) {
        if (Relative(l.dispatch[i], 8) != l.graph) {
            error = "economic pass graph cross-check failed";
            return false;
        }
        l.jobs[i] = reinterpret_cast<uint8_t**>(Relative(l.dispatch[i], 3));
    }
    l.resources = reinterpret_cast<uint8_t**>(Relative(l.drain, is460 ? 0x28 : 0x23));
    l.nullResource = reinterpret_cast<uint8_t**>(Relative(l.drain, is460 ? 0x43 : 0x3a));
    if (Relative(l.categorizedDrain, 0x63) != reinterpret_cast<uint8_t*>(l.resources) ||
        Relative(l.categorizedDrain, is460 ? 0x7e : 0x7a) != reinterpret_cast<uint8_t*>(l.nullResource)) {
        error = "economic drain resource globals disagree";
        return false;
    }
    return true;
}
} // namespace incomeatomic
