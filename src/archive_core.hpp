#pragma once

struct ArchiveStory {
    int scene, floor, entry, lineCount;
    bool playable;
    const wchar_t* title;
    std::array<unsigned, 153> readFlags;
};
constexpr ArchiveStory ArchiveStories[] = {
#include "archive_story.inc"
};
constexpr unsigned ArchiveItems = 1, ArchiveRecipes = 2, ArchiveFog = 4, ArchiveChests = 8;

std::atomic<unsigned> collectionRequest{0};
std::atomic<int> replayRequest{-1};
std::atomic<int> archiveResult{0};
std::atomic<unsigned> archiveItemCount{0}, archiveRecipeCount{0}, archiveChestCount{0};
std::atomic<bool> archiveReady{false};
uintptr_t archivePatchedRoom = 0;
int archiveTargetScene = -1;
bool archiveSawTarget = false;
constexpr uint32_t ArchiveRoomWait = 0xb862, ArchiveRoomStart = 0xb867;
constexpr size_t ArchiveRoomSpan = 204;
constexpr char ArchiveRoomHash[] = "687f4ec0a92e1bd6e8447c3c27677d6da74ad0b0514ef925f5346024a7da0e1e";
std::array<Byte, ArchiveRoomSpan> archiveOriginalRoom{};

std::array<Byte, ArchiveRoomSpan> makeReplay(const ArchiveStory& story) {
    std::array<Byte, ArchiveRoomSpan> code{};
    size_t cursor = 0;
    const auto u8 = [&](Byte value) { code.at(cursor++) = value; };
    const auto u32 = [&](uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) u8(Byte(value >> (8 * i)));
    };
    const auto push = [&](uint32_t type, uint32_t value) { u8(2); u32(type); u32(value); };

    // Emit the stock room's farcall form and re-enter the stock room initializer (the dialogue can free UI objects).
    u8(8);
    push(10, 5);
    push(20, 33);
    push(10, 40);
    push(10, story.entry);
    push(10, story.floor);
    push(10, 0);
    for (int i = 0; i < 4; ++i) push(10, INT_MAX);
    u8(0x30);
    u32(1);
    u32(9);
    for (int i = 0; i < 8; ++i) u32(10);
    u32(20);
    u32(0);
    u32(10);
    u8(3);
    u32(10);
    // Set E[10] so the original room initializer also rebuilds the party strip.
    u8(8);
    push(10, 29);
    push(10, UINT32_MAX);
    push(10, 10);
    push(10, 1);
    u8(0x20);
    u32(13);
    u32(10);
    u32(1);
    u8(0x10);
    u32(1);
    return code;
}

uintptr_t roomScript() {
    const auto interpreter = readWord(image + SceneVmRva);
    const auto directory = readWord(interpreter + 0x54);
    if (!directory || readWord(interpreter + 0x58) != directory + 153 * 84)
        return 0;
    const auto code = readWord(directory + 84 * 84 + 8);
    const auto end = readWord(directory + 84 * 84 + 12);
    if (!code || end < code + ArchiveRoomStart + ArchiveRoomSpan ||
        !accessible(code + ArchiveRoomStart, ArchiveRoomSpan, true))
        return 0;
    return code + ArchiveRoomStart;
}

bool finishCollection(const Vm& vm, const Banks& banks, unsigned mask) {
    auto* quantities = reinterpret_cast<Byte*>(vm.list(Quantity, 100));
    const auto* caps = reinterpret_cast<const Byte*>(vm.list(ItemCap, 100));
    const auto* equipped = reinterpret_cast<const Byte*>(vm.list(Equipped, 100));
    const auto* order = reinterpret_cast<const uint16_t*>(vm.list(ItemOrder, 200));
    const auto* count = vm.scalar(OrderCount);
    auto* recipe = reinterpret_cast<uint32_t*>(vm.list(119, 13));
    const auto* cost = vm.list(131, 400);
    const auto* material = reinterpret_cast<const uint16_t*>(vm.list(143, 200));
    const auto* needed = reinterpret_cast<const Byte*>(vm.list(144, 100));
    if ((mask & ArchiveItems) && (!quantities || !caps || !equipped || !order || !count ||
        *count < 0 || *count > int(ItemSlots) || !vm.list(Recent, 200) || !vm.list(NewItem, 50))) return false;
    if ((mask & ArchiveRecipes) && (!recipe || !cost || !material || !needed)) return false;
    if ((mask & (ArchiveFog | ArchiveChests)) && !accessible(banks.d, 8000, true)) return false;
    if (mask & ArchiveItems) {
        int newRows = 0;
        for (const auto& item : Items) {
            if (item.category == 3) continue;
            if (caps[item.id] != item.max || quantities[item.id] > caps[item.id] ||
                equipped[item.id] > caps[item.id]) return false;
            if (quantities[item.id] == 0 && std::find(order, order + *count, item.id) == order + *count)
                ++newRows;
        }
        if (*count + newRows > int(ItemSlots)) return false;
    }

    unsigned items = 0, recipes = 0, chests = 0;
    auto* d = reinterpret_cast<uint32_t*>(banks.d);
    for (const auto& item : Items) {
        if (item.category == 3) continue;
        const int id = item.id;
        if (mask & ArchiveItems) {
            if (quantities[id] < 1) setItem(vm, item, 1, false);
            items += quantities[id] > 0;
        }
        if ((mask & ArchiveRecipes) && cost[id] >= 0 && cost[id] < INT_MAX &&
            material[id] < ItemSlots && needed[id] > 0) {
            recipe[id / 32] |= 1u << (id % 32);
            ++recipes;
        }
    }
    if (mask & ArchiveFog) {
        for (unsigned bit = 29200; bit < 33600; ++bit)
            d[bit / 32] |= 1u << (bit % 32);
    }
    if (mask & ArchiveChests) {
        for (const auto& point : Points) {
            if (point.kind != 1 || point.flag < 0 || point.flag >= 800) continue;
            const unsigned field = 2200u + unsigned(point.flag);
            const unsigned shift = 16u * (field % 2);
            if (((d[field / 2] >> shift) & 65535u) == 0)
                d[field / 2] |= 1u << shift;
            ++chests;
        }
    }
    archiveItemCount = items;
    archiveRecipeCount = recipes;
    archiveChestCount = chests;
    return true;
}

bool archiveHasWork() {
    return archivePatchedRoom || collectionRequest.load() || replayRequest.load() >= 0;
}

bool archiveTick(const Frame& f, const Banks& banks, DWORD now) {
    if (!archiveProfile) return false;
    const bool roomIdle = f.scene == 84 && f.pc == ArchiveRoomWait;
    archiveReady = roomIdle;
    if (archivePatchedRoom) {
        archiveReady = false;
        if (f.scene == archiveTargetScene) archiveSawTarget = true;
        if (roomIdle && roomScript() == archivePatchedRoom) {
            std::memcpy(reinterpret_cast<void*>(archivePatchedRoom), archiveOriginalRoom.data(), archiveOriginalRoom.size());
            archivePatchedRoom = 0;
            archiveResult = archiveSawTarget ? 4 : -3;
        }
        return true;
    }
    if (!roomIdle) {
        const unsigned abandonedCollection = collectionRequest.exchange(0);
        const int abandonedReplay = replayRequest.exchange(-1);
        if (abandonedCollection || abandonedReplay >= 0) archiveResult = -1;
        return false;
    }

    const unsigned collect = collectionRequest.exchange(0);
    const int replay = replayRequest.exchange(-1);
    if (!collect && replay < 0) return false;
    Vm vm;
    const auto safeMenu = [&](unsigned id, int expected) {
        const auto* scalar = vm.scalar(id);
        return scalar && *scalar == expected;
    };
    if (!vm.locate() || !sane(vm) || !safeMenu(MenuOk, 0) || !safeMenu(MenuCancel, 0)) {
        archiveResult = -1;
        return false;
    }
    stop(Status::Off, f, now);
    publish();
    if (collect) {
        archiveResult = finishCollection(vm, banks, collect) ? 2 : -1;
        return true;
    }

    if (size_t(replay) >= std::size(ArchiveStories) || !ArchiveStories[replay].playable) {
        archiveResult = -2;
        return false;
    }
    const uintptr_t target = roomScript();
    if (!target || !hashMatchesBytes(reinterpret_cast<const Byte*>(target), ArchiveRoomSpan, ArchiveRoomHash)) {
        archiveResult = -2;
        return false;
    }
    const auto code = makeReplay(ArchiveStories[replay]);
    std::memcpy(archiveOriginalRoom.data(), reinterpret_cast<const void*>(target), archiveOriginalRoom.size());
    std::memcpy(reinterpret_cast<void*>(target), code.data(), code.size());
    archivePatchedRoom = target;
    archiveTargetScene = ArchiveStories[replay].scene;
    archiveSawTarget = false;
    archiveReady = false;
    archiveResult = 3;
    return true;
}
