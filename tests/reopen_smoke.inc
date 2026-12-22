// Exercise the same saved-host and bulk-close commands as the workspace.
void runReopenSmoke(App &app) {
    static int round = 0, ticks = 0;
    static bool closing = false, sent = false;
    auto finish = [&](const std::string &result) {
        KillTimer(app.hwnd, 1);
        std::ofstream(std::filesystem::path(app.directory) / L"reopen-result.txt") << result << '\n';
        DestroyWindow(app.hwnd);
    };
    try {
        if (++ticks > 90) throw std::runtime_error("Timed out in round " + std::to_string(round));
        if (!round) {
            wchar_t port[32]{}, fingerprint[200]{};
            if (!GetEnvironmentVariableW(L"WOOK_TEST_PORT", port, 32) ||
                !GetEnvironmentVariableW(L"WOOK_TEST_FINGERPRINT", fingerprint, 200))
                throw std::runtime_error("Missing isolated SSH fixture");
            wook::saveConfirmCloseTabs(false);
            Profile p; p.host = L"127.0.0.1"; p.port = _wtoi(port); p.user = L"shell";
            for (int i = 0; i < 80; ++i) {
                p.name = L"Server " + std::to_wstring(100 + i);
                wook::saveProfile(p);
                if (i >= 20) continue;
                auto path = wsPath(L"sessions", wook::utf8(p.name).c_str());
                auto store = wsOpen(path, 1); free(path);
                bool ok = store && wsSet(store, "SSHManualHostKeys", wook::utf8(fingerprint).c_str()) && wsSave(store);
                wsClose(store);
                if (!ok) throw std::runtime_error("Cannot pin loopback key");
            }
            app.refresh();
        }
        if (!round || closing) {
            if (!app.tabs.empty()) return;
            if (round == 2) { finish("PASS"); return; }
            if (!round) {
                // The processes exited, but the UI timer hasn't removed their tabs yet.
                for (int i = 0; i < 20; ++i) {
                    auto exited = std::make_unique<Tab>();
                    exited->closing = true;
                    exited->process = CreateEventW(nullptr, TRUE, TRUE, nullptr);
                    if (!exited->process) throw std::runtime_error("Cannot simulate completed closes");
                    app.tabs.push_back(std::move(exited));
                }
            }
            ++round; closing = false;
            for (int i = 0; i < 20; ++i) {
                SendMessageW(app.control(HostList), LB_SETCURSEL, i, 0);
                app.activateConnection();
            }
            return;
        }
        if (app.tabs.size() != 20) throw std::runtime_error("Missing reopened tabs");
        if (sent) {
            auto marker = L"reopen-" + std::to_wstring(round * 20) + L".ready";
            if (!std::filesystem::exists(std::filesystem::path(app.directory) / marker)) return;
            app.closeTabs(CloseTabs::all);
            closing = true; sent = false;
            return;
        }
        for (auto &tab : app.tabs) if (!app.inputReady(tab.get())) return;
        // Model one lost notification after SetParent, without starting another SSH connection.
        auto &active = *app.tabs.at(app.active);
        HWND terminal = active.terminal;
        ShowWindow(terminal, SW_HIDE); active.terminal = nullptr;
        SendMessageW(app.hwnd, WM_APP + 42, (WPARAM)app.tabs[0]->terminal, active.pid);
        if (active.terminal) throw std::runtime_error("A different engine was attached to the active tab");
        app.poll();
        if (active.terminal != terminal || !IsWindowVisible(terminal))
            throw std::runtime_error("Ready terminal stayed hidden without its attachment notification");
        RECT expected{}, current{};
        GetClientRect(terminal, &expected);
        SetWindowPos(terminal, nullptr, 0, 0, 600, 400, SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(app.hwnd, WM_APP + 42, (WPARAM)terminal, active.pid);
        GetClientRect(terminal, &current);
        if (!EqualRect(&expected, &current)) throw std::runtime_error("Late notification lost the pane size");
        for (int i = 0; i < 20; ++i) {
            app.select(i);
            if (!IsWindowVisible(app.tabs[i]->terminal)) throw std::runtime_error("Selected terminal stayed hidden");
            SendMessageW(app.tabs[i]->terminal, WM_CHAR, L'x', 1);
        }
        sent = true;
    } catch (const std::exception &error) { finish(error.what()); }
}
