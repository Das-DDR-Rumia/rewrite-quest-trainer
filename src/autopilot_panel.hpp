#pragma once

void buildAutopilotPanel() {
    button(2, L"启动／继续／停止", 20, 98, 156, AutoToggle, false);
    autoStatus = control(2, L"STATIC", L"", SS_LEFT, 187, 104, 425, 24);
    autoPosition = control(2, L"STATIC", L"", SS_LEFT, 20, 142, 591, 24);
    autoTarget = control(2, L"STATIC", L"", SS_LEFT, 20, 171, 591, 24);
    checkbox(2, L"全图探索", 20, 207, 144, AutoExplore, false);
    checkbox(2, L"自动下楼", 165, 207, 144, AutoStairs, false);
    checkbox(2, L"普攻与结算", 313, 207, 178, AutoBattle, false);
    control(2, L"BUTTON", L"对话后自动恢复", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON,
        20, 242, 185, 26, AutoResume);
    control(2, L"BUTTON", L"用热键手动恢复", WS_TABSTOP | BS_AUTORADIOBUTTON,
        212, 242, 190, 26, AutoManual);
    checkbox(2, L"Ctrl 加速战斗演出", 20, 277, 245, AutoFastBattle, false);
    checkbox(2, L"Ctrl 跳过系统短提示", 273, 277, 275, AutoSystemPrompts, false);
    label(2, L"最近动作与暂停（详细日志写入 _rq_trainer/autopilot.log）", 20, 310, 602);
    control(2, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | WS_GROUP | LBS_NOINTEGRALHEIGHT,
        20, 335, 591, 113, AutoLog);
    SendMessageW(controls.at(AutoLog), LB_SETHORIZONTALEXTENT, 730, 0);
    SendMessageW(controls.at(AutoExplore), BM_SETCHECK, autopilot::exploreAll ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls.at(AutoStairs), BM_SETCHECK, autopilot::useStairs ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls.at(AutoBattle), BM_SETCHECK, autopilot::battle ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls.at(AutoFastBattle), BM_SETCHECK, autopilot::fastForwardBattle ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls.at(AutoSystemPrompts), BM_SETCHECK, autopilot::skipSystemPrompts ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls.at(autopilot::autoResume ? AutoResume : AutoManual), BM_SETCHECK, BST_CHECKED, 0);
}

std::string utf8(const wchar_t* value) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(size_t(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), size, nullptr, nullptr);
    result.pop_back();
    return result;
}

void repaintAutopilot() {
    static unsigned written = 0, shown = 0;
    const auto view = autopilot::current();
    const bool ready = autopilot::installed;
    const unsigned size = unsigned(view.log.size());
    const unsigned begin = view.serial > size ? view.serial - size : 0;
    if (view.serial != written && !autoLogPath.empty()) {
        std::ofstream stream(autoLogPath, std::ios::app | std::ios::binary);
        if (stream) {
            if (!written) stream << "\r\n--- Rewrite Quest autopilot ---\r\n";
            for (unsigned i = std::max(begin, written); i < view.serial; ++i) {
                const auto& row = view.log[i % size];
                stream << '[' << row.ms << " ms] " << utf8(row.text) << "\r\n";
            }
            if (stream) written = view.serial;
        }
    }
    if (displayPage != 2 || !showing) return;

    const auto state = ready ? view.status : autopilot::Status::Unavailable;
    const auto* title = autopilot::stateName(state);
    if (textOf(autoStatus) != title) SetWindowTextW(autoStatus, title);
    const auto& p = view.frame.pos;
    wchar_t where[192]{};
    swprintf_s(where, L"层 %d ／ 区块 %d ／ (%d,%d) ／ 朝向 %d ／ 已探索 %u 格",
        p.floor, p.area, p.x, p.y, p.direction, view.explored);
    if (textOf(autoPosition) != where) SetWindowTextW(autoPosition, where);
    wchar_t route[192]{};
    if (view.goal.tile >= 0) {
        swprintf_s(route, L"目标 %ls (%d,%d) ／ 剩余 %d 步",
            autopilot::targetName(view.goal.type), view.goal.tile % 20, view.goal.tile / 20, view.goal.steps);
    } else wcscpy_s(route, L"目标：无");
    if (textOf(autoTarget) != route) SetWindowTextW(autoTarget, route);
    EnableWindow(controls.at(AutoToggle), ready);
    if (shown != view.serial) {
        const auto list = controls.at(AutoLog);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        for (unsigned i = begin; i < view.serial; ++i)
            SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(view.log[i % size].text));
        if (view.serial > begin) SendMessageW(list, LB_SETTOPINDEX, view.serial - begin - 1, 0);
        shown = view.serial;
    }
}
