#pragma once

HWND collectionText = nullptr, replayText = nullptr;
HANDLE archiveWorker = nullptr;
int archiveWorkerAction = 0;
bool archiveLaunchNext = false;
std::array<std::string, 11> archiveFlags{};
int archiveReadTotal = -1;
constexpr int CollectPage = 3, StoryPage = 4;
constexpr wchar_t ArchiveExe[] = L"SiglusEngine_RQArchive.exe";
Path archivePython() {
    const Path settings = pluginDir / L"rq_trainer.ini";
    wchar_t value[32768]{};
    GetPrivateProfileStringW(L"Archive", L"PythonExecutable", L"", value,
        DWORD(std::size(value)), settings.c_str());
    if (value[0]) return Path(value);
    for (const auto* candidate : {L"pyw.exe", L"pythonw.exe", L"python.exe"}) {
        DWORD length = SearchPathW(nullptr, candidate, nullptr, DWORD(std::size(value)), value, nullptr);
        if (length && length < std::size(value)) return Path(value);
    }
    return {};
}

bool archiveRunning() {
    const HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (processes == INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W process{};
    process.dwSize = sizeof(process);
    bool found = false;
    if (Process32FirstW(processes, &process)) {
        do {
            if (!_wcsicmp(process.szExeFile, ArchiveExe)) {
                found = true;
                break;
            }
        } while (Process32NextW(processes, &process));
    }
    CloseHandle(processes);
    return found;
}

std::wstring quoted(const Path& path) { return L"\"" + path.wstring() + L"\""; }

bool launchArchive() {
    if (archiveRunning()) return false;
    const Path exe = pluginDir / ArchiveExe;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    auto cli = quoted(exe);
    if (!CreateProcessW(exe.c_str(), cli.data(), nullptr, nullptr, FALSE, 0,
        nullptr, pluginDir.c_str(), &startup, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

bool startArchiveWorker(const wchar_t* action, int kind, int mask = 0, bool launch = false) {
    if (archiveWorker || (kind != 3 && archiveRunning())) return false;
    const Path script = pluginDir / L"_rq_trainer" / L"archive_save.py";
    const Path python = archivePython();
    if (python.empty()) return false;
    auto cli = quoted(python);
    if (!_wcsicmp(python.filename().c_str(), L"pyw.exe")) cli += L" -3";
    cli += L" -B " + quoted(script) + L" " + action + L" " +
        std::to_wstring(mask);
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(python.c_str(), cli.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, pluginDir.c_str(), &startup, &process)) return false;
    CloseHandle(process.hThread);
    archiveWorker = process.hProcess;
    archiveWorkerAction = kind;
    archiveLaunchNext = launch;
    return true;
}

int storyUnread(const autopilot::ArchiveStory& story) {
    const auto& flags = archiveFlags[story.floor - 1];
    int remaining = 0;
    for (int i = 0; i < story.lineCount; ++i) {
        const auto id = story.readFlags[i];
        remaining += id >= flags.size() || flags[id] != '1';
    }
    return remaining;
}

int archiveSelection() {
    return int(SendMessageW(controls.at(StoryList), LB_GETCURSEL, 0, 0));
}

void showArchiveStories() {
    std::ifstream file(pluginDir / L"_rq_trainer" / L"archive_read_flags.txt");
    auto flags = archiveFlags;
    for (auto& row : flags) {
        if (!std::getline(file, row) || row.empty() || row.find_first_not_of("01\r") != std::string::npos) {
            flags = {};
            break;
        }
    }
    if (flags == archiveFlags && archiveReadTotal >= 0) return;
    archiveFlags = std::move(flags);
    const HWND list = controls.at(StoryList);
    const int before = archiveSelection();
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    const bool haveReadFlags = !archiveFlags.front().empty();
    archiveReadTotal = haveReadFlags ? 0 : -1;
    for (const auto& story : autopilot::ArchiveStories) {
        const int unread = storyUnread(story);
        if (haveReadFlags) archiveReadTotal += unread;
        const auto row = std::wstring(story.title) + L"  Z" + std::to_wstring(story.entry) +
            (!haveReadFlags ? L"  · 待读取存档" : unread ? L"  未读 " + std::to_wstring(unread) : L"  已读") +
            (story.playable ? L"" : L"  · 按原流程");
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
    }
    SendMessageW(list, LB_SETCURSEL, before >= 0 ? WPARAM(before) : 0, 0);
}

void buildArchivePanel() {
    label(CollectPage, L"独立存档副本", 20, 94, 590);
    label(CollectPage, L"在副本中读取自己的存档，再回活动室应用所选项目。", 20, 123, 590);
    checkbox(CollectPage, L"道具／装备／素材", 20, 156, 200, CollectItems, false);
    checkbox(CollectPage, L"小鸟工房配方", 224, 156, 170, CollectRecipes, false);
    checkbox(CollectPage, L"11 层地图迷雾", 406, 156, 180, CollectFog, false);
    checkbox(CollectPage, L"宝箱／搜刮点互动标志（162 处）", 20, 185, 380, CollectChests, false);
    button(CollectPage, L"一键应用进度收集", 20, 220, 185, CollectApply, false);
    label(CollectPage, L"全局收集在副本退出后应用。", 20, 271, 590);
    checkbox(CollectPage, L"CG 鉴赏", 20, 301, 125, CollectCg, false);
    checkbox(CollectPage, L"宝物发现", 151, 301, 122, CollectTreasures, false);
    checkbox(CollectPage, L"敌人遭遇", 278, 301, 127, CollectEnemies, false);
    checkbox(CollectPage, L"本地成就", 408, 301, 140, CollectAchievements, false);
    button(CollectPage, L"打开副本／应用全局", 20, 338, 200, CollectOpen, false);
    button(CollectPage, L"重置副本", 233, 338, 112, CollectReset, false);
    collectionText = control(CollectPage, L"STATIC", L"", SS_LEFT, 20, 385, 590, 62);
    for (const int id : {CollectItems, CollectRecipes, CollectFog, CollectCg, CollectTreasures, CollectEnemies})
        SendMessageW(controls.at(id), BM_SETCHECK, BST_CHECKED, 0);

    label(StoryPage, L"Quest 剧情入口。原生播放需要副本中的活动室。", 20, 94, 590);
    control(StoryPage, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP |
        LBS_NOINTEGRALHEIGHT, 20, 126, 590, 234, StoryList);
    button(StoryPage, L"原生播放", 20, 373, 113, StoryPlay, false);
    button(StoryPage, L"刷新已保存的已读", 144, 373, 169, StoryRefresh, false);
    button(StoryPage, L"打开盘点", 325, 373, 112, StoryReport, false);
    replayText = control(StoryPage, L"STATIC", L"", SS_LEFT, 20, 417, 588, 54);
    showArchiveStories();
}

void setArchiveText(HWND window, const std::wstring& value) {
    wchar_t before[256]{};
    GetWindowTextW(window, before, int(std::size(before)));
    if (value != before) SetWindowTextW(window, value.c_str());
}

void repaintArchive() {
    static std::wstring workerMessage;
    if (archiveWorker && WaitForSingleObject(archiveWorker, 0) == WAIT_OBJECT_0) {
        DWORD result = 1;
        GetExitCodeProcess(archiveWorker, &result);
        CloseHandle(archiveWorker);
        archiveWorker = nullptr;
        if (result) workerMessage = L"操作失败，详情见 _rq_trainer\\archive_save_error.log。";
        else if (archiveLaunchNext)
            workerMessage = launchArchive() ? L"正在打开副本。请读取自己的 Rewrite Quest 存档。" :
                L"副本启动失败。请确认 Steam 正在运行。";
        else if (archiveWorkerAction == 2) workerMessage = L"副本已重置，上一次副本已另外保留。";
        else workerMessage = L"已读记录已刷新。";
        if (!result) showArchiveStories();
        archiveLaunchNext = false;
    }
    if (displayPage != CollectPage && displayPage != StoryPage) return;
    const bool ready = compatible && archiveProfile && autopilot::archiveReady;
    const bool requested = autopilot::collectionRequest.load() || autopilot::replayRequest.load() >= 0;
    const int index = archiveSelection();
    const bool playable = index >= 0 && size_t(index) < std::size(autopilot::ArchiveStories) &&
        autopilot::ArchiveStories[index].playable;
    const int result = autopilot::archiveResult;
    EnableWindow(controls.at(CollectApply), ready && !requested);
    EnableWindow(controls.at(StoryPlay), ready && playable && !requested);
    EnableWindow(controls.at(StoryRefresh), archiveWorker == nullptr);
    EnableWindow(controls.at(CollectOpen), compatible && !archiveProfile && !archiveWorker);
    EnableWindow(controls.at(CollectReset), compatible && !archiveProfile && !archiveWorker);
    const auto normal = workerMessage.empty() ? L"此窗口使用原档。先打开独立副本。" : workerMessage;
    std::wstring collect = archiveProfile ? (ready ? L"活动室就绪。宝箱标志可按需勾选。"
                                                   : L"进入副本的活动室后可以应用。") : normal;
    if (result == 2) {
        collect = L"已应用。道具／配方／互动点 " + std::to_wstring(autopilot::archiveItemCount.load()) +
            L"／" + std::to_wstring(autopilot::archiveRecipeCount.load()) + L"／" +
            std::to_wstring(autopilot::archiveChestCount.load()) + L"。可在副本内另存。";
    } else if (result == -1) collect = L"场景或存档结构校验失败，本次未写入。";
    if (archiveWorker) collect = L"正在核对副本存档……";
    setArchiveText(collectionText, collect);
    std::wstring replay = archiveReadTotal < 0 ? L"点击刷新，读取本机存档的已读记录。" :
        L"尚未读完 " + std::to_wstring(archiveReadTotal) + L" 句。根据已保存的记录统计。";
    if (!archiveProfile && !workerMessage.empty()) replay = workerMessage;
    if (result == 3) replay = L"由游戏原生播放，请手动推进对白。";
    else if (result == 4) replay = L"播放已返回活动室。保存后可刷新已读记录。";
    else if (result == -2) replay = L"回放入口校验未通过，请按盘点中的位置进入。";
    else if (result == -3) replay = L"已返回活动室，但未观察到目标场景。";
    setArchiveText(replayText, replay);
}

bool archiveCommand(int id) {
    switch (id) {
    case CollectTab: switchTab(CollectPage); break;
    case StoryTab: switchTab(StoryPage); break;
    case CollectOpen: {
        const int mask = (checked(CollectCg) ? 1 : 0) | (checked(CollectTreasures) ? 2 : 0) |
            (checked(CollectEnemies) ? 4 : 0) | (checked(CollectAchievements) ? 8 : 0);
        if (!archiveProfile && !startArchiveWorker(L"apply", 1, mask, true))
            MessageBoxW(panel, L"请检查 Python 配置，并关闭已经打开的收集副本。", L"收集副本", MB_OK);
        break;
    }
    case CollectReset:
        if (!archiveProfile && !archiveRunning() &&
            MessageBoxW(panel, L"从首次生成的备份重建副本？当前副本会另存。", L"重置副本",
                MB_OKCANCEL | MB_ICONQUESTION) == IDOK)
            startArchiveWorker(L"reset", 2);
        break;
    case CollectApply: {
        if (!archiveProfile || !autopilot::archiveReady) break;
        const unsigned mask = (checked(CollectItems) ? autopilot::ArchiveItems : 0) |
            (checked(CollectRecipes) ? autopilot::ArchiveRecipes : 0) |
            (checked(CollectFog) ? autopilot::ArchiveFog : 0) |
            (checked(CollectChests) ? autopilot::ArchiveChests : 0);
        if (mask) {
            autopilot::collectionRequest = mask;
            hidePanel();
            SetForegroundWindow(gameWindow);
        }
        break;
    }
    case StoryPlay: {
        const int index = archiveSelection();
        if (!archiveProfile || !autopilot::archiveReady || index < 0 ||
            size_t(index) >= std::size(autopilot::ArchiveStories) || !autopilot::ArchiveStories[index].playable) break;
        autopilot::replayRequest = index;
        hidePanel();
        SetForegroundWindow(gameWindow);
        break;
    }
    case StoryRefresh:
        if (!startArchiveWorker(L"status", 3))
            MessageBoxW(panel, L"请先在配置文件中设置可用的 Python。", L"未读剧情", MB_OK);
        break;
    case StoryReport: {
        const auto path = pluginDir / L"_rq_trainer" / L"剧情回放说明.md";
        ShellExecuteW(panel, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    }
    default: return false;
    }
    repaintArchive();
    return true;
}
