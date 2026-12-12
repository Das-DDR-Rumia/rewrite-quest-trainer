#pragma once
#include <atomic>
#include <intrin.h>

namespace autopilot {

constexpr int Cells = 400, Side = 20;
constexpr unsigned HotkeyRequest = 1u;
constexpr unsigned UiToggleRequest = 2u;
constexpr uint32_t SceneVmRva = 0x6e9cb4;
constexpr uint32_t KeyIatRva = 0x61f500;
constexpr uint32_t KeyCallRva = 0x2c8ae3;
constexpr DWORD ProgressTimeout = 2400;
constexpr DWORD QuietDelay = 1500;

enum class Phase { Unknown, Field, Fight, BattleWait, Reward, SystemPrompt, Dialogue, Menu, Mechanism };
enum class Status { Off, Running, WaitDialogue, WaitFocus, WaitManual, BattleInput, TargetUnconfirmed, Unknown, Blocked, NoGoal, Stairs, Ready, Unavailable };
enum class Target { None, Loot, Story, Fog, Stairs };
enum class Action { None, TurnLeft, TurnRight, Forward, Attack, Reward };

struct Position {
    int floor = -1, area = -1, x = -1, y = -1, direction = -1;
    int cell() const { return y * Side + x; }
    bool valid() const {
        return floor >= 1 && floor <= 11 && area == 0 && x >= 0 && x < Side &&
            y >= 0 && y < Side && direction >= 0 && direction < 4;
    }
    bool operator==(const Position& b) const {
        return floor == b.floor && area == b.area && x == b.x && y == b.y && direction == b.direction;
    }
};
struct PointDef { int floor, x, y, flag, kind; };
constexpr PointDef Points[] = {
#include "autopilot_points.inc"
};
struct Frame {
    Position pos;
    Phase phase = Phase::Unknown;
    int scene = -1;
    uint32_t pc = 0;
    int actor = -1, hover = -1, capture = -1, attackSelected = -1;
    int battleEnabled = -1, menuOk = -1, menuCancel = -1;
    bool forwardDoors = false;
};
struct EdgeFailures {
    std::array<std::array<unsigned char, 4>, Cells> count{};
    bool blocks(int tile, int direction) const { return count[tile][direction] >= 2; }
    unsigned fail(int tile, int direction) {
        auto& n = count[tile][direction];
        if (n < 2) ++n;
        return n;
    }
    void succeeded(int tile, int direction) { count[tile][direction] = 0; }
};
struct Grid {
    std::array<uint32_t, Cells> terrain{}, points{};
    std::array<bool, Cells> explored{}, revisitWouldRepeat{};
    std::array<Target, Cells> target{};
    std::array<const PointDef*, Cells> pickups{};
    bool forwardDoors = true;
};
struct Objective {
    Target type = Target::None;
    int tile = -1, steps = 0;
    Action action = Action::None;
};

int pointType(uint32_t value) { return int((value & 254u) >> 1); }
bool isStair(uint32_t value) {
    const int type = pointType(value);
    return (value & 1u) && (type == 1 || type == 2 || type == 23);
}
bool scriptTarget(const PointDef& point, uint32_t live, unsigned progress) {
    if (!progress && (live & 1u)) {
        const int type = pointType(live);
        return point.kind == 1 ? type == 3 || type == 4 || type == 7 : type == 5 || type == 7;
    }
    return false;
}
int neighbor(int cell, int direction) {
    static constexpr int dx[] = {-1, 0, 1, 0}, dy[] = {0, 1, 0, -1};
    const int x = cell % Side + dx[direction], y = cell / Side + dy[direction];
    return x >= 0 && x < Side && y >= 0 && y < Side ? y * Side + x : -1;
}
bool throughMarker(const Grid& grid, int tile) {
    const auto marker = grid.points[tile];
    const int type = pointType(marker);
    return !grid.revisitWouldRepeat[tile] && (!(marker & 1u) || grid.target[tile] != Target::None ||
        type == 3 || type == 4 || type == 5 || type == 6 || type == 7);
}
bool pass(const Grid& grid, int from, int to, int direction, bool forward = true) {
    static constexpr uint32_t wall[] = {0x800, 0x400, 0x200, 0x100};
    const auto mask = wall[direction];
    const auto tile = grid.terrain[from];
    if (to < 0) return false;
    // Field movement uses the wall, unlocked door and directional passage bits from the origin.
    const bool openDoor = (tile & (mask >> 8)) && !(tile & (mask << 12));
    return !(tile & mask) || ((openDoor || (tile & (mask << 20))) && (!forward || grid.forwardDoors));
}

Objective route(const Grid& grid, Position start, bool explore, bool autoStairs, const EdgeFailures& edges = {}) {
    struct Node { int dist = -1, moves = 0; Action first = Action::None; };
    std::array<Node, Cells * 4> graph{};
    std::array<int, Cells * 4> queue{};
    const int origin = start.cell() * 4 + start.direction;
    graph[origin].dist = 0;
    int head = 0, tail = 1;
    queue[0] = origin;
    int bestRank = 100, bestDist = 100000;
    Objective best;
    const auto offer = [&](Target type, int tile, int rank, const Node& node) {
        if (rank < bestRank || (rank == bestRank && node.dist < bestDist)) {
            bestRank = rank;
            bestDist = node.dist;
            best = {type, tile, node.moves, node.first};
        }
    };
    while (head < tail) {
        const int state = queue[head++], cell = state / 4, direction = state % 4;
        const auto now = graph[state];
        const bool firstTile = cell == start.cell();
        if (!firstTile && grid.target[cell] != Target::None) {
            offer(grid.target[cell], cell, grid.target[cell] == Target::Loot ? 0 : 1, now);
            continue;
        }
        if (!firstTile && explore && !grid.explored[cell]) offer(Target::Fog, cell, 2, now);
        const auto push = [&](int next, Action move) {
            if (graph[next].dist >= 0) return;
            graph[next] = {now.dist + 1, now.moves + int(move == Action::Forward),
                           now.first == Action::None ? move : now.first};
            queue[tail++] = next;
        };
        push(cell * 4 + ((direction + 3) & 3), Action::TurnLeft);
        push(cell * 4 + ((direction + 1) & 3), Action::TurnRight);
        const int next = neighbor(cell, direction);
        if (edges.blocks(cell, direction) || !pass(grid, cell, next, direction)) continue;
        if (isStair(grid.points[next])) {
            const auto type = pointType(grid.points[next]);
            const bool descend = type == 2 && start.floor < 10;
            if (autoStairs && descend) {
                offer(Target::Stairs, next, 3, {now.dist + 1, now.moves + 1,
                    now.first == Action::None ? Action::Forward : now.first});
            } else {
                offer(Target::Stairs, next, descend ? 3 : 4, now);
            }
            continue;
        }
        // Pickup and encounter markers describe events on a traversable tile.
        if (!throughMarker(grid, next)) continue;
        push(next * 4 + direction, Action::Forward);
    }
    return best;
}

struct LogRow { DWORD ms = 0; wchar_t text[230]{}; };
struct Display {
    Status status = Status::Off;
    Frame frame;
    Objective goal;
    unsigned explored = 0, serial = 0;
    std::array<LogRow, 10> log{};
};
std::atomic<unsigned> requests{0};
std::atomic<bool> exploreAll{true}, autoResume{true}, useStairs{false}, battle{true};
std::atomic<bool> fastForwardBattle{true}, skipSystemPrompts{true};
std::atomic<bool> installed{false}, focusPauseRequested{false}, stopping{false};
unsigned toggleVk = VK_F9;
DWORD mainThread = 0;
uintptr_t image = 0;
using KeyFn = SHORT (WINAPI*)(int);
KeyFn original = nullptr;
SRWLOCK displayLock = SRWLOCK_INIT;
Display published;
Display display;
bool armed = false;
bool wasToggle = false;
bool sleepOnDialogue = false;
DWORD fieldSince = 0;
DWORD lastScan = 0;
Status reason = Status::Off;
Frame sentFrom;
Action pendingAction = Action::None;
DWORD sentAt = 0;
int lastBattleScene = -1;
DWORD battleGateSince = 0;
Phase lastBattlePhase = Phase::Unknown;
EdgeFailures failedEdges;
int edgeFloor = -1, edgeArea = -1;
std::array<std::array<bool, Cells>, 12> visitedLoot{};
struct Pickup {
    const PointDef* point = nullptr;
    unsigned flagBefore = 0;
    uint32_t markerBefore = 0;

};
Pickup pickup;
int pulseKey = 0;
bool pulseDelivered = false;
Position arrival;
Target awaitingTarget = Target::None;
bool resuming = false;

const wchar_t* stateName(Status state) {
    switch (state) {
    case Status::Off: return L"关闭";
    case Status::Running: return L"运行中";
    case Status::WaitDialogue: return L"已暂停：等待手动推进对话";
    case Status::WaitFocus: return L"已暂停：窗口失焦，按热键继续";
    case Status::WaitManual: return L"已暂停：菜单或机关需要手动操作";
    case Status::BattleInput: return L"已暂停：战斗命令未开放或输入未获回执";
    case Status::TargetUnconfirmed: return L"已暂停：点位未确认触发，需手动检查";
    case Status::Unknown: return L"已暂停：未识别的状态";
    case Status::Blocked: return L"已暂停：动作无回执或遇到锁门";
    case Status::NoGoal: return L"已暂停：没有可达目标";
    case Status::Stairs: return L"已暂停：已到楼梯／传送点前";
    case Status::Ready: return L"已启用：等待安全的游戏状态";
    default: return L"不可用：键盘采样入口未通过校验";
    }
}
const wchar_t* targetName(Target id) {
    switch (id) {
    case Target::Loot: return L"宝箱／搜刮";
    case Target::Story: return L"剧情／事件";
    case Target::Fog: return L"未探索格";
    case Target::Stairs: return L"楼梯／传送点";
    default: return L"无";
    }
}
const wchar_t* actionName(Action id) {
    switch (id) {
    case Action::TurnLeft: return L"左转";
    case Action::TurnRight: return L"右转";
    case Action::Forward: return L"前进／开门";
    case Action::Attack: return L"全员普攻";
    case Action::Reward: return L"结算确认";
    default: return L"无";
    }
}

void pushLog(const wchar_t* event, const Frame& frame, DWORD now) {
    auto& row = display.log[display.serial++ % display.log.size()];
    row.ms = now;
    const auto& p = frame.pos;
    if (frame.phase == Phase::Fight || frame.phase == Phase::Reward) {
        swprintf_s(row.text, L"%ls | 层 %d 区 %d (%d,%d) 朝向 %d | 场景 %d PC %05X | 悬停 %d 捕获 %d E622=%d E660=%d OK=%d Cancel=%d",
            event, p.floor, p.area, p.x, p.y, p.direction, frame.scene, frame.pc,
            frame.hover, frame.capture, frame.attackSelected, frame.battleEnabled, frame.menuOk, frame.menuCancel);
        return;
    }
    swprintf_s(row.text, L"%ls | 层 %d 区 %d (%d,%d) 朝向 %d | 场景 %d PC %05X",
        event, p.floor, p.area, p.x, p.y, p.direction, frame.scene, frame.pc);
}
void status(Status value, const Frame& frame, DWORD now) {
    if (reason != value) pushLog(stateName(value), frame, now);
    reason = value;
    display.status = value;
}
void publish() {
    if (!TryAcquireSRWLockExclusive(&displayLock)) return;
    published = display;
    ReleaseSRWLockExclusive(&displayLock);
}
Display current() {
    AcquireSRWLockShared(&displayLock);
    const Display copy = published;
    ReleaseSRWLockShared(&displayLock);
    return copy;
}

bool span(uint32_t at, uint32_t first, uint32_t end) { return first <= at && at <= end; }
#include "autopilot_waits.hpp"

Prompt activePrompt = Prompt::None;
DWORD promptSince = 0;
int loggedTextScene = -1;
uint32_t loggedTextPC = 0;


constexpr unsigned MenuActive = 87, MenuCapture = 89, MenuOk = 91, MenuCancel = 92;
constexpr int AttackButton = 110;

bool commitMenu(const Vm& vm, Phase phase, int battleEnabled) {
    auto* active = vm.scalar(MenuActive);
    const auto* capture = vm.scalar(MenuCapture);
    auto* ok = vm.scalar(MenuOk);
    auto* cancel = vm.scalar(MenuCancel);
    if (!active || !capture || !ok || !cancel || *capture != -1 || *ok != 0 || *cancel != 0)
        return false;
    if (phase == Phase::Fight && battleEnabled == 1) {
        // The frame loop consumes active/ok immediately after disp, as with releasing menu button 110.
        *active = AttackButton;
        *ok = 1;
        return true;
    }
    if (phase == Phase::Reward) {
        // The victory panel's ordinary continue path uses cancel; item hotspots use ok.
        *cancel = 1;
        return true;
    }
    return false;
}

bool dialogueWait(int scene, uint32_t pc) {
    static constexpr uint32_t waits[] = {
#include "autopilot_dialogue.inc"
    };
    return scene >= 0 && scene < 153 && pc < (1u << 24) &&
        std::binary_search(std::begin(waits), std::end(waits), (uint32_t(scene) << 24) | pc);
}

Phase phaseFor(int scene, uint32_t pc) {
    if (systemPrompt(scene, pc) != Prompt::None) return Phase::SystemPrompt;
    if (dialogueWait(scene, pc)) return Phase::Dialogue;
    if (scene == 98 && (span(pc, 0x20b2b, 0x20b3c) || span(pc, 0x20b50, 0x20b61))) return Phase::Field;
    if (scene == 59 && (span(pc, 0x28ddb, 0x28dec) || span(pc, 0x28e00, 0x28e11))) return Phase::Fight;
    if (scene == 82 && (span(pc, 0x3efa, 0x3f0b) || span(pc, 0x3f1f, 0x3f30))) return Phase::Reward;
    if (scene == 82 || scene == 59 || (scene >= 60 && scene <= 84)) return Phase::BattleWait;
    if (scene == 0 || (scene >= 9 && scene <= 20)) return Phase::Dialogue;
    if (scene == 55 || scene == 56 || scene == 102) return Phase::Mechanism;
    if (scene >= 85 && scene <= 96) return Phase::Menu;
    return Phase::Unknown;
}

struct Banks {
    uintptr_t d = 0, e = 0, c = 0, g = 0;
    uint32_t read(uintptr_t bank, int index) const { return readWord(bank + unsigned(index) * 4); }
};
bool bank(uintptr_t owner, unsigned offset, uintptr_t& out) {
    const uintptr_t data = readWord(owner + offset);
    if (!data || readWord(owner + offset + 4) != data + 8000 ||
        readWord(owner + offset + 12) != 2000 || !accessible(data, 8000)) return false;
    out = data;
    return true;
}
void readScene(Frame& out) {
    const uintptr_t interpreter = readWord(image + SceneVmRva);
    if (!interpreter) return;
    const uintptr_t first = readWord(interpreter + 0x54);
    const uintptr_t last = readWord(interpreter + 0x58);
    const uintptr_t at = readWord(interpreter + 0x60);
    const uintptr_t tag = readWord(interpreter + 0x64);
    if (!first || last != first + 153 * 84 || !at || !accessible(first, 153 * 84)) return;
    const auto match = [&](unsigned i) {
        const uintptr_t start = readWord(first + i * 84 + 8);
        const uintptr_t end = readWord(first + i * 84 + 12);
        if (!start || at < start || at >= end) return false;
        out.scene = int(i); out.pc = unsigned(at - start); return true;
    };
    if (tag >= 153 || !match(unsigned(tag))) {
        // IP can point into a called helper rather than the last recorded scene.
        for (unsigned i = 0; i < 153; ++i)
            if (match(i)) break;
    }
}
Frame frame(Banks& banks) {
    Frame out;
    const uintptr_t owner = readWord(image + EngineOwnerRva);
    if (!owner || !questWindow() || !bank(owner, 0x80394, banks.d) ||
        !bank(owner, 0x802dc, banks.c)) return out;
    bank(owner, 0x8044c, banks.e);
    if (bank(owner, 0x80674, banks.g)) out.forwardDoors = banks.read(banks.g, 1360) == 1;
    auto value = [&](int i) { return int(banks.read(banks.d, i)); };
    out.pos = {value(0), value(10), value(20), value(21), value(30)};
    readScene(out);
    out.phase = phaseFor(out.scene, out.pc);
    if (out.phase != Phase::SystemPrompt && banks.read(banks.c, 700) != 0) {
        out.phase = Phase::Dialogue;
    }
    if (out.phase == Phase::Field && (value(1790) || value(1792) || value(1760) ||
                                     value(1761) || value(1762) || value(1763)))
        out.phase = Phase::Mechanism;
    if (out.phase == Phase::Fight || out.phase == Phase::Reward) {
        Vm vm;
        if (vm.locate()) {
            const auto load = [&](unsigned id) {
                const auto* ptr = vm.scalar(id);
                return ptr ? *ptr : -1;
            };
            out.hover = load(MenuActive);
            out.capture = load(MenuCapture);
            out.menuOk = load(MenuOk);
            out.menuCancel = load(MenuCancel);
        }
        if (banks.e) {
            out.actor = int(banks.read(banks.e, 531));
            out.attackSelected = int(banks.read(banks.e, 622));
            out.battleEnabled = int(banks.read(banks.e, 660));
        }
    }
    return out;
}

unsigned pointFlag(const Banks& banks, const PointDef& point) {
    const unsigned packed = 2200u + unsigned(point.flag);
    return (banks.read(banks.d, packed / 2) >> ((packed % 2) * 16)) & 0xffffu;
}

Grid grid(const Banks& banks, const Frame& frame) {
    const auto& pos = frame.pos;
    Grid result;
    result.forwardDoors = frame.forwardDoors;
    const auto* source = reinterpret_cast<const uint32_t*>(banks.d);
    std::copy_n(source + 100, Cells, result.terrain.begin());
    std::copy_n(source + 500, Cells, result.points.begin());
    const unsigned base = 28800u + 400u * unsigned(pos.floor + pos.area);
    for (int i = 0; i < Cells; ++i) {
        const unsigned bit = base + unsigned(i);
        result.explored[i] = ((source[bit / 32] >> (bit % 32)) & 1u) != 0;
    }
    for (const auto& point : Points) {
        if (point.floor != pos.floor) continue;
        const int i = point.y * Side + point.x;
        if (point.kind == 1) result.pickups[i] = &point;
        const bool actionable = scriptTarget(point, result.points[i], pointFlag(banks, point));
        if (point.kind == 1 && visitedLoot[pos.floor][i]) {
            result.revisitWouldRepeat[i] |= actionable;
            continue;
        }
        if (actionable)
            result.target[i] = point.kind == 1 ? Target::Loot : Target::Story;
    }
    return result;
}

bool isFocused() {
    return gameWindow && GetForegroundWindow() == gameWindow && GetActiveWindow() == gameWindow &&
        IsWindowEnabled(gameWindow) && !IsIconic(gameWindow);
}
bool samePickup(const Frame& f) {
    return pickup.point && f.pos.valid() && f.pos.floor == pickup.point->floor &&
        f.pos.x == pickup.point->x && f.pos.y == pickup.point->y;
}
#include "autopilot_native_ctrl.hpp"

void finishPickup(const Banks& banks, const Frame& f, DWORD now) {
    if (samePickup(f)) {
        const auto& p = *pickup.point;
        const auto markerAfter = banks.read(banks.d, 500 + f.pos.cell());
        const auto flagAfter = pointFlag(banks, p);
        wchar_t message[120]{};
        swprintf_s(message, L"拾取点 D.bit16[%u] %u→%u，D[%u] %08X→%08X",
            2200u + unsigned(p.flag), pickup.flagBefore, flagAfter,
            unsigned(500 + f.pos.cell()), pickup.markerBefore, markerAfter);
        pushLog(message, f, now);
        visitedLoot[f.pos.floor][f.pos.cell()] = true;
    }
    pickup = {};
}
void logEdges(const Grid& grid, const EdgeFailures& failures, const Frame& f, DWORD now) {
    const int cell = f.pos.cell();
    const auto v = grid.terrain[cell];
    wchar_t message[167]{};
    swprintf_s(message, L"建图 D[%d]=%08X 墙=%X 门=%X 锁=%X 单向=%X G1360=%d（位序西南东北）｜失败 西%u 南%u 东%u 北%u",
        100 + cell, v, (v >> 8) & 15u, v & 15u, (v >> 20) & 15u, (v >> 28) & 15u,
        int(grid.forwardDoors), unsigned(failures.count[cell][0]), unsigned(failures.count[cell][1]),
        unsigned(failures.count[cell][2]), unsigned(failures.count[cell][3]));
    pushLog(message, f, now);
}
void logBattleState(const Frame& f, DWORD now) {
    const wchar_t* label = f.phase == Phase::Fight ? L"战斗子状态：指令菜单" :
        f.phase == Phase::Reward ? L"战斗子状态：奖励确认等待" :
        f.scene == 82 ? L"战斗子状态：掉落／升级动画等待" :
        f.phase == Phase::BattleWait ? L"战斗子状态：战斗演出等待" : L"战斗子状态：返回迷宫";
    if (f.phase == Phase::Fight || f.phase == Phase::Reward || f.phase == Phase::BattleWait ||
        (f.phase == Phase::Field && lastBattleScene >= 0)) {
        if (f.phase != lastBattlePhase || (f.scene == 82) != (lastBattleScene == 82)) {
            pushLog(label, f, now);
            battleGateSince = now;
        }
        lastBattlePhase = f.phase;
        lastBattleScene = f.phase == Phase::Field ? -1 : f.scene;
    }
}

void stop(Status why, const Frame& f, DWORD now) {
    armed = false;
    fieldSince = 0;
    sleepOnDialogue = false;
    resuming = false;
    awaitingTarget = Target::None;
    clearNativeCtrl();
    activePrompt = Prompt::None;
    promptSince = 0;
    pendingAction = Action::None;
    pulseKey = 0;
    status(why, f, now);
}
void send(Action action, const Frame& f, DWORD now) {
    pendingAction = action;
    sentFrom = f;
    sentAt = now;
    pulseDelivered = false;
    pulseKey = action == Action::TurnLeft ? VK_LEFT : action == Action::TurnRight ? VK_RIGHT :
               action == Action::Forward ? VK_UP : 0;
    pushLog(actionName(action), f, now);
}

#include "archive_core.hpp"

void sample() {
    const DWORD now = GetTickCount();
    installNativeCtrlOnce();
    // The previous sample's synthetic key is always released at the next scan.
    pulseKey = 0;
    auto req = requests.exchange(0);
    const bool focus = isFocused();
    const bool key = focus && (original(int(toggleVk)) & 0x8000) != 0;
    if (key && !wasToggle) req |= HotkeyRequest;
    wasToggle = key;
    if (!armed && !req && !archiveHasWork() && DWORD(now - lastScan) < 90) return;
    lastScan = now;
    Banks banks;
    auto f = frame(banks);
    if (archiveTick(f, banks, now)) return;
    const bool combatAnimation = f.scene == 57 && span(f.pc, 0x26f6b, 0x26fa1);
    const bool audioOrLevel = (f.scene >= 109 && f.scene <= 117) || f.scene == 119 || battleAudioWait(f.scene, f.pc);
    if (f.phase == Phase::Unknown && lastBattleScene >= 0 && (combatAnimation || audioOrLevel))
        f.phase = Phase::BattleWait;
    display.frame = f;
    if (!armed && f.pos.valid() && banks.d) {
        const unsigned first = 28800u + 400u * unsigned(f.pos.floor + f.pos.area);
        display.explored = 0;
        const auto* values = reinterpret_cast<const uint32_t*>(banks.d);
        for (unsigned i = first; i < first + Cells; ++i)
            display.explored += (values[i / 32] >> (i % 32)) & 1u;
    }
    if (req) {
        const bool manualDialogueResume = sleepOnDialogue && !autoResume && !resuming &&
            f.phase == Phase::Field && f.pos.valid();
        if (armed && !manualDialogueResume) {
            stop(Status::Off, f, now);
            display.goal = {};
            publish();
            return;
        }
        // Acknowledge a paused dialogue explicitly without issuing a key here.
        armed = true;
        resuming = sleepOnDialogue || reason == Status::WaitDialogue;
        sleepOnDialogue = resuming;
        fieldSince = 0;
        pendingAction = Action::None;
        lastBattleScene = -1;
        lastBattlePhase = Phase::Unknown;
        if (!resuming) status(Status::Ready, f, now);
    }
    if ((focusPauseRequested.exchange(false) || !focus) && armed) {
        // A UI button can arm while the trainer is in the foreground.
        if (!(req & UiToggleRequest) && !(reason == Status::Ready && !focus && GetForegroundWindow() != nullptr &&
              GetWindow(GetForegroundWindow(), GW_OWNER) == gameWindow))
            stop(Status::WaitFocus, f, now);
        publish();
        return;
    }
    if (!armed) { publish(); return; }
    logBattleState(f, now);
    const auto system = systemPrompt(f.scene, f.pc);
    const bool pickupFollowup = samePickup(f) && activePrompt != Prompt::None &&
        (f.scene == 55 || (f.scene >= 109 && f.scene <= 117));
    const bool novelText = f.scene != loggedTextScene || f.pc != loggedTextPC;
    if (f.phase == Phase::SystemPrompt || pickupFollowup) {
        if (!skipSystemPrompts || !nativeCtrlInstalled) {
            f.phase = Phase::Dialogue;
        } else if (!sleepOnDialogue) {
            if (!promptSince) promptSince = now;
            if (system != Prompt::None) activePrompt = system;
            if (!samePickup(f) && (system == Prompt::Pickup || system == Prompt::GroundItem)) {
                for (const auto& point : Points) {
                    if (point.kind == 1 && f.pos.valid() && point.floor == f.pos.floor &&
                        point.x == f.pos.x && point.y == f.pos.y) {
                        pickup = {&point, pointFlag(banks, point), banks.read(banks.d, 500 + f.pos.cell())};
                        break;
                    }
                }
            }
            if (DWORD(now - promptSince) >= 8000) {
                stop(Status::Blocked, f, now);
            }
            publish();
            return;
        }
    }
    if (f.phase == Phase::Dialogue) {
        clearNativeCtrl();
        activePrompt = Prompt::None;
        promptSince = 0;
        if (novelText || !sleepOnDialogue) {
            pushLog(system == Prompt::None ? L"长对话／未识别文本或选项-已暂停" :
                L"系统短提示-手动推进（快进关闭或不可用）", f, now);
            loggedTextScene = f.scene;
            loggedTextPC = f.pc;
        }
        pendingAction = Action::None;
        fieldSince = 0;
        if (!sleepOnDialogue) resuming = false;
        sleepOnDialogue = true;
        status(Status::WaitDialogue, f, now);
        publish();
        return;
    }
    if (sleepOnDialogue) {
        if (f.phase != Phase::Field || !f.pos.valid()) fieldSince = 0;
        else if (!fieldSince) fieldSince = now;
        else if ((autoResume || resuming) && DWORD(now - fieldSince) >= QuietDelay) {
            sleepOnDialogue = false;
            resuming = false;
            status(Status::Running, f, now);
        }
        if (sleepOnDialogue) { publish(); return; }
    }
    if ((f.phase == Phase::Unknown && f.scene >= 0 && f.scene != 98 && f.scene != 97 &&
         !(f.scene >= 99 && f.scene <= 101) && !(f.scene >= 120 && f.scene <= 132)) ||
        f.phase == Phase::Mechanism || f.phase == Phase::Menu || !f.pos.valid()) {
        stop(f.phase == Phase::Menu || f.phase == Phase::Mechanism ? Status::WaitManual : Status::Unknown, f, now);
        publish();
        return;
    }
    if (pendingAction != Action::None) {
        const bool moved = !(f.pos == sentFrom.pos);
        const bool battleCommandChanged = f.scene != sentFrom.scene || f.phase != sentFrom.phase ||
            (pendingAction == Action::Attack && f.actor != sentFrom.actor);
        const bool boardAction = pendingAction == Action::Attack || pendingAction == Action::Reward;
        const bool settled = boardAction ? battleCommandChanged :
            (moved && (f.phase == Phase::Field || f.phase == Phase::Fight ||
                f.phase == Phase::BattleWait || f.phase == Phase::Reward));
        if (settled) {
            if (pendingAction == Action::Forward)
                failedEdges.succeeded(sentFrom.pos.cell(), sentFrom.pos.direction);
            pendingAction = Action::None;
            publish();
            return;
        }
        if (DWORD(now - sentAt) <= ProgressTimeout) return;
        if (pendingAction == Action::Forward && f.phase == Phase::Field && !moved && pulseDelivered) {
            const auto count = failedEdges.fail(f.pos.cell(), f.pos.direction);
            const auto map = grid(banks, f);
            pushLog(count == 1 ? L"移动未回执，重试这条边" : L"两次移动未回执，屏蔽有向边并重算路线", f, now);
            logEdges(map, failedEdges, f, now);
            pendingAction = Action::None;
            pickup = {};
            awaitingTarget = Target::None;
        } else {
            stop(boardAction ? Status::BattleInput : Status::Blocked, f, now);
        }
        publish();
        return;
    }
    if (f.phase == Phase::BattleWait) {
        if (nativeCtrlInstalled && fastForwardBattle && battle) finishTimedBattle(f);
        status(Status::Running, f, now);
        publish();
        return;
    }
    if (f.phase == Phase::Fight || f.phase == Phase::Reward) {
        if (!battle) {
            stop(Status::WaitManual, f, now);
        } else if ((f.phase == Phase::Fight && f.pc == 0x28e11) ||
                   (f.phase == Phase::Reward && f.pc == 0x3f30)) {
            Vm vm;
            if (vm.locate() && commitMenu(vm, f.phase, f.battleEnabled)) {
                status(Status::Running, f, now);
                send(f.phase == Phase::Fight ? Action::Attack : Action::Reward, f, now);
            } else if (DWORD(now - battleGateSince) >= ProgressTimeout) {
                stop(Status::BattleInput, f, now);
            }
        }
        publish();
        return;
    }
    if (f.phase != Phase::Field) {
        // Known movement helpers may be observed between frames. They never receive a key.
        if (!fieldSince) fieldSince = now;
        if (DWORD(now - fieldSince) >= ProgressTimeout) {
            stop(Status::Unknown, f, now);
            publish();
        }
        return;
    }
    clearNativeCtrl();
    if (promptSince) {
        pushLog(L"系统短提示已返回迷宫", f, now);
        promptSince = 0;
        activePrompt = Prompt::None;
    }
    loggedTextScene = -1;
    fieldSince = 0;
    if (edgeFloor != f.pos.floor || edgeArea != f.pos.area) {
        failedEdges = {};
        edgeFloor = f.pos.floor;
        edgeArea = f.pos.area;
    }
    if (pickup.point) finishPickup(banks, f, now);
    const auto currentGrid = grid(banks, f);
    display.explored = unsigned(std::count(currentGrid.explored.begin(), currentGrid.explored.end(), true));
    if (awaitingTarget != Target::None) {
        const bool reached = f.pos == arrival;
        if (reached && currentGrid.target[f.pos.cell()] == awaitingTarget) {
            stop(Status::TargetUnconfirmed, f, now);
            publish();
            return;
        }
        if (reached) pushLog(L"点位标记已更新", f, now);
        awaitingTarget = Target::None;
    }
    display.goal = route(currentGrid, f.pos, exploreAll, useStairs, failedEdges);
    if (display.goal.action == Action::None) {
        if (display.goal.type == Target::None) logEdges(currentGrid, failedEdges, f, now);
        stop(display.goal.type == Target::Stairs ? Status::Stairs : Status::NoGoal, f, now);
    } else {
        status(Status::Running, f, now);
        if (display.goal.action == Action::Forward) {
            const int next = neighbor(f.pos.cell(), f.pos.direction);
            if (next >= 0 && currentGrid.target[next] == Target::Loot && currentGrid.pickups[next]) {
                const auto* point = currentGrid.pickups[next];
                pickup = {point, pointFlag(banks, *point), currentGrid.points[next]};
            } else if (next >= 0 && currentGrid.target[next] == Target::Story) {
                arrival = f.pos;
                arrival.x = next % Side;
                arrival.y = next / Side;
                awaitingTarget = Target::Story;
            }
        }
        send(display.goal.action, f, now);
    }
    publish();
}

__declspec(noinline) SHORT WINAPI keyboard(int key) {
    const auto actual = original(key);
    if (stopping || reinterpret_cast<uintptr_t>(_ReturnAddress()) != image + KeyCallRva ||
        GetCurrentThreadId() != mainThread) return actual;
    if (key == 0) sample();
    if (key > 0 && pulseKey == key && !pulseDelivered && isFocused()) {
        // Physical Shift can change movement into strafe. Leave that frame to the player.
        if ((original(VK_SHIFT) | original(VK_CONTROL) | original(VK_MENU)) & 0x8000)
            return actual;
        if (original(int(toggleVk)) & 0x8000 && !wasToggle) return actual;
        pulseDelivered = true;
        return SHORT(static_cast<unsigned short>(actual) | 0x8000u);
    }
    return actual;
}

bool install(DWORD thread) {
    constexpr Byte loop[]{0x56, 0xff, 0xd3, 0x66, 0x85, 0xc7, 0x0f, 0x97, 0xc0};
    image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    mainThread = thread;
    if (!compatible || !thread || !accessible(image + KeyCallRva - 3, sizeof(loop)) ||
        std::memcmp(reinterpret_cast<void*>(image + KeyCallRva - 3), loop, sizeof(loop)) != 0 ||
        readWord(image + 0x2c8ad0) != image + KeyIatRva) return false;
    // A single owner for this import. Existing QoL builds already check the same original slot.
    const HMODULE user = GetModuleHandleW(L"user32.dll");
    if (!user) return false;
    const FARPROC proc = GetProcAddress(user, "GetKeyState");
    std::memcpy(&original, &proc, sizeof(original));
    auto* slot = reinterpret_cast<void* volatile*>(image + KeyIatRva);
    if (!original || *slot != reinterpret_cast<void*>(original)) return false;
    DWORD protection = 0;
    if (!VirtualProtect(const_cast<void**>(slot), sizeof(void*), PAGE_READWRITE, &protection)) return false;
    const void* old = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(keyboard),
                                                       reinterpret_cast<void*>(original));
    DWORD discard = 0;
    VirtualProtect(const_cast<void**>(slot), sizeof(void*), protection, &discard);
    installed = old == reinterpret_cast<void*>(original);
    return installed;
}

} // namespace autopilot
