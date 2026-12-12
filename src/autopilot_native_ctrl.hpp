
#pragma once

constexpr uintptr_t EngineReadKeyRva = 0x24cb60;
constexpr uintptr_t EngineCheckSkipRva = 0x235250;
constexpr uintptr_t NativeCtrlLatchOffset = 0x66ff5;
uintptr_t engineReadKey = 0, resumeDispatch = 0;
uintptr_t syntheticCtrlOwner = 0;
bool nativeCtrlAttempted = false, nativeCtrlInstalled = false;

void clearNativeCtrl() {
    if (!syntheticCtrlOwner) return;
    const auto latch = syntheticCtrlOwner + NativeCtrlLatchOffset;
    syntheticCtrlOwner = 0;
    if (accessible(latch, 1, true) && !(original(VK_CONTROL) & 0x8000))
        *reinterpret_cast<Byte*>(latch) = 0;
}

bool ctrlSession() {
    return armed && !sleepOnDialogue && !stopping && !focusPauseRequested && !requests &&
        isFocused() && questWindow() && !(original(int(toggleVk)) & 0x8000);
}
bool forwardIn(const Frame& f) {
    return (skipSystemPrompts && shortLine(f.scene, f.pc)) ||
        (fastForwardBattle && battle && lastBattleScene >= 0 &&
         (inWait(f.scene, f.pc, timedBattle) ||
          ((lastBattleScene == 109 || lastBattleScene == 23) && battleAudioWait(f.scene, f.pc)))) ||
        (skipSystemPrompts && (activePrompt == Prompt::Pickup || activePrompt == Prompt::GroundItem) &&
         samePickup(display.frame) && inWait(f.scene, f.pc, timedPopup));
}

bool __cdecl ctrlQuery(uintptr_t owner) {
    if (!nativeCtrlInstalled || GetCurrentThreadId() != mainThread || !ctrlSession()) {
        if (GetCurrentThreadId() == mainThread) clearNativeCtrl();
        return false;
    }
    Frame f = display.frame;
    f.scene = -1;
    f.pc = 0;
    readScene(f);
    if (!forwardIn(f) || !accessible(owner + NativeCtrlLatchOffset, 1, true)) {
        clearNativeCtrl();
        return false;
    }
    // Return Ctrl only to the native consumer. Never put it in the keyboard manager or Windows queue.
    if (original(VK_CONTROL) & 0x8000) return false;
    syntheticCtrlOwner = owner;
    const auto system = systemPrompt(f.scene, f.pc);
    if (system != Prompt::None && (loggedTextScene != f.scene || loggedTextPC != f.pc)) {
        wchar_t message[100]{};
        swprintf_s(message, L"系统短提示-已快进（Ctrl，%ls）", promptName(system));
        pushLog(message, f, GetTickCount());
        loggedTextScene = f.scene;
        loggedTextPC = f.pc;
    }
    return true;
}

void __cdecl guardNewCommand(unsigned opcode) {
    if (GetCurrentThreadId() != mainThread) return;
    constexpr unsigned TextWait = 0x0e, Choice = 0x4c;
    if (!syntheticCtrlOwner && (!armed || (opcode != TextWait && opcode != Choice))) return;
    Frame f = display.frame;
    f.scene = -1;
    f.pc = 0;
    readScene(f);
    // Check at VM command dispatch, before the first print, opening transition or selection can run.
    const bool allowed = ctrlSession() && opcode != Choice && forwardIn(f);
    if (!allowed) clearNativeCtrl();
    if (!allowed && armed && f.scene >= 0 && questWindow() &&
        (opcode == Choice || (opcode == TextWait && systemPrompt(f.scene, f.pc) == Prompt::None))) {
        pendingAction = Action::None;
        pulseKey = 0;
        fieldSince = 0;
        activePrompt = Prompt::None;
        promptSince = 0;
        if (!sleepOnDialogue) resuming = false;
        sleepOnDialogue = true;
        if (loggedTextScene != f.scene || loggedTextPC != f.pc) {
            pushLog(L"长对话／未识别文本或选项-已暂停", f, GetTickCount());
            loggedTextScene = f.scene;
            loggedTextPC = f.pc;
        }
        status(Status::WaitDialogue, f, GetTickCount());
        publish();
    }
}

__declspec(naked) void ctrlReadThunk() {
    __asm {
        pushfd
        pushad
        push ebx
        call ctrlQuery
        add esp, 4
        test al, al
        jnz held
        popad
        popfd
        jmp dword ptr [engineReadKey]
    held:
        popad
        popfd
        mov al, 1
        ret
    }
}

__declspec(naked) void commandDispatchThunk() {
    __asm {
        pushfd
        pushad
        push dword ptr [edi]
        call guardNewCommand
        add esp, 4
        popad
        popfd
        mov eax, [edi]
        cmp eax, 0BDh
        jmp dword ptr [resumeDispatch]
    }
}

unsigned char __cdecl scriptSkipThunk() {
    using CheckSkip = unsigned char (__cdecl*)();
    if (GetCurrentThreadId() == mainThread && nativeCtrlInstalled && ctrlSession()) {
        Frame f;
        readScene(f);
        if (skipSystemPrompts && (activePrompt == Prompt::Pickup || activePrompt == Prompt::GroundItem) &&
            samePickup(display.frame) && inWait(f.scene, f.pc, timedPopup)) return 1;
    }
    return reinterpret_cast<CheckSkip>(image + EngineCheckSkipRva)();
}

void finishTimedBattle(const Frame& f) {
    if (!ctrlSession() || lastBattleScene < 0) return;
    for (const auto& wait : timedBattle) {
        if (wait.scene == f.scene && wait.end == f.pc) {
            // Stock loops with no Ctrl branch still check their exit flag after disp.
            Vm vm;
            if (vm.locate()) {
                constexpr unsigned CounterExit = 0x61;
                if (auto* flags = vm.list(CounterExit, 20); flags && flags[19] == 0) flags[19] = 1;
            }
            return;
        }
    }
}

void installNativeCtrlOnce() {
    if (nativeCtrlAttempted) return;
    nativeCtrlAttempted = true;
    engineReadKey = image + EngineReadKeyRva;
    resumeDispatch = image + 0x151276;
    struct Patch {
        uintptr_t rva;
        std::array<Byte, 7> expected;
        unsigned count;
        Byte opcode;
        uintptr_t target;
    };
    const Patch patches[] = {
        {0x235ef4, {0xe8, 0x67, 0x6c, 0x01, 0x00}, 5, 0xe8, reinterpret_cast<uintptr_t>(ctrlReadThunk)},
        {0x238ad9, {0xe8, 0x82, 0x40, 0x01, 0x00}, 5, 0xe8, reinterpret_cast<uintptr_t>(ctrlReadThunk)},
        {0x15126f, {0x8b, 0x07, 0x3d, 0xbd, 0x00, 0x00, 0x00}, 7, 0xe9, reinterpret_cast<uintptr_t>(commandDispatchThunk)},
        {0x1702c1, {0xe8, 0x8a, 0x4f, 0x0c, 0x00}, 5, 0xe8, reinterpret_cast<uintptr_t>(scriptSkipThunk)},
    };
    for (const auto& patch : patches) {
        const auto ptr = reinterpret_cast<const void*>(image + patch.rva);
        if (!accessible(image + patch.rva, patch.count) ||
            std::memcmp(ptr, patch.expected.data(), patch.count) != 0) return;
    }
    unsigned applied = 0;
    DWORD saved[std::size(patches)]{};
    // Main-thread installation, inside the previously authenticated keyboard poll.
    for (const auto& patch : patches) {
        auto* ptr = reinterpret_cast<Byte*>(image + patch.rva);
        if (!VirtualProtect(ptr, patch.count, PAGE_EXECUTE_READWRITE, &saved[applied])) break;
        std::array<Byte, 7> bytes{patch.opcode, 0, 0, 0, 0, 0x90, 0x90};
        const uint32_t offset = uint32_t(patch.target - (image + patch.rva + 5));
        std::memcpy(bytes.data() + 1, &offset, sizeof(offset));
        std::memcpy(ptr, bytes.data(), patch.count);
        ++applied;
    }
    nativeCtrlInstalled = applied == std::size(patches);
    for (unsigned i = 0; i < applied; ++i) {
        const auto& patch = patches[i];
        auto* ptr = reinterpret_cast<Byte*>(image + patch.rva);
        if (!nativeCtrlInstalled) std::memcpy(ptr, patch.expected.data(), patch.count);
        DWORD ignore = 0;
        VirtualProtect(ptr, patch.count, saved[i], &ignore);
        FlushInstructionCache(GetCurrentProcess(), ptr, patch.count);
    }
}
