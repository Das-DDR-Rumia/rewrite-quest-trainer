#define RQ_TRAINER_INSPECT
#define wmain rq_catalog_wmain
#include "rq_trainer.cpp"
#undef wmain

#include <stdexcept>

namespace {
struct Fixture {
    Vm vm;
    std::vector<Byte> property;
    std::map<unsigned, std::vector<Byte>> wrappers;
    std::map<unsigned, std::vector<Byte>> objects;
    std::map<unsigned, std::vector<int>> values;

    Fixture() : property(PropertyCount * PropertyStride) {
        vm.module = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        vm.table = reinterpret_cast<uintptr_t>(property.data());
    }
    static void put(Byte* location, uint32_t value) { std::memcpy(location, &value, 4); }
    int& scalar(unsigned id, int seed) {
        auto* record = property.data() + id * PropertyStride;
        put(record + 4, 10);
        put(record + 8, uint32_t(seed));
        return *vm.scalar(id);
    }
    int* list(unsigned id, unsigned size) {
        auto* record = property.data() + id * PropertyStride;
        put(record + 4, 11);
        auto& wrapper = wrappers[id];
        auto& object = objects[id];
        auto& data = values[id];
        wrapper.resize(12);
        object.resize(0xb8);
        data.resize(size);
        const auto first = reinterpret_cast<uintptr_t>(data.data());
        put(record + 0x160, reinterpret_cast<uintptr_t>(wrapper.data()));
        put(wrapper.data(), vm.module + ItemListVtableRva);
        put(wrapper.data() + 4, reinterpret_cast<uintptr_t>(object.data()));
        put(object.data(), vm.module + IntListVtableRva);
        put(object.data() + 0xa4, first);
        put(object.data() + 0xa8, first + size * 4);
        put(object.data() + 0xac, first + size * 4);
        put(object.data() + 0xb0, size);
        return vm.list(id, size);
    }
};

void require(bool pass, const char* description) {
    if (!pass) throw std::runtime_error(description);
}
} // namespace

int main() {
    try {
        Fixture f;
        auto* qty = reinterpret_cast<Byte*>(f.list(Quantity, 100));
        auto* eq = reinterpret_cast<Byte*>(f.list(Equipped, 100));
        auto* caps = reinterpret_cast<Byte*>(f.list(ItemCap, 100));
        auto* order = reinterpret_cast<uint16_t*>(f.list(ItemOrder, 200));
        auto* flags = reinterpret_cast<Byte*>(f.list(NewItem, 50));
        f.list(Recent, 200);
        int& rows = f.scalar(OrderCount, 0);
        require(qty && eq && caps && order && flags, "fixture VM array resolution");
        caps[0] = 99;
        caps[270] = 1;
        setItem(f.vm, *findItem(0), 10, true);
        setItem(f.vm, *findItem(0), 99, true);
        require(qty[0] == 99 && rows == 1 && order[0] == 0 && flags[0] == 1, "cap and sorted inventory index");
        eq[0] = 2;
        setItem(f.vm, *findItem(0), 0, false);
        require(qty[0] == 2, "equipped item floor");
        setItem(f.vm, *findItem(270), 1, true);
        require(qty[270] == 0 && rows == 1, "protected special item");
        auto* levels = f.list(Level, 10);
        auto* shown = f.list(DisplayLevel, 10);
        auto* exp = f.list(ExpLeft, 10);
        auto* thresholds = f.list(ExpTable, 100);
        levels[0] = 1;
        thresholds[2] = 35;
        setStat(f.vm, 0, 4, 2);
        require(levels[0] == 2 && shown[0] == 2 && exp[0] == 35, "level and next EXP");
        setStat(f.vm, 0, 5, 100);
        require(exp[0] == 35, "EXP upper bound");
        setStat(f.vm, 0, 4, 200);
        require(levels[0] == 99 && shown[0] == 99 && exp[0] == 0, "maximum level");
        auto* hp = f.list(Hp, 10);
        auto* maxHp = f.list(TotalStat, 10);
        auto* baseHp = f.list(BaseStat, 10);
        hp[0] = 45;
        maxHp[0] = 80;
        baseHp[0] = 75;
        setStat(f.vm, 0, 2, 40);
        require(hp[0] == 40 && maxHp[0] == 40 && baseHp[0] == 35, "max HP clamps current HP");
        std::cout << "Inventory bounds, protected IDs, level/EXP and HP checks passed.\n";
        namespace ap = autopilot;
        ap::Grid map;
        const ap::Position start{6, 0, 5, 5, 2};
        const int origin = start.cell(), next = origin + 1, beyond = origin + 2;
        constexpr uint32_t allWalls = 0xf00;
        map.terrain.fill(allWalls);
        map.terrain[origin] = allWalls & ~0x200u;
        map.terrain[next] = allWalls & ~(0x800u | 0x200u);
        map.terrain[beyond] = allWalls & ~0x800u;
        map.target[next] = ap::Target::Story;
        map.target[beyond] = ap::Target::Loot;
        auto goal = ap::route(map, start, true, false);
        require(goal.type == ap::Target::Story && goal.tile == next && goal.steps == 1,
            "an unplayed story cell stops routing to a farther loot cell");
        map.target[next] = ap::Target::None;
        goal = ap::route(map, start, true, false);
        require(goal.type == ap::Target::Loot && goal.tile == beyond && goal.steps == 2,
            "loot ahead of fog");
        map.terrain[origin] = allWalls | 2u | (0x200u << 12);
        require(ap::route(map, start, true, false).tile < 0, "locked door blocks the route");
        map.terrain[origin] = allWalls | (0x200u << 20);
        map.terrain[next] |= 0x800u;
        require(ap::pass(map, origin, next, 2) && !ap::pass(map, next, origin, 0), "one-way wall passage");
        map.terrain[origin] = allWalls | 2u;
        require(ap::pass(map, origin, next, 2), "unlocked door");
        map.points[next] = 5;
        require(ap::route(map, start, false, false).action == ap::Action::None,
            "stair automation defaults to stopping one tile away");
        require(ap::route(map, start, false, true).action == ap::Action::Forward, "ordinary down stair opt-in");
        ap::Grid room;
        room.terrain.fill(allWalls);
        const ap::Position stranded{7, 0, 2, 13, 3};
        const int here = stranded.cell(), west = here - 1, south = here + 20;
        room.terrain[here] = 0x1300;
        room.terrain[west] = 0x1901;
        room.terrain[south] = 0x1600;
        room.points[west] = 0x20d;
        room.points[south] = 0x209;
        require(ap::route(room, stranded, true, false).tile >= 0, "floor 7 exits blocked by marker filter");
        require(ap::scriptTarget({7, 2, 14, 443, 1}, 0x209, 0), "pickup marker type 4 tracked");
        require(ap::phaseFor(98, 0x20b61) == ap::Phase::Field &&
            ap::phaseFor(98, 0x20b62) != ap::Phase::Field &&
            ap::phaseFor(135, 0x493f) == ap::Phase::SystemPrompt &&
            ap::phaseFor(135, 0x1228) != ap::Phase::SystemPrompt &&
            ap::phaseFor(82, 0x3f30) == ap::Phase::Reward &&
            ap::phaseFor(82, 0x493f) == ap::Phase::BattleWait, "input allowlist");
        require(ap::shortLine(135, 0x493f) && ap::shortLine(135, 0xa3f) &&
            ap::shortLine(135, 0x1a95) && ap::shortLine(135, 0x7154),
            "audited short system lines");
        require(!ap::shortLine(0, 0x493f) && !ap::shortLine(135, 0x493f + 1) &&
            !ap::shortLine(135, 0x2c94) && !ap::shortLine(135, 0x71a0),
            "shared story and text transitions cannot receive Ctrl via a previous line");
        require(ap::inWait(82, 0x19a04, ap::timedBattle) &&
            !ap::inWait(82, 0x3f30, ap::timedBattle) &&
            !ap::inWait(59, 0x28e11, ap::timedBattle), "Ctrl never enters command or rewards menu");
        require(ap::battleAudioWait(23, 0x6b46) && !ap::battleAudioWait(23, 0x6b47),
            "the shared audio wait is identified by its command boundary");
        ap::EdgeFailures failed;
        require(failed.fail(here, 0) == 1 && !failed.blocks(here, 0) &&
            failed.fail(here, 0) == 2 && failed.blocks(here, 0) && !failed.blocks(west, 2),
            "watchdog bans only the twice-failed directed edge");
        require(ap::route(room, stranded, true, false, failed).tile == south, "watchdog replans via the other exit");
        auto& active = f.scalar(ap::MenuActive, 9999);
        auto& capture = f.scalar(ap::MenuCapture, -1);
        auto& ok = f.scalar(ap::MenuOk, 0);
        auto& cancel = f.scalar(ap::MenuCancel, 0);
        require(ap::commitMenu(f.vm, ap::Phase::Fight, 1) && active == 110 && ok == 1 && cancel == 0,
            "script consumes battle button 110 on the approved loop");
        ok = 0;
        active = 0;
        require(ap::commitMenu(f.vm, ap::Phase::Reward, 1) && cancel == 1 && ok == 0 && active == 0,
            "reward continues without opening a drop hotspot");
        cancel = 0;
        capture = 0;
        require(!ap::commitMenu(f.vm, ap::Phase::Reward, 1) && cancel == 0, "leave manual clicks alone");
        std::cout << "Autopilot route order, directed locks, stair opt-in and input gates passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
