
#pragma once

enum class Prompt { None, Pickup, BlockedDoor, OpenedDoor, Barrier, ClearedBarrier, GroundItem };
struct WaitRange { int scene; uint32_t begin, end; };
constexpr WaitRange timedBattle[] = {
#include "autopilot_battle_waits.inc"
};
constexpr WaitRange timedPopup[] = {
    {55, 0x5fb0, 0x6248}, {55, 0x91d5, 0x948a}, {55, 0xed13, 0xefab}
};

template<size_t N>
bool inWait(int scene, uint32_t pc, const WaitRange (&ranges)[N]) {
    return std::any_of(std::begin(ranges), std::end(ranges), [&](const WaitRange& range) {
        return scene == range.scene && span(pc, range.begin, range.end);
    });
}

bool battleAudioWait(int scene, uint32_t pc) {
    // sys00_sys00 PCM helpers can also be used by stories. Their caller must be in battle.
    return scene == 23 && (span(pc, 0x6981, 0x6992) || span(pc, 0x6b35, 0x6b46) ||
        span(pc, 0x6d00, 0x6d11) || span(pc, 0x6eb4, 0x6ec5));
}

Prompt systemPrompt(int scene, uint32_t pc) {
    if (scene != 135) return Prompt::None;
    // One command family per z entry in sys60_dg00_map_tool01, with no selection commands.
    if (span(pc, 0x024e, 0x1017)) return Prompt::BlockedDoor;    // z10
    if (span(pc, 0x1265, 0x206d)) return Prompt::OpenedDoor;     // z11
    if (span(pc, 0x22bb, 0x29f6)) return Prompt::Barrier;        // z20
    if (span(pc, 0x2c83, 0x3a8b)) return Prompt::ClearedBarrier; // z21
    if (span(pc, 0x4554, 0x4f3c)) return Prompt::Pickup;         // z30
    if (span(pc, 0x6e2b, 0x7658)) return Prompt::GroundItem;     // z40
    return Prompt::None;
}
bool shortLine(int scene, uint32_t pc) {
    if (scene != 135) return false;
    constexpr uint32_t returns[] = {
        0xa3f, 0xadb, 0xb77, 0x1a95, 0x1b31, 0x1bcd, 0x255b,
        0x34b3, 0x354f, 0x35eb, 0x493f, 0x4a33, 0x7154
    };
    return std::any_of(std::begin(returns), std::end(returns), [pc](uint32_t end) {
        return span(pc, end - 0x11, end);
    });
}
const wchar_t* promptName(Prompt kind) {
    switch (kind) {
    case Prompt::Pickup: return L"宝箱／搜刮";
    case Prompt::BlockedDoor: return L"门／障碍无法通行";
    case Prompt::OpenedDoor: return L"门闩解除／障碍清除";
    case Prompt::Barrier: return L"结界阻挡";
    case Prompt::ClearedBarrier: return L"结界解除";
    case Prompt::GroundItem: return L"地面物品";
    default: return L"无";
    }
}
