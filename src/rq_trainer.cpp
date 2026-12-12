#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <climits>
#pragma comment(lib, "shell32.lib")
#include <bcrypt.h>
#include <algorithm>
#include <atomic>
#include <intrin.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace {
using Byte = unsigned char;
using Path = std::filesystem::path;
static_assert(sizeof(void*) == 4, "Build the trainer as x86");
constexpr unsigned ItemSlots = 400;
constexpr unsigned CharacterSlots = 10;
constexpr unsigned PropertyStride = 0x164;
constexpr unsigned PropertyCount = 473;
constexpr unsigned EngineOwnerRva = 0x6e9cfc;
constexpr unsigned ItemListVtableRva = 0x672af8;
constexpr unsigned IntListVtableRva = 0x66da48;
constexpr unsigned GameMode = 103, Au = 105, Quantity = 108, Equipped = 109;
constexpr unsigned Recent = 115, NewItem = 116, ItemOrder = 117, OrderCount = 118;
constexpr unsigned ItemCap = 129, Party = 212, PartyCount = 213;
constexpr unsigned Level = 223, ExpLeft = 224, ExpTable = 225, Attributes = 238, Skill = 248;
constexpr unsigned DisplayLevel = 260, BaseStat = 261, TotalStat = 279, Hp = 288, Mp = 289;
constexpr unsigned HpRate = 322, HpColor = 323, HpGaugeSmall = 324, HpGaugeLarge = 325;
constexpr unsigned MpGaugeSmall = 330, MpGaugeLarge = 331;
constexpr unsigned SyncMessage = WM_APP + 0x4a3;
constexpr WPARAM SyncCookie = 0x52515431;

struct Item { int id, category, subcategory, text, max; };
constexpr Item Items[] = {
#include "items.inc"
};
struct NamedItem { const Item* meta; std::wstring name; };
constexpr const wchar_t* CharacterNames[] = {
    L"瑚太朗", L"小鸟", L"千早", L"朱音", L"静流", L"露西娅", L"篝", L"吉野", L"咲夜", L"岛子"
};
constexpr const wchar_t* StatNames[] = {
    L"当前 HP", L"当前 MP", L"最大 HP", L"最大 MP", L"等级", L"距下一级 EXP",
    L"属性点", L"技能点", L"基础攻击 ATK", L"基础防御 DEF", L"基础智力 INT",
    L"基础灵巧 DEX", L"基础敏捷 AGI", L"基础幸运 LUC"
};

std::vector<Byte> readFile(const Path& path, size_t cap) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return {};
    const auto length = stream.tellg();
    if (length <= 0 || length > static_cast<std::streamoff>(cap)) return {};
    std::vector<Byte> result(static_cast<size_t>(length));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(result.data()), length)) return {};
    return result;
}
uint32_t word(const Byte* p) {
    uint32_t out;
    std::memcpy(&out, p, sizeof(out));
    return out;
}
bool hashMatchesBytes(const Byte* data, size_t length, const char* expected) {
    if (!length || length > ULONG_MAX) return false;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return false;
    std::array<Byte, 32> digest{};
    const auto status = BCryptHash(algorithm, nullptr, 0, const_cast<Byte*>(data),
        static_cast<ULONG>(length), digest.data(), static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) return false;
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < digest.size(); ++i) {
        if (expected[i * 2] != digits[digest[i] >> 4] || expected[i * 2 + 1] != digits[digest[i] & 15])
            return false;
    }
    return true;
}

bool hashMatches(const Path& path, const char* expected, size_t cap) {
    const auto data = readFile(path, cap);
    return hashMatchesBytes(data.data(), data.size(), expected);
}

std::map<int, std::wstring> readNames(const Path& path) {
    auto packed = readFile(path, 2u << 20);
    if (packed.size() < 13 || word(packed.data()) != 1) return {};
    constexpr uint32_t key = 0x89f4622d;
    for (size_t i = 4; i + 4 <= packed.size(); i += 4) {
        const uint32_t value = word(packed.data() + i) ^ key;
        std::memcpy(packed.data() + i, &value, sizeof(value));
    }
    const size_t originalSize = word(packed.data() + 8);
    if (originalSize < 28 || originalSize > (2u << 20) || originalSize % 64 != 0) return {};
    std::vector<Byte> raw;
    raw.reserve(originalSize);
    size_t cursor = 12;
    while (raw.size() < originalSize) {
        if (cursor >= packed.size()) return {};
        const unsigned flag = packed[cursor++];
        for (unsigned bit = 1; bit <= 128 && raw.size() < originalSize; bit <<= 1) {
            if (cursor >= packed.size()) return {};
            if (flag & bit) { raw.push_back(packed[cursor++]); continue; }
            if (cursor + 2 > packed.size()) return {};
            const unsigned token = packed[cursor] | (unsigned(packed[cursor + 1]) << 8);
            cursor += 2;
            const size_t offset = token >> 4;
            const size_t count = (token & 15) + 2;
            if (!offset || offset > raw.size() || count > originalSize - raw.size()) return {};
            for (size_t j = 0; j < count; ++j) raw.push_back(raw[raw.size() - offset]);
        }
    }
    constexpr Byte plane[] = {
        1,0,0,1,1, 0,0,1,1,0, 1,1,1,0,1, 0,0,1,0,0, 0,0,0,1,1
    };
    for (size_t i = 0; i < raw.size(); i += 4) {
        const size_t row = (i / 64) % 5, col = ((i / 4) % 16) % 5;
        const uint32_t value = word(raw.data() + i) ^ (plane[row * 5 + col] ? 0x7190c70e : 0x499bf135);
        std::memcpy(raw.data() + i, &value, 4);
    }
    const auto field = [&](size_t pos) { return size_t(word(raw.data() + pos)); };
    const size_t size = field(0), count = field(4), columns = field(8);
    const size_t ids = field(12), column = field(16), cells = field(20), strings = field(24);
    if (count > 8192 || columns != 2 || size > raw.size() || strings > size ||
        ids < 28 || ids > column || column > cells || cells > strings ||
        count * 4 > column - ids || cells - column < 16 || count * 8 > strings - cells ||
        field(column + 8) != 1 || field(column + 12) != 'S') return {};
    std::map<int, std::wstring> result;
    for (size_t i = 0; i < count; ++i) {
        const size_t offset = field(cells + i * 8 + 4);
        if (offset >= size - strings || offset % 2) return {};
        std::wstring value;
        size_t pos = strings + offset;
        while (pos + 1 < size) {
            const auto ch = wchar_t(raw[pos] | (unsigned(raw[pos + 1]) << 8));
            if (!ch) break;
            value.push_back(ch);
            pos += 2;
        }
        if (pos + 1 >= size) return {};
        if (!result.emplace(static_cast<int>(field(ids + i * 4)), std::move(value)).second) return {};
    }
    return result;
}

bool accessible(uintptr_t start, size_t size, bool write = false) {
    if (start < 0x10000 || !size || size > UINTPTR_MAX - start) return false;
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(reinterpret_cast<void*>(start), &info, sizeof(info)) ||
        info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const auto first = reinterpret_cast<uintptr_t>(info.BaseAddress);
    if (start < first || start - first >= info.RegionSize ||
        size > info.RegionSize - (start - first)) return false;
    const DWORD access = info.Protect & 0xff;
    if (write)
        return access == PAGE_READWRITE || access == PAGE_WRITECOPY ||
               access == PAGE_EXECUTE_READWRITE || access == PAGE_EXECUTE_WRITECOPY;
    return access != PAGE_EXECUTE;
}
uint32_t readWord(uintptr_t ptr) {
    return accessible(ptr, 4) ? word(reinterpret_cast<const Byte*>(ptr)) : 0;
}
struct Vm {
    uintptr_t module = 0;
    uintptr_t table = 0;
    bool locate() {
        module = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const uintptr_t owner = readWord(module + EngineOwnerRva);
        if (!accessible(owner, 0x80d00)) {
            // The owner may cross a protection boundary. The property vector is independent.
            if (!owner || !accessible(owner + 0x80cf0, 16)) return false;
        }
        table = readWord(owner + 0x80cf0);
        const auto end = readWord(owner + 0x80cf4);
        return readWord(owner + 0x80cfc) == PropertyCount &&
            end == table + PropertyCount * PropertyStride &&
            accessible(table, PropertyCount * PropertyStride, true);
    }
    int* scalar(unsigned id) const {
        const auto ptr = table + id * PropertyStride;
        return id < PropertyCount && readWord(ptr + 4) == 10 ?
            reinterpret_cast<int*>(ptr + 8) : nullptr;
    }
    int* list(unsigned id, unsigned count) const {
        const auto ptr = table + id * PropertyStride;
        if (id >= PropertyCount || readWord(ptr + 4) != 11) return nullptr;
        const auto wrapper = readWord(ptr + 0x160);
        if (!wrapper || readWord(wrapper) != module + ItemListVtableRva) return nullptr;
        const auto object = readWord(wrapper + 4);
        if (!object || readWord(object) != module + IntListVtableRva ||
            readWord(object + 0xb0) != count) return nullptr;
        const auto start = readWord(object + 0xa4);
        if (!start || readWord(object + 0xa8) != start + count * 4 ||
            !accessible(start, count * 4, true)) return nullptr;
        return reinterpret_cast<int*>(start);
    }
};

struct Snapshot {
    bool active = false;
    int au = 0;
    std::array<std::array<int, std::size(StatNames)>, CharacterSlots> stats{};
    std::array<int, ItemSlots> count{};
};

enum class Action { None, AuSet, AuAdd, SetStat, FillTeam, ItemSet, ItemAdd, Replenish };
struct Request {
    Action action = Action::None;
    int id = 0, detail = 0, value = 0;
    bool lockAu = false, lockHp = false, lockMp = false;
    ULONGLONG timestamp = 0;
};
SRWLOCK exchangeLock = SRWLOCK_INIT;
Snapshot snapshot;
Request queued;
bool pending = false;
bool compatible = false;
bool archiveProfile = false;
unsigned hotkey = VK_INSERT;
std::atomic<bool> gamePanelHotkey{false};
HHOOK gameHook = nullptr;
HWND gameWindow = nullptr;
HMODULE plugin = nullptr;
uintptr_t lastTable = 0;
bool auLocked = false;
int heldAu = 0;
Path pluginDir;

bool questWindow() {
    wchar_t title[160]{};
    GetWindowTextW(gameWindow, title, int(std::size(title)));
    return wcsstr(title, L"Rewrite Quest") != nullptr;
}
bool sane(const Vm& vm) {
    const auto mode = vm.scalar(GameMode), au = vm.scalar(Au), size = vm.scalar(PartyCount);
    const auto party = vm.list(Party, 6), level = vm.list(Level, 10);
    const auto hp = vm.list(Hp, 10), hpMax = vm.list(TotalStat, 10), mp = vm.list(Mp, 10);
    const auto caps = reinterpret_cast<const Byte*>(vm.list(ItemCap, 100));
    if (!mode || *mode != 1 || !au || *au < 0 || *au > 999999 || !size ||
        *size < 1 || *size > 6 || !party || !level || !hp || !hpMax || !mp ||
        !caps || caps[0] != 99 || caps[270] != 1) return false;
    unsigned used = 0, count = 0;
    for (unsigned j = 0; j < 6; ++j) {
        const int id = party[j];
        if (id == -1) continue;
        if (id < 0 || id >= 10 || (used & (1u << id)) || level[id] < 1 ||
            level[id] > 99 || hpMax[id] < 1 || hpMax[id] > 999 ||
            hp[id] < 0 || hp[id] > 999 || mp[id] < 0 || mp[id] > 999) return false;
        used |= 1u << id;
        ++count;
    }
    return int(count) == *size;
}

void gauges(const Vm& vm, unsigned character, bool health, int now, int maximum) {
    const int percent = maximum ? now * 100 / maximum : 0;
    auto* shortGauge = vm.list(health ? HpGaugeSmall : MpGaugeSmall, 10);
    auto* large = vm.list(health ? HpGaugeLarge : MpGaugeLarge, 10);
    if (shortGauge) shortGauge[character] = maximum ? std::max(now ? 1 : 0, now * 59 / maximum) : 0;
    if (large) large[character] = maximum ? std::max(now ? 2 : 0, now * 127 / maximum) : 0;
    if (health) {
        if (auto* rate = vm.list(HpRate, 10))
            rate[character] = percent == 100 ? 0 : percent >= 75 ? 1 : percent >= 50 ? 2 :
                percent >= 25 ? 3 : percent >= 15 ? 4 : percent > 0 ? 5 : 6;
        if (auto* color = vm.list(HpColor, 10))
            color[character] = percent == 100 ? 0 : shortGauge && shortGauge[character] <= 9 ? 2 : 1;
    }
}
void setVital(const Vm& vm, unsigned character, bool health, int value, bool skipKo) {
    auto* current = vm.list(health ? Hp : Mp, 10);
    const auto* max = vm.list(TotalStat + (health ? 0 : 1), 10);
    if (!current || !max || max[character] < (health ? 1 : 0) || max[character] > 999) return;
    if (health && current[character] == 0 && skipKo) return;
    const int next = std::clamp(value, health ? 1 : 0, max[character]);
    if (health && current[character] == 0) {
        // Status 7 is incapacitated. Other conditions remain as the game set them.
        auto* condition = vm.list(334, 10);
        auto* conditionTurns = vm.list(335, 10);
        if (!condition || !conditionTurns) return;
        if (condition[character] == 7) { condition[character] = 0; conditionTurns[character] = 0; }
    }
    if (current[character] == next) return;
    current[character] = next;
    gauges(vm, character, health, next, max[character]);
}
void partyFill(const Vm& vm, bool health, bool mana, bool skipKo) {
    const auto* party = vm.list(Party, 6);
    if (!party) return;
    for (unsigned i = 0; i < 6; ++i) {
        if (party[i] < 0 || party[i] >= 10) continue;
        if (health) setVital(vm, unsigned(party[i]), true, 999, skipKo);
        if (mana) setVital(vm, unsigned(party[i]), false, 999, false);
    }
}
void setStat(const Vm& vm, unsigned character, int field, int value) {
    if (character >= 10 || field < 0 || field >= int(std::size(StatNames))) return;
    if (field <= 1) { setVital(vm, character, field == 0, value, false); return; }
    if (field == 4 || field == 5) {
        auto* levels = vm.list(Level, 10);
        auto* shown = vm.list(DisplayLevel, 10);
        auto* exp = vm.list(ExpLeft, 10);
        const auto* table = vm.list(ExpTable, 100);
        if (!levels || !shown || !exp || !table || levels[character] < 1 || levels[character] > 99) return;
        const int level = field == 4 ? std::clamp(value, 1, 99) : levels[character];
        const int threshold = level == 99 ? 0 : std::max(1, table[level]);
        if (field == 4) levels[character] = shown[character] = level;
        exp[character] = level == 99 ? 0 : field == 4 ? threshold : std::clamp(value, 1, threshold);
        return;
    }
    if (field == 6 || field == 7) {
        if (auto* values = vm.list(field == 6 ? Attributes : Skill, 10))
            values[character] = std::clamp(value, 0, 999);
        return;
    }
    const unsigned index = field >= 8 ? unsigned(field - 6) : unsigned(field - 2);
    auto* base = vm.list(BaseStat + index, 10);
    auto* total = vm.list(TotalStat + index, 10);
    if (!base || !total) return;
    const int bonus = std::clamp(total[character] - base[character], -999, 999);
    const int lower = index == 0 ? 1 : 0;
    if (index <= 1) {
        total[character] = std::clamp(value, lower, 999);
        base[character] = std::clamp(total[character] - bonus, lower, 999);
        auto* current = vm.list(index ? Mp : Hp, 10);
        if (current) {
            current[character] = std::min(current[character], total[character]);
            gauges(vm, character, index == 0, current[character], total[character]);
        }
    } else {
        base[character] = std::clamp(value, lower, 999);
        total[character] = std::clamp(base[character] + bonus, lower, 999);
    }
}
const Item* findItem(int id) {
    const auto it = std::lower_bound(std::begin(Items), std::end(Items), id,
        [](const Item& item, int value) { return item.id < value; });
    return it != std::end(Items) && it->id == id ? it : nullptr;
}
void setItem(const Vm& vm, const Item& item, int value, bool add) {
    if (item.id < 0 || item.id >= int(ItemSlots) || item.category == 3) return;
    auto* quantities = reinterpret_cast<Byte*>(vm.list(Quantity, 100));
    const auto* equipped = reinterpret_cast<const Byte*>(vm.list(Equipped, 100));
    const auto* cap = reinterpret_cast<const Byte*>(vm.list(ItemCap, 100));
    auto* order = reinterpret_cast<uint16_t*>(vm.list(ItemOrder, 200));
    auto* recent = reinterpret_cast<uint16_t*>(vm.list(Recent, 200));
    auto* flags = reinterpret_cast<Byte*>(vm.list(NewItem, 50));
    auto* count = vm.scalar(OrderCount);
    const int id = item.id;
    if (!quantities || !equipped || !cap || !order || !recent || !flags || !count ||
        *count < 0 || *count > int(ItemSlots) || cap[id] != item.max || equipped[id] > cap[id]) return;
    const int before = quantities[id];
    if (before > cap[id]) return;
    const int next = std::clamp(add ? before + std::clamp(value, 0, 99) : value,
                                int(equipped[id]), int(cap[id]));
    const auto* existing = std::find(order, order + *count, uint16_t(id));
    if (next == before || (next > before && existing == order + *count && *count == int(ItemSlots))) return;
    if (next > before) {
        if (existing == order + *count) order[(*count)++] = uint16_t(id);
        const unsigned shift = unsigned(id % 2) * 4;
        if ((flags[id / 2] & (15u << shift)) == 0)
            flags[id / 2] = Byte(flags[id / 2] | (1u << shift));
        for (unsigned j = 0; j < 320; ++j) {
            if (recent[j] < 65535) ++recent[j];
        }
        recent[id] = 0;
    }
    quantities[id] = Byte(next);
}

void update(const Request& request) {
    Snapshot out;
    Vm vm;
    if (compatible && questWindow() && vm.locate() && sane(vm)) {
        out.active = true;
        auto* au = vm.scalar(Au);
        if (lastTable != vm.table) { lastTable = vm.table; auLocked = false; }
        const bool fresh = GetTickCount64() - request.timestamp <= 1200;
        if (fresh) {
            if (request.action == Action::AuSet) *au = std::clamp(request.value, 0, 999999);
            if (request.action == Action::AuAdd) *au = std::clamp(*au + request.value, 0, 999999);
            if (!request.lockAu || request.action == Action::AuSet || request.action == Action::AuAdd)
                auLocked = false;
            if (request.lockAu && !auLocked) { heldAu = *au; auLocked = true; }
            if (auLocked) *au = heldAu;
            const int id = request.id;
            switch (request.action) {
            case Action::SetStat: if (id >= 0) setStat(vm, unsigned(id), request.detail, request.value); break;
            case Action::FillTeam: partyFill(vm, true, true, false); break;
            case Action::ItemSet: case Action::ItemAdd:
                if (const auto* item = findItem(id)) setItem(vm, *item, request.value, request.action == Action::ItemAdd);
                break;
            case Action::Replenish:
                if (const auto* counts = reinterpret_cast<const Byte*>(vm.list(Quantity, 100))) {
                    for (const auto& item : Items) {
                        if ((item.category == 0 || item.category == 2) && counts[item.id] < 10)
                            setItem(vm, item, 10, false);
                    }
                }
                break;
            default: break;
            }
            if (request.lockHp || request.lockMp) partyFill(vm, request.lockHp, request.lockMp, true);
        }
        out.au = *au;
        const unsigned ids[] = {Hp, Mp, TotalStat, TotalStat + 1, Level, ExpLeft, Attributes, Skill,
            BaseStat + 2, BaseStat + 3, BaseStat + 4, BaseStat + 5, BaseStat + 6, BaseStat + 7};
        for (unsigned field = 0; field < std::size(ids); ++field)
            if (const auto* values = vm.list(ids[field], 10))
                for (unsigned character = 0; character < 10; ++character)
                    out.stats[character][field] = values[character];
        if (const auto* values = reinterpret_cast<const Byte*>(vm.list(Quantity, 100)))
            std::copy(values, values + ItemSlots, out.count.begin());
    } else { lastTable = 0; auLocked = false; }
    AcquireSRWLockExclusive(&exchangeLock);
    snapshot = out;
    pending = false;
    ReleaseSRWLockExclusive(&exchangeLock);
}

LRESULT CALLBACK gameMessages(int code, WPARAM removed, LPARAM param) {
    if (code == HC_ACTION && removed == PM_REMOVE) {
        auto* msg = reinterpret_cast<MSG*>(param);
        if (msg->hwnd == gameWindow && msg->message == WM_KEYDOWN && msg->wParam == hotkey &&
            !(msg->lParam & 0x40000000)) gamePanelHotkey = true;
        if (msg->hwnd == gameWindow && msg->message == SyncMessage && msg->wParam == SyncCookie) {
            msg->message = WM_NULL;
            msg->wParam = 0;
            Request request;
            AcquireSRWLockShared(&exchangeLock);
            request = queued;
            ReleaseSRWLockShared(&exchangeLock);
            update(request);
        }
    }
    return CallNextHookEx(nullptr, code, removed, param);
}

#include "autopilot.hpp"

enum Control {
    MainTab = 100, ItemTab, AuEdit, AuApply, AuPlus, AuMinus, LockAu, Character,
    StatField, StatValue, StatApply, Fill, LockHp, LockMp, Search, Category,
    ItemList, CountEdit, GiveOne, GiveTen, GiveMany, ItemApply, Refill, ShowSpecial,
    AutoTab, AutoToggle, AutoExplore, AutoResume, AutoManual, AutoStairs, AutoBattle, AutoLog, AutoFastBattle, AutoSystemPrompts,
    CollectTab, StoryTab, CollectItems, CollectRecipes, CollectFog, CollectChests, CollectApply,
    CollectCg, CollectTreasures, CollectEnemies, CollectAchievements, CollectOpen, CollectReset,
    StoryList, StoryPlay, StoryRefresh, StoryReport
};
HWND panel = nullptr, statusText = nullptr, currentText = nullptr, selectedText = nullptr;
HWND autoStatus = nullptr, autoPosition = nullptr, autoTarget = nullptr;
std::map<int, HWND> controls;
std::vector<HWND> pages[5];
std::vector<HWND> writeControls;
std::vector<NamedItem> names;
HFONT uiFont = nullptr;
int displayPage = 0;
bool showing = false;
int shortcutAu = 1000;
constexpr int Width = 650, Height = 510;
Path autoLogPath;

void trackPage(int page, HWND hwnd) {
    if (page >= 0) pages[page].push_back(hwnd);
}
HWND control(int page, const wchar_t* type, const wchar_t* caption, DWORD style,
             int x, int y, int w, int h, int id = 0, bool writes = false) {
    HWND child = CreateWindowExW(0, type, caption, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
        panel, reinterpret_cast<HMENU>(INT_PTR(id)), plugin, nullptr);
    if (!child) return nullptr;
    if (id) controls.emplace(id, child);
    trackPage(page, child);
    if (writes) writeControls.push_back(child);
    if (uiFont) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), FALSE);
    return child;
}
void label(int page, const wchar_t* caption, int x, int y, int w, int h = 21) {
    control(page, L"STATIC", caption, SS_LEFT, x, y, w, h);
}
void button(int page, const wchar_t* caption, int x, int y, int w, int id, bool writes = true) {
    control(page, L"BUTTON", caption, WS_TABSTOP | BS_PUSHBUTTON, x, y, w, 30, id, writes);
}
void checkbox(int page, const wchar_t* caption, int x, int y, int w, int id, bool writes = true) {
    control(page, L"BUTTON", caption, WS_TABSTOP | BS_AUTOCHECKBOX, x, y, w, 26, id, writes);
}
void edit(int page, const wchar_t* initial, int x, int y, int w, int id, bool numeric) {
    const auto hwnd = control(page, L"EDIT", initial, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL |
        (numeric ? ES_NUMBER : 0), x, y, w, 26, id);
    SendMessageW(hwnd, EM_SETLIMITTEXT, numeric ? 7 : 70, 0);
}
void combo(int page, int x, int y, int w, int id, const wchar_t* const* values, size_t size) {
    const auto hwnd = control(page, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        x, y, w, 260, id);
    for (size_t i = 0; i < size; ++i) SendMessageW(hwnd, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(values[i]));
    SendMessageW(hwnd, CB_SETCURSEL, 0, 0);
}
bool checked(int id) { return SendMessageW(controls.at(id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
int selected(int id) { return int(SendMessageW(controls.at(id), CB_GETCURSEL, 0, 0)); }
std::wstring textOf(HWND hwnd) {
    wchar_t value[128]{};
    GetWindowTextW(hwnd, value, int(std::size(value)));
    return value;
}
bool numberFrom(int id, int& value) {
    const auto input = textOf(controls.at(id));
    if (input.empty()) return false;
    wchar_t* end = nullptr;
    const long parsed = wcstol(input.c_str(), &end, 10);
    if (end == input.c_str() || *end || parsed < 0 || parsed > 9999999) return false;
    value = int(parsed);
    return true;
}
Snapshot currentSnapshot() {
    AcquireSRWLockShared(&exchangeLock);
    const Snapshot value = snapshot;
    ReleaseSRWLockShared(&exchangeLock);
    return value;
}
bool submit(Action action = Action::None, int id = 0, int detail = 0, int value = 0) {
    if (!gameHook || !compatible || !IsWindow(gameWindow)) return false;
    AcquireSRWLockExclusive(&exchangeLock);
    if (pending) {
        if (GetTickCount64() - queued.timestamp < 1200) {
            if (action != Action::None && queued.action == Action::None) {
                queued = {action, id, detail, value, checked(LockAu), checked(LockHp), checked(LockMp), GetTickCount64()};
                ReleaseSRWLockExclusive(&exchangeLock);
                return true;
            }
            ReleaseSRWLockExclusive(&exchangeLock);
            return false;
        }
        // One message is already waiting in the game queue. Do not queue a delayed edit.
        queued = Request{};
        ReleaseSRWLockExclusive(&exchangeLock);
        return false;
    }
    queued = {action, id, detail, value, checked(LockAu), checked(LockHp), checked(LockMp), GetTickCount64()};
    pending = PostMessageW(gameWindow, SyncMessage, SyncCookie, 0) != 0;
    const bool result = pending;
    ReleaseSRWLockExclusive(&exchangeLock);
    return result;
}
int selectedItem() {
    HWND list = controls.at(ItemList);
    const auto row = SendMessageW(list, LB_GETCURSEL, 0, 0);
    return row == LB_ERR ? -1 : int(SendMessageW(list, LB_GETITEMDATA, WPARAM(row), 0));
}
std::wstring folded(std::wstring value, bool removeSpaces = false) {
    if (!value.empty()) CharLowerBuffW(value.data(), DWORD(value.size()));
    if (removeSpaces) {
        value.erase(std::remove_if(value.begin(), value.end(), [](wchar_t ch) {
            return ch == L' ' || ch == L'\x3000' || ch == L'\t';
        }), value.end());
    }
    return value;
}
int displayCategory(const Item& item) {
    // Siglus treats weapons, protection and accessories as one equipment class.
    if (item.category == 0) return 1;
    if (item.category == 1) return 2;
    if (item.category == 2) return 3;
    return 4;
}
void filterItems() {
    const auto list = controls.at(ItemList);
    const int oldId = selectedItem();
    const auto search = folded(textOf(controls.at(Search)), true);
    const int cat = selected(Category);
    int restore = -1;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (const auto& item : names) {
        const int group = displayCategory(*item.meta);
        if (group == 4 && !checked(ShowSpecial)) continue;
        if (cat > 0 && cat != group) continue;
        const auto id = std::to_wstring(item.meta->id);
        if (!search.empty() && folded(item.name, true).find(search) == std::wstring::npos &&
            id.find(search) == std::wstring::npos) continue;
        auto title = id + L"  " + item.name;
        if (group == 4) title += L"  [受保护]";
        const auto row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(title.c_str()));
        if (row != LB_ERR && row != LB_ERRSPACE) {
            SendMessageW(list, LB_SETITEMDATA, WPARAM(row), item.meta->id);
            if (item.meta->id == oldId) restore = int(row);
        }
    }
    SendMessageW(list, LB_SETCURSEL, WPARAM(restore >= 0 ? restore : 0), 0);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
}
void switchTab(int next) {
    displayPage = next;
    for (int tab = 0; tab < int(std::size(pages)); ++tab)
        for (const HWND hwnd : pages[tab]) ShowWindow(hwnd, tab == displayPage ? SW_SHOW : SW_HIDE);
}

#include "autopilot_panel.hpp"
void hidePanel();
#include "archive_panel.hpp"
void repaintStatus() {
    const auto value = currentSnapshot();
    std::wstring status = !compatible ? L"只读：游戏版本校验失败" :
        !gameHook ? L"只读：未接入游戏线程" :
        !value.active ? L"只读：进入 Rewrite Quest 并等待队伍初始化" :
        L"已接入 Rewrite Quest　欧若拉点数 " + std::to_wstring(value.au);
    if (textOf(statusText) != status) SetWindowTextW(statusText, status.c_str());
    for (const HWND hwnd : writeControls) EnableWindow(hwnd, value.active ? TRUE : FALSE);
    const int character = selected(Character), field = selected(StatField);
    if (value.active && character >= 0 && character < 10 && field >= 0 &&
        field < int(std::size(StatNames))) {
        const auto& metrics = value.stats[character];
        const auto summary = std::wstring(StatNames[field]) + L"  " + std::to_wstring(metrics[field]) +
            L"     HP " + std::to_wstring(metrics[0]) + L"/" + std::to_wstring(metrics[2]) +
            L"　MP " + std::to_wstring(metrics[1]) + L"/" + std::to_wstring(metrics[3]);
        if (textOf(currentText) != summary) SetWindowTextW(currentText, summary.c_str());
    } else SetWindowTextW(currentText, L"等待游戏数据");
    const auto* item = findItem(selectedItem());
    const auto detail = item ? L"当前 " + std::to_wstring(value.count[item->id]) +
        L"　上限 " + std::to_wstring(item->max) + (item->category == 3 ? L"　特殊道具已保护" : L"") :
        names.empty() ? std::wstring(L"无法读取游戏道具名称表") : std::wstring(L"未选中道具");
    if (textOf(selectedText) != detail) SetWindowTextW(selectedText, detail.c_str());
    for (const int id : {GiveOne, GiveTen, GiveMany, ItemApply})
        EnableWindow(controls.at(id), value.active && item && item->category != 3);
    EnableWindow(controls.at(Refill), value.active && !names.empty());
}
void buildPanel() {
    uiFont = CreateFontW(-17, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    statusText = control(-1, L"STATIC", L"正在等待游戏", SS_LEFT, 20, 14, 570, 24);
    button(-1, L"数值与队伍", 20, 49, 115, MainTab, false);
    button(-1, L"道具库", 143, 49, 100, ItemTab, false);
    button(-1, L"自动托管", 251, 49, 110, AutoTab, false);
    button(-1, L"全收集", 369, 49, 104, CollectTab, false);
    button(-1, L"未读剧情", 481, 49, 111, StoryTab, false);
    label(0, L"欧若拉点数（AU）", 20, 103, 190);
    edit(0, L"1000", 20, 130, 111, AuEdit, true);
    button(0, L"设定", 141, 128, 76, AuApply);
    button(0, L"快速增加", 226, 128, 96, AuPlus);
    button(0, L"快速减少", 330, 128, 96, AuMinus);
    checkbox(0, L"锁定 AU", 445, 130, 150, LockAu);
    label(0, L"角色", 20, 189, 130);
    label(0, L"属性", 155, 189, 175);
    combo(0, 20, 215, 123, Character, CharacterNames, std::size(CharacterNames));
    combo(0, 155, 215, 183, StatField, StatNames, std::size(StatNames));
    edit(0, L"", 350, 215, 97, StatValue, true);
    button(0, L"设定", 458, 213, 81, StatApply);
    currentText = control(0, L"STATIC", L"", SS_LEFT, 20, 262, 570, 31);
    button(0, L"当前队伍满 HP／MP", 20, 310, 177, Fill);
    checkbox(0, L"持续补满 HP", 212, 312, 146, LockHp);
    checkbox(0, L"持续补满 MP", 371, 312, 148, LockMp);
    label(0, L"等级调整同步等级显示和下一级所需经验。", 20, 370, 570);
    label(0, L"输入为空时不执行设定。关闭后锁定仍在 Quest 内有效。", 20, 402, 575);
    label(1, L"名称或道具 ID", 20, 92, 160);
    edit(1, L"", 20, 115, 280, Search, false);
    constexpr const wchar_t* cats[] = {L"全部", L"消耗品", L"装备", L"素材", L"特殊／剧情"};
    combo(1, 313, 115, 132, Category, cats, std::size(cats));
    checkbox(1, L"显示特殊道具", 451, 115, 162, ShowSpecial, false);
    control(1, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP | LBS_NOINTEGRALHEIGHT,
        20, 152, 591, 193, ItemList);
    selectedText = control(1, L"STATIC", L"", SS_LEFT, 20, 353, 590, 24);
    button(1, L"+1", 20, 383, 61, GiveOne);
    button(1, L"+10", 88, 383, 61, GiveTen);
    button(1, L"+99", 156, 383, 61, GiveMany);
    edit(1, L"", 235, 385, 80, CountEdit, true);
    button(1, L"设定数量", 325, 383, 105, ItemApply);
    button(1, L"消耗品／素材补至 10", 20, 423, 205, Refill);
    buildAutopilotPanel();
    buildArchivePanel();
    filterItems();
    switchTab(false);
    repaintStatus();
}
void hidePanel() {
    showing = false;
    ShowWindow(panel, SW_HIDE);
}
void toggle() {
    if (showing) {
        const bool restore = GetForegroundWindow() == panel;
        hidePanel();
        if (restore) SetForegroundWindow(gameWindow);
        return;
    }
    RECT game{}, window{};
    GetWindowRect(gameWindow, &game);
    GetWindowRect(panel, &window);
    HMONITOR monitor = MonitorFromWindow(gameWindow, MONITOR_DEFAULTTONEAREST);
    MONITORINFO bounds{sizeof(bounds)};
    GetMonitorInfoW(monitor, &bounds);
    const int w = window.right - window.left, h = window.bottom - window.top;
    const int x = std::clamp(int(game.left) + 32, int(bounds.rcWork.left),
        std::max(int(bounds.rcWork.left), int(bounds.rcWork.right) - w));
    const int y = std::clamp(int(game.top) + 50, int(bounds.rcWork.top),
        std::max(int(bounds.rcWork.top), int(bounds.rcWork.bottom) - h));
    SetWindowPos(panel, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(panel);
    showing = true;
    submit();
}

LRESULT CALLBACK panelMessages(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_CREATE: panel = hwnd; buildPanel(); return 0;
    case WM_CLOSE: hidePanel(); SetForegroundWindow(gameWindow); return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wp), event = HIWORD(wp);
        if ((id == Search && event == EN_CHANGE) || (id == Category && event == CBN_SELCHANGE) ||
            (id == ShowSpecial && event == BN_CLICKED)) {
            if (controls.find(ItemList) != controls.end()) filterItems();
            return 0;
        }
        if (id == StoryList && event == LBN_SELCHANGE) { repaintArchive(); return 0; }
        if (event != BN_CLICKED) return 0;
        if (archiveCommand(id)) return 0;
        int value = 0;
        switch (id) {
        case MainTab: switchTab(0); break;
        case ItemTab: switchTab(1); break;
        case AutoTab: switchTab(2); repaintAutopilot(); break;
        case AutoToggle:
            autopilot::requests.fetch_or(autopilot::UiToggleRequest);
            hidePanel();
            SetForegroundWindow(gameWindow);
            break;
        case AutoExplore: autopilot::exploreAll = checked(AutoExplore); break;
        case AutoStairs: autopilot::useStairs = checked(AutoStairs); break;
        case AutoBattle: autopilot::battle = checked(AutoBattle); break;
        case AutoFastBattle: autopilot::fastForwardBattle = checked(AutoFastBattle); break;
        case AutoSystemPrompts: autopilot::skipSystemPrompts = checked(AutoSystemPrompts); break;
        case AutoResume: case AutoManual: autopilot::autoResume = id == AutoResume; break;
        case AuApply: if (numberFrom(AuEdit, value)) submit(Action::AuSet, 0, 0, value); break;
        case AuPlus: submit(Action::AuAdd, 0, 0, shortcutAu); break;
        case AuMinus: submit(Action::AuAdd, 0, 0, -shortcutAu); break;
        case StatApply: if (numberFrom(StatValue, value))
            submit(Action::SetStat, selected(Character), selected(StatField), value); break;
        case Fill: submit(Action::FillTeam); break;
        case GiveOne: case GiveTen: case GiveMany:
            submit(Action::ItemAdd, selectedItem(), 0, id == GiveOne ? 1 : id == GiveTen ? 10 : 99); break;
        case ItemApply: if (numberFrom(CountEdit, value))
            submit(Action::ItemSet, selectedItem(), 0, value); break;
        case Refill: submit(Action::Replenish); break;
        default: break;
        }
        return 0;
    }
    default: return DefWindowProcW(hwnd, message, wp, lp);
    }
}

BOOL CALLBACK findGame(HWND hwnd, LPARAM ptr) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
    wchar_t title[160]{};
    GetWindowTextW(hwnd, title, int(std::size(title)));
    if (!wcsstr(title, L"Rewrite Harvest festa")) return TRUE;
    *reinterpret_cast<HWND*>(ptr) = hwnd;
    return FALSE;
}

DWORD WINAPI run(void*) {
    try {
        wchar_t exe[32768]{}, dll[32768]{};
        if (!GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe))) ||
            !GetModuleFileNameW(plugin, dll, DWORD(std::size(dll)))) return 1;
        pluginDir = Path(dll).parent_path();
        const Path root = Path(exe).parent_path();
        const Path cfg = pluginDir / L"rq_trainer.ini";
        if (!GetPrivateProfileIntW(L"Trainer", L"Enabled", 1, cfg.c_str())) return 0;
        hotkey = GetPrivateProfileIntW(L"Trainer", L"HotkeyVK", VK_INSERT, cfg.c_str());
        if (hotkey == 0 || hotkey > 254) hotkey = VK_INSERT;
        shortcutAu = int(std::clamp(GetPrivateProfileIntW(L"Trainer", L"QuickAU", 1000, cfg.c_str()), 1u, 999999u));
        autopilot::toggleVk = GetPrivateProfileIntW(L"Autopilot", L"HotkeyVK", VK_F9, cfg.c_str());
        if (autopilot::toggleVk < VK_F1 || autopilot::toggleVk > VK_F24 || autopilot::toggleVk == hotkey)
            autopilot::toggleVk = hotkey == VK_F9 ? VK_F10 : VK_F9;
        autopilot::exploreAll = GetPrivateProfileIntW(L"Autopilot", L"ExploreAll", 1, cfg.c_str()) != 0;
        autopilot::autoResume = GetPrivateProfileIntW(L"Autopilot", L"AutoResumeDialogue", 1, cfg.c_str()) != 0;
        autopilot::useStairs = GetPrivateProfileIntW(L"Autopilot", L"AutoStairs", 0, cfg.c_str()) != 0;
        autopilot::battle = GetPrivateProfileIntW(L"Autopilot", L"AutoBattle", 1, cfg.c_str()) != 0;
        autopilot::fastForwardBattle = GetPrivateProfileIntW(L"Autopilot", L"FastForwardBattle", 1, cfg.c_str()) != 0;
        autopilot::skipSystemPrompts = GetPrivateProfileIntW(L"Autopilot", L"SkipSystemPrompts", 1, cfg.c_str()) != 0;
        archiveProfile = _wcsicmp(Path(exe).filename().c_str(), ArchiveExe) == 0 &&
            hashMatches(Path(exe),
                "ddd051abe21b3b6bb52d6e14b3bc14c850253aa8808b6a0941b483af9f1fc94c", 16u << 20);
        const Path helperDir = root / L"_rq_trainer";
        std::error_code directoryError;
        std::filesystem::create_directories(helperDir, directoryError);
        autoLogPath = helperDir / (archiveProfile ? L"archive_autopilot.log" : L"autopilot.log");
        compatible = (archiveProfile || hashMatches(Path(exe),
            "7c5d2d5b8d5f7eda156cbbe40c04f2967b1f06573b88bf09f5e1d1be57b77335", 16u << 20)) &&
            hashMatches(root / L"SceneEN.pck",
            "f63463a03c160352b53cb888eeac4f386996d662587a82b05110f13b163b34f7", 32u << 20);
        auto data = readNames(root / L"update" / L"dat" / L"96_items.dbs");
        if (data.empty()) data = readNames(root / L"dat" / L"96_items.dbs");
        for (const auto& item : Items) {
            const auto name = data.find(item.text);
            if (name == data.end() || name->second.empty()) { names.clear(); break; }
            names.push_back({&item, name->second});
        }
        while (!gameWindow) {
            EnumWindows(findGame, reinterpret_cast<LPARAM>(&gameWindow));
            if (!gameWindow) Sleep(300);
        }
        const DWORD thread = GetWindowThreadProcessId(gameWindow, nullptr);
        if (compatible && thread) gameHook = SetWindowsHookExW(WH_GETMESSAGE, gameMessages, nullptr, thread);
        if (archiveProfile || GetPrivateProfileIntW(L"Autopilot", L"Enabled", 1, cfg.c_str())) autopilot::install(thread);
        const wchar_t* className = L"RewriteQuestTrainerWindowV1";
        WNDCLASSW type{};
        type.lpfnWndProc = panelMessages;
        type.hInstance = plugin;
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        type.lpszClassName = className;
        if (!RegisterClassW(&type)) return 2;
        const HWND wnd = CreateWindowExW(WS_EX_TOOLWINDOW, className,
            archiveProfile ? L"Rewrite Quest 收集副本" : L"Rewrite Quest 中文修改器",
            WS_POPUP | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, Width, Height,
            gameWindow, nullptr, plugin, nullptr);
        if (!wnd) return 3;
        bool wasDown = false;
        bool autoWasDown = false, gameWasForeground = true;
        ULONGLONG lastPoll = 0;
        for (;;) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) return 0;
                if (!IsDialogMessageW(panel, &msg)) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
            if (!IsWindow(gameWindow)) break;
            const HWND fg = GetForegroundWindow();
            if (gameWasForeground && fg != gameWindow) autopilot::focusPauseRequested = true;
            gameWasForeground = fg == gameWindow;
            const bool autoDown = fg == panel && (GetAsyncKeyState(int(autopilot::toggleVk)) & 0x8000);
            if (autoDown && !autoWasDown && autopilot::installed) {
                autopilot::requests.fetch_or(autopilot::UiToggleRequest);
                hidePanel();
                SetForegroundWindow(gameWindow);
            }
            autoWasDown = autoDown;
            const bool down = (GetAsyncKeyState(int(hotkey)) & 0x8000) != 0;
            const bool fromGame = gamePanelHotkey.exchange(false);
            if ((fromGame && fg == gameWindow) ||
                (!fromGame && down && !wasDown && (fg == panel || (!gameHook && fg == gameWindow)))) toggle();
            wasDown = down;
            if (showing && (IsIconic(gameWindow) || (fg != panel && fg != gameWindow))) hidePanel();
            const auto now = GetTickCount64();
            if (now - lastPoll >= 110) {
                lastPoll = now;
                if (showing || checked(LockAu) || checked(LockHp) || checked(LockMp)) submit();
                if (showing) repaintStatus();
                repaintAutopilot();
                repaintArchive();
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
        }
        if (archiveWorker) CloseHandle(archiveWorker);
        DestroyWindow(wnd);
        autopilot::stopping = true;
        if (uiFont) DeleteObject(uiFont);
        if (gameHook) UnhookWindowsHookEx(gameHook);
        return 0;
    } catch (...) {
        autopilot::stopping = true;
        if (gameHook) UnhookWindowsHookEx(gameHook);
        return 4;
    }
}
} // namespace

#ifdef RQ_TRAINER_INSPECT
#include <iostream>
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 3;
    const auto parsed = readNames(Path(argv[1]));
    unsigned found = 0;
    for (const auto& item : Items) {
        const auto it = parsed.find(item.text);
        if (it != parsed.end() && !it->second.empty()) ++found;
    }
    std::cout << "DBS rows " << parsed.size() << ", named item IDs " << found << '\n';
    return found == std::size(Items) ? 0 : 1;
}
#else
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        plugin = module;
        DisableThreadLibraryCalls(module);
        if (HANDLE worker = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) CloseHandle(worker);
    }
    return TRUE;
}
#endif
