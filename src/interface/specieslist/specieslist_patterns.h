// The species view's list: where the game keeps it (CTopBarSpeciesViewImp, CSpeciesItem and
// CSmoothListbox; names from the GOG 4.5.2 PDB). Every pattern has one match in every Windows build
// 4.5.2-4.6.2, Steam and GOG. See re/species_list.md.
#pragma once

#include <string>

#include "../../core/locate.h"

namespace specieslist {

// CTopBarSpeciesViewImp::Update: cmp [rcx+mode],1 (+10); ... the clock test
constexpr char kUpdate[] =
    "48 89 5C 24 08 57 48 83 EC 20 83 B9 ?? ?? 00 00 01 48 8B D9 74 3A 48 8B 05 ?? ?? ?? ?? 48 8B 88 ?? ?? 00 00 "
    "48 8B 01 FF 50 28 F2 0F 59 05";
constexpr size_t kUpdateStolen = 17; // through the cmp, whose flags the jump keeps
// ... mov edx,[rbx+expand]; mov rcx,rbx; call UpdateSpeciesList; cmp [rbx+mode],1
constexpr char kUpdateCall[] = "8B 93 ?? ?? 00 00 48 8B CB E8 ?? ?? ?? ?? 83 BB ?? ?? 00 00 01";

// OnHide: mov rbx,[rcx+list]; ...; call SetScrollbarValue(list, 0) (+20); mov [rbx+sluggish],0
constexpr char kHide[] = "48 8B 99 ?? ?? 00 00 48 8B F9 48 85 DB 74 15 0F 57 C9 48 8B CB E8 ?? ?? ?? ?? "
                         "C7 83 ?? ?? 00 00 00 00 00 00";
// SetScrollbarValue: mov rax,[rcx+scrollbar]; ...; lea rbx,[rax+value]; its slot 7 sets it
constexpr char kScrollbar[] = "48 83 EC 28 48 8B 81 ?? ?? 00 00 48 85 C0 74 ?? 0F 2F 0D";
constexpr char kScrollbarValue[] = "48 8D 98 ?? ?? 00 00 48 8B 03";

// UpdateSpeciesList(imp, species to expand)
constexpr char kList[] = "89 54 24 10 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 81 EC ?? ?? 00 00 "
                         "48 8D 6C 24 30 0F 29 B5 ?? ?? 00 00 8B DA 4C 8B E9 48 8B 0D";
constexpr size_t kListStolen = 15;
// ... lea rdx,groups; mov rcx,r13; call SortSpeciesGroups (+10)
constexpr char kSort[] = "48 8D 95 ?? ?? 00 00 49 8B CD E8 ?? ?? ?? ?? 48 8D 3D ?? ?? ?? ?? 48 89 7D 60 45 33 FF";
// ... the row lookup: mov rax,[r13+items]; mov r14,[rax+r15*8]; cmp [r14+header],0; ...; mov r8,[species database]
constexpr char kItem[] = "49 8B 85 ?? ?? 00 00 4E 8B 34 F8 41 80 BE ?? ?? 00 00 00 0F 84 ?? ?? ?? ?? "
                         "4C 8B 05 ?? ?? ?? ?? 4D 85 C0";
constexpr char kItemSpecies[] = "45 8B 8E ?? ?? 00 00 41 8B C1 25 FF FF FF 00"; // mov r9d,[r14+species]
constexpr char kSpeciesId[] = "48 85 F6 74 ?? 44 39 4E ??";                      // cmp [rsi+id],r9d
// ... mov rcx,rdx; call GetBaseSpecies; mov edi,[rax+id]; mov rcx,rsi; call GetBaseSpecies
constexpr char kBase[] = "48 8B CA E8 ?? ?? ?? ?? 8B 78 ?? 48 8B CE E8 ?? ?? ?? ??";
// ... mov [r14+mode],1; cmp [r14+mode],1
constexpr char kExpand[] = "41 C7 86 ?? ?? 00 00 01 00 00 00 41 83 BE ?? ?? 00 00 01 0F 85";
// ... mov r8,[r13+selected]; test r8,r8; je; mov edx,r15d; movsxd rax,[r13+count]
constexpr char kSelected[] = "4D 8B 45 ?? 4D 85 C0 74 ?? 41 8B D7 49 63 85 ?? ?? 00 00";
// ... mov rcx,[r13+listbox]; mov r8d,[r13+count]; mov rdx,[r13+rows]; call ReflectContents (+21)
constexpr char kReflect[] = "49 8B 8D ?? ?? 00 00 45 8B 85 ?? ?? 00 00 49 8B 95 ?? ?? 00 00 E8 ?? ?? ?? ?? "
                            "49 8B 8D ?? ?? 00 00 48 8B 01 B2 01 FF 50 68";
// CSmoothListbox::UpdateGraphics, a virtual of the list: mov dl,1; jmp UpdateGraphicsInternal
constexpr size_t kListUpdateGraphics = 0x100;
constexpr char kUpdateGraphics[] = "B2 01 E9";
// ... mov rcx,[r13+list]; call ScrollToItem (+7)
constexpr char kScroll[] = "49 8B 8D ?? ?? 00 00 E8 ?? ?? ?? ?? 49 8B 8D ?? ?? 00 00 48 8B 81";

// CSpeciesItem::UpdateItem(item, data, header)
constexpr char kUpdateItem[] = "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 54 41 55 41 56 41 57 48 8D 6C 24 C9 "
                               "48 81 EC C0 00 00 00 4D 8B F0 48 8B F1 45 33 E4 44 89 65 67 0F 10 02 0F 11 81";
constexpr size_t kUpdateItemStolen = 15;

// CSpeciesItem::PerFrameUpdate(row, seconds), a virtual of the row's CSmoothListboxItem part (+0x48 in
// CSpeciesItem): call the base's (+17); then, by its position and size and the list's height, show
// or hide the row's window (row+28h; shown: window+41h) and light its button.
constexpr char kRowFrame[] =
    "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B F1 E8 ?? ?? ?? ?? 48 8B 06 48 8D 54 24 30 48 8B CE "
    "FF 90 90 00 00 00 48 8D 54 24 30 48 8B CE 8B 58 04 48 8B 06 FF 50 28 48 8B 4E 40 48 8B 91 D8 02 00 00 8B 48 04 "
    "03 CB 78 1A 48 C1 EA 20 3B DA 7F 12 48 8B 4E 28 80 79 41 00 75 18 48 8B 01 FF 50 40 EB 10 48 8B 4E 28 "
    "80 79 41 00 74 06 48 8B 01 FF 50 48 48 8B 4E 58";
constexpr size_t kRowFrameSlot = 0x30, kRowScissorSlot = 0xc8; // in that part's vftable
constexpr size_t kRowPosition = 0x90, kRowGetSize = 0x28;      // virtuals the pattern calls
constexpr size_t kRowWindow = 0x28, kRowList = 0x40, kWindowShown = 0x41, kListHeight = 0x2dc;
// CSmoothListboxItem::SetScissorRectangle: mov rcx,[rcx+28h]; jmp to the window's
constexpr char kRowScissor[] = "48 8B 49 28 48 8B 01 48 FF A0";
// COverlappingElementsBox::Update (a row's traits): call Reattach (+24); cmp [rdi+1C0h],r14
constexpr char kOverlap[] = "48 89 5C 24 10 48 89 6C 24 18 48 89 7C 24 20 41 56 48 83 EC 20 48 8B F9 E8 ?? ?? ?? ?? "
                            "45 33 F6 4C 39 B7 C0 01 00 00 74 5E 48 8D 8F 08 01 00 00 48 8B 01 FF 50 58";
constexpr size_t kOverlapStolen = 15;
constexpr char kOverlapOrigo[] = "48 8B 97 ?? ?? 00 00 48 83 C1 48"; // in Reattach: mov rdx,[rdi+origo]
// CGraphicalObject::CheckIsParentsRendered(object)
constexpr char kRendered[] = "48 89 5C 24 08 57 48 83 EC 20 48 8B 99 ?? ?? 00 00 33 FF 48 85 DB 74 ?? 83 FF 64 7D ?? "
                             "48 8B 03 48 8B CB FF 90 ?? ?? 00 00 84 C0 74 ?? 48 8B 9B";

// The search box. CEditBoxType::Instantiate(type, graphics, gui, workspace, window size)
constexpr char kInstantiate[] = "4C 89 4C 24 20 4C 89 44 24 18 48 89 54 24 10 48 89 4C 24 08 53 55 56 57 41 54 41 55 "
                                "41 56 41 57 48 81 EC D8 01 00 00 48 8B D9 B9 50 03 00 00 E8";
// CTextBuffer::SetString(buffer, const char*)
constexpr char kSetString[] = "48 89 5C 24 08 57 48 83 EC 40 48 8B D9 33 FF 48 89 7C 24 20 66 0F 6F 05 ?? ?? ?? ?? "
                              "F3 0F 7F 44 24 30 89 7C 24 20 48 85 D2 75 0B 48";
// CEditBox::UpdateEditSprite(box)
constexpr char kUpdateSprite[] = "48 89 5C 24 10 48 89 74 24 18 55 57 41 54 41 56 41 57 48 8D 6C 24 C9 48 81 EC E0 00 "
                                 "00 00 48 8B F1 48 83 B9 10 02 00 00 00 0F 84";

constexpr size_t kListener = 8;    // the list's CSpeciesListItemParent base; its slot 1 selects a row
constexpr size_t kSpeciesName = 0x48, kSpeciesNamePlural = 0xA0; // CPersistentName
constexpr size_t kGroupSize = 0x18, kRowSize = 0x20; // the groups' array and theirs (species id first)
constexpr size_t kArrayData = 8, kArrayCount = 0x14;

struct Locations {
    uint8_t* update = nullptr;
    uint8_t* updateCall = nullptr; // Update's call of UpdateSpeciesList
    uint8_t* list = nullptr;
    uint8_t* sortCall = nullptr;
    uint8_t* reflectCall = nullptr;
    uint8_t* updateItem = nullptr;
    uint8_t* hideCall = nullptr;
    uint8_t* setScroll = nullptr;
    uint8_t* scrollToItem = nullptr;
    uint8_t* baseSpecies = nullptr;
    uint8_t** speciesDb = nullptr;
    uint8_t *rowFrame = nullptr, *rowFrameBase = nullptr, *rowScissor = nullptr;
    uintptr_t *rowFrameSlot = nullptr, *rowScissorSlot = nullptr;
    uint8_t *overlap = nullptr, *rendered = nullptr;
    uint32_t overlapOrigo = 0;
    uint8_t *instantiate = nullptr, *setString = nullptr, *updateSprite = nullptr;
    // CTopBarSpeciesViewImp
    uint32_t mode = 0, items = 0, itemCount = 0, selected = 0, listbox = 0;
    // CSpeciesItem and CSpecies
    uint32_t header = 0, variants = 0, open = 0, species = 0, speciesId = 0;
    // CSmoothListbox
    uint32_t sluggish = 0, scrollbar = 0, scrollValue = 0;
};

inline bool Locate(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    l = {};
    const auto u32 = [](const uint8_t* p) { return static_cast<uint32_t>(Disp32(p)); };
    const auto one = [&](const char* what, const char* pattern) { return FindOne(img, what, pattern, error); };
    uint8_t *hide, *sort, *item, *expand, *scroll, *reflect;
    if (!(l.update = one("the species list's Update", kUpdate)) ||
        !(l.list = one("the species list's refresh", kList)) || !(hide = one("the species list's OnHide", kHide)) ||
        !(sort = one("the species list's sort call", kSort)) || !(item = one("the species list's rows", kItem)) ||
        !(expand = one("the species list's expansion", kExpand)) ||
        !(scroll = one("the species list's ScrollToItem call", kScroll)) ||
        !(reflect = one("the species list's ReflectContents call", kReflect)) ||
        !(l.updateItem = one("CSpeciesItem::UpdateItem", kUpdateItem)) ||
        !(l.rowFrame = one("CSpeciesItem::PerFrameUpdate", kRowFrame)) ||
        !(l.overlap = one("COverlappingElementsBox::Update", kOverlap)) ||
        !(l.rendered = one("CGraphicalObject::CheckIsParentsRendered", kRendered)) ||
        !(l.instantiate = one("CEditBoxType::Instantiate", kInstantiate)) ||
        !(l.setString = one("CTextBuffer::SetString", kSetString)) ||
        !(l.updateSprite = one("CEditBox::UpdateEditSprite", kUpdateSprite)))
        return false;
    uint8_t* call = FindWithin(l.update, 0x90, "Update's refresh call", kUpdateCall, error);
    uint8_t* species = call ? FindWithin(item, 0x60, "the row's species", kItemSpecies, error) : nullptr;
    uint8_t* id = species ? FindWithin(item, 0x90, "the species' id", kSpeciesId, error) : nullptr;
    uint8_t* base = id ? FindWithin(item, 0xD0, "the rows' GetBaseSpecies", kBase, error) : nullptr;
    uint8_t* selected = base ? FindWithin(expand, 0x300, "the selected row", kSelected, error) : nullptr;
    if (!selected)
        return false;
    // One function: the refresh, from its start.
    for (uint8_t* p : {sort, item, expand, scroll, selected, reflect}) {
        if (p < l.list || p > l.list + 0x1400) {
            error = "the species list's refresh is not one function";
            return false;
        }
    }
    l.mode = u32(l.update + 12);
    l.updateCall = call + 9;
    l.sortCall = sort + 10;
    l.reflectCall = reflect + 21;
    l.items = u32(item + 3);
    l.itemCount = u32(selected + 15);
    l.header = u32(item + 14);
    l.speciesDb = reinterpret_cast<uint8_t**>(RelTarget(item + 28, item + 32));
    l.species = u32(species + 3);
    l.speciesId = id[8];
    l.baseSpecies = RelTarget(base + 4, base + 8);
    l.open = u32(expand + 3);
    l.variants = l.open - 4;
    l.selected = selected[3];
    l.listbox = u32(scroll + 3);
    l.scrollToItem = RelTarget(scroll + 8, scroll + 12);
    l.hideCall = hide + 21;
    l.setScroll = RelTarget(hide + 22, hide + 26);
    l.sluggish = u32(hide + 28);
    if (!MatchAt(l.setScroll, Parse(kScrollbar))) {
        error = "CSmoothListbox::SetScrollbarValue: unexpected code";
        return false;
    }
    uint8_t* value = FindWithin(l.setScroll, 0x40, "the scrollbar's value", kScrollbarValue, error);
    if (!value)
        return false;
    size_t uses = 0;
    l.rowFrameSlot = FindPointer(img, l.rowFrame, &uses);
    uint8_t* origo = FindWithin(RelTarget(l.overlap + 25, l.overlap + 29), 0x90, "the traits box's object", kOverlapOrigo, error);
    if (!origo)
        return false;
    if (uses != 1) {
        error = "CSpeciesItem::PerFrameUpdate: " + std::to_string(uses) + " vftables";
        return false;
    }
    l.overlapOrigo = u32(origo + 3);
    l.rowFrameBase = RelTarget(l.rowFrame + 19, l.rowFrame + 23);
    l.rowScissorSlot = l.rowFrameSlot + (kRowScissorSlot - kRowFrameSlot) / 8;
    l.rowScissor = img.base + (*l.rowScissorSlot - img.pointerBase);
    if (!MatchAt(l.rowScissor, Parse(kRowScissor))) {
        error = "CSmoothListboxItem::SetScissorRectangle: unexpected code";
        return false;
    }
    l.scrollbar = u32(l.setScroll + 7);
    l.scrollValue = u32(value + 3);
    if (RelTarget(l.updateCall + 1, l.updateCall + 5) != l.list || u32(call + 16) != l.mode || u32(hide + 3) != l.listbox || u32(reflect + 3) != l.listbox ||
        RelTarget(base + 15, base + 19) != l.baseSpecies || base[10] != l.speciesId || u32(expand + 14) != l.open ||
        l.itemCount != l.items + 12 || l.open != l.header + 12) {
        error = "the species list: its parts disagree about the layout";
        return false;
    }
    return true;
}

} // namespace specieslist
