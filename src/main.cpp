#include "core.hpp"
#include "connections.hpp"
#include "dialog.hpp"
#include "ui.hpp"
#include "menu_bar.hpp"
#include "menu_keys.h"
#include "resources.hpp"
#include "key_dialog.hpp"
#include "key_import.hpp"
#include "workspace_dialog.hpp"
#include "backup.hpp"
#include "credentials.h"
#include "sftp_view.hpp"
#include "split.hpp"
#include "tab_strip.hpp"
#include "navigation.hpp"
#include "launch.hpp"
#include "launch_relay.hpp"
#include "broadcast.h"
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include "file_drag.hpp"
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>
#ifdef WOOK_UI_TEST
#include <thread>
#include <functional>
#include <exception>
#include <shldisp.h>
#include "../tests/capture.hpp"
#include "keys.h"
#include "ime.h"
extern "C" int mk_wcwidth(unsigned int);
#endif

using wook::Profile;
extern "C" int WINAPI wshellTerminalMain(HINSTANCE, HINSTANCE, LPSTR, int);
namespace {
enum { Search = 100, HostList, NewHost, ConnectHost, EditHost, Quick, QuickConnect, Preview,
       Advanced, Duplicate, Reconnect, SessionSettings, Tools, Shortcuts, About, SaveCurrent, HomeNew, HomePreview, LocalCmd, LocalPowerShell, FilesHost, FilesSession, Split, CommandText, SendCommand, SendAll, SyncInput, Targets, NavigationToggle, TabsPrevious, TabsNext, TabsList, NewFolder, MoveHostUp, MoveHostDown, NavigationResize, ControlEnd, ToggleFolder, RenameFolder, DeleteFolder, DeleteHost,
       MenuNewConnection = 200, MenuCloseTab, MenuNextTab, MenuPreviousTab, MenuSearch,
       MenuFullscreen, MenuExit, MenuKeyManager, MenuApplicationSettings, MenuExport,
       MenuImport, MenuDataFolder, MenuLicenses, MenuSinglePane, MenuTwoPanes,
       MenuThreePanes, MenuFourPanes, MenuZoom, MenuSync, MenuCommandBar };
constexpr int sidebarExpanded = wook::navigationDefaultWidth, sidebarCollapsed = 48;
constexpr UINT_PTR connectionTip = 1, sessionTip = 1100, statusTip = 1101;
enum class CloseTabs { all, others, right };
struct Tab {
    static inline uint64_t nextId = 0;
    const uint64_t id = ++nextId;
    Profile profile;
    std::wstring storageName;
    std::unique_ptr<wook::LaunchPassword> launchPassword;
    HWND terminal = nullptr;
    HANDLE process = nullptr;
    DWORD pid = 0;
    bool preview = false, transient = false, configuring = false, closing = false, ended = false, files = false;
    ~Tab() { if (process) CloseHandle(process); }
};
struct Hit { RECT rect; int index; bool close; };
struct ConnectionRow {
    int profile = -1;
    std::wstring folder;
    size_t count = 0;
};
struct App {
    bool secondary = false;
    wook::LaunchRelay *launchRelay = nullptr;
    HWND hwnd = nullptr, controls[ControlEnd - Search]{}, tooltips = nullptr;
    ui::MenuBar menuBar;
    bool menuOpen = false;
    HWND menuFocus = nullptr;
    std::wstring menuHint;
    std::wstring tooltipText;
    bool navigationVisible = true;
    int sidebar = sidebarExpanded;
    int navigationPreferredWidth = sidebarExpanded, navigationStartWidth = sidebarExpanded, navigationDragOffset = 0;
    bool navigationResizing = false, navigationHot = false;
    int connectionHover = -1;
    HANDLE job = nullptr;
    std::wstring directory;
    std::vector<Profile> profiles;
    std::vector<size_t> filtered;
    std::vector<wook::Folder> folders;
    std::vector<ConnectionRow> connectionRows;
    std::wstring connectionQuery;
    std::vector<std::unique_ptr<Tab>> tabs;
    std::vector<Hit> hits;
    std::vector<Tab *> panes;
    std::vector<wook::PaneRect> paneRects;
    int splitCount = 1;
    std::vector<Tab *> routingPanes;
    std::vector<Tab *> excludedPanes;
    bool paneZoom = false;
    HWND keyboardPane = nullptr;
    HWND scrollButtonFocus = nullptr;
    bool panePulseBright = true;
    ULONGLONG paneFocusTime = 0;
    int toolbarLeft = 0;
    std::wstring commandStatus = L"Send → active pane";
    int active = -1, tabScroll = 0, dragTab = -1, width = 1200, height = 760;
    wook::TabStrip strip;
    int tabArea = -1, tabCount = -1, tabSelection = -2, wheelDelta = 0;
    POINT dragStart{};
    uint64_t dragId = 0;
    bool fullscreen = false, dragging = false;
    WINDOWPLACEMENT placement{sizeof(placement)};
    RECT plus{}, home{};
    HWND control(int id) const { return controls[id - Search]; }
    void layout(bool revealTab = false);
    void layoutNavigation();
    void scrollTabs(int delta);
    bool wheelTabs(UINT message, WPARAM keys, LPARAM position);
    void allTabsMenu(POINT point);
    void paint(HDC dc);
    void refresh(std::wstring selection = L"");
    void refreshConnections(const std::wstring &selection = L"");
    void filter(std::wstring selection = L"");
    std::wstring connectionSelection() const;
    std::wstring selectedFolder() const;
    bool canMoveConnection(int direction) const;
    void moveConnection(int direction);
    void activateConnection();
    void setNavigation(bool show);
    void finishNavigationResize(bool save);
    void clearConnectionTooltip();
    void hoverConnection(POINT point);
    std::wstring connectionTooltip() const;
    void hostActions();
    void select(int index);
    void focusActive();
    void refreshPaneFocus();
    void launch(const wook::LaunchRequest &request);
    void attachTerminal(HWND terminal, DWORD pid);
    void connect(const Profile &profile, bool saved, bool preview = false, bool advanced = false, bool files = false, std::wstring_view password = {}, const std::wstring &remotePath = {});
    void localShell(bool powershell = false);
    int tabIndex(uint64_t id) const;
    void closeTab(int index, bool confirmed = false);
    void closeTabs(CloseTabs scope, uint64_t anchor = 0);
    bool moveTab(int index, App &destination);
    void detachTab(int index, POINT point);
    void command(int code);
    void action(int id);
    void poll();
    void createMenu();
    void updateMenu();
    void menuSelection(unsigned id);
    void settingsBackup(bool exporting);
    void hostMenu(POINT point);
    void deleteHost(Profile host);
    void tabMenu(int index, POINT point);
    void splitMenu();
    void setSplit(int count);
    void zoomPane();
    void movePane(int direction);
    void targetsMenu();
    void toggleTarget(Tab *tab);
    bool isTarget(Tab *tab) const;
    void inputStatus();
    bool inputReady(Tab *tab);
    void sendCommand();
    void relayInput(HWND source, const COPYDATASTRUCT *data);
    Profile *selectedHost();
};
std::vector<App *> workspaces;
std::vector<std::unique_ptr<App>> detachedWorkspaces;
LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
bool App::moveTab(int index, App &destination) {
    if (&destination == this || index < 0 || index >= (int)tabs.size()) return false;
    auto &tab = *tabs[index];
    if (tab.closing || (!tab.ended && !IsWindow(tab.terminal)) ||
        GetPropW(hwnd, L"wShell.DragActive") || GetPropW(destination.hwnd, L"wShell.DragActive")) return false;
    destination.tabs.reserve(destination.tabs.size() + 1);
    if (IsWindow(tab.terminal)) {
        SetLastError(0);
        if (!SetParent(tab.terminal, destination.hwnd) && GetLastError())
            throw std::runtime_error("Cannot move the terminal to the other window.");
        // Both terminal engines and SFTP views refresh their routing owner.
        DWORD_PTR result = 0;
        if (!SendMessageTimeoutW(tab.terminal, WM_APP + 62, (WPARAM)hwnd,
                (LPARAM)destination.hwnd, SMTO_ABORTIFHUNG, 2000, &result) || !result) {
            SetParent(tab.terminal, hwnd);
            SendMessageTimeoutW(tab.terminal, WM_APP + 62, (WPARAM)destination.hwnd,
                (LPARAM)hwnd, SMTO_ABORTIFHUNG, 2000, &result);
            throw std::runtime_error("The session is busy. Please try moving the tab again.");
        }
    }
    auto resetRouting = [](App &window) {
        window.routingPanes.clear(); window.excludedPanes.clear(); window.panes.clear();
        window.keyboardPane = nullptr; window.paneZoom = false;
        SendMessageW(window.control(SyncInput), BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(window.control(SendAll), BM_SETCHECK, BST_UNCHECKED, 0);
    };
    resetRouting(*this); resetRouting(destination);
    destination.tabs.push_back(std::move(tabs[index])); tabs.erase(tabs.begin() + index);
    if (active > index) --active;
    active = std::min(active, (int)tabs.size() - 1);
    if (tabs.size() < 2) splitCount = 1;
    select(active);
    destination.select((int)destination.tabs.size() - 1);
    ShowWindow(destination.hwnd, SW_RESTORE); SetForegroundWindow(destination.hwnd); destination.focusActive();
    if (tabs.empty() && secondary) DestroyWindow(hwnd);
    return true;
}
void App::detachTab(int index, POINT point) {
    if (index < 0 || index >= (int)tabs.size() || tabs[index]->closing ||
        (!tabs[index]->ended && !IsWindow(tabs[index]->terminal))) return;
    auto next = std::make_unique<App>(); next->secondary = true; next->job = job;
    next->directory = directory; next->navigationVisible = navigationVisible; next->sidebar = sidebar;
    next->navigationPreferredWidth = navigationPreferredWidth;
    RECT rect{}; GetWindowRect(hwnd, &rect);
    auto window = CreateWindowExW(0, L"WookShellMain", L"wShell", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        point.x - ui::px(100), point.y - ui::px(20), rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, GetModuleHandleW(nullptr), next.get());
    if (!window) throw std::runtime_error("Cannot create the detached window.");
    auto target = next.get(); detachedWorkspaces.push_back(std::move(next));
    try { if (!moveTab(index, *target)) DestroyWindow(window); }
    catch (...) { DestroyWindow(window); throw; }
}
#ifdef WOOK_UI_TEST
void runUiSmoke(App &app);
#endif
constexpr int paneHeader = 44, paneInset = 3;
COLORREF hostColor(const Profile &p) {
    if (p.tabColor.size() != 6 || p.tabColor.find_first_not_of(L"0123456789abcdefABCDEF") != std::wstring::npos) return ui::accent;
    auto n = wcstoul(p.tabColor.c_str(), nullptr, 16); return RGB((n >> 16) & 255, (n >> 8) & 255, n & 255);
}
void App::focusActive() {
    if (active >= 0 && IsWindow(tabs[active]->terminal) && IsWindowVisible(tabs[active]->terminal))
        SetFocus(tabs[active]->terminal);
    refreshPaneFocus();
}
void App::refreshPaneFocus() {
    ui::DpiScope dpiScope(hwnd);
    HWND focused = nullptr;
    GUITHREADINFO info{sizeof(info)};
    if (active >= 0 && GetForegroundWindow() == hwnd && GetGUIThreadInfo(0, &info) &&
        !(info.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE))) {
        for (size_t i = 0; i < tabs.size(); ++i) {
            auto *tab = tabs[i].get();
            if (!IsWindow(tab->terminal) || !IsWindowVisible(tab->terminal) ||
                std::find(panes.begin(), panes.end(), tab) == panes.end()) continue;
            if (info.hwndFocus != tab->terminal && !(tab->files && IsChild(tab->terminal, info.hwndFocus))) continue;
            focused = tab->terminal;
            if (active != (int)i) {
                active = (int)i; inputStatus(); layout();
            }
            break;
        }
    }
    auto now = GetTickCount64();
    bool changed = focused != keyboardPane;
    if (changed) { keyboardPane = focused; paneFocusTime = now; }
    // Keep the orange frame visible in both phases; only the keyboard owner
    // pulses. A selected command destination is not necessarily focused.
    UINT blinkTime = GetCaretBlinkTime();
    bool bright = !focused || !blinkTime || blinkTime == INFINITE || ((now - paneFocusTime) / 650) % 2 == 0;
    if (changed || bright != panePulseBright) {
        panePulseBright = bright;
        if (active >= 0 && panes.size() > 1) for (const auto &r : paneRects) {
            if (r.width <= 0) continue;
            RECT frames[] = {ui::rect(r.x, r.y, r.width, paneHeader),
                ui::rect(r.x, r.y + paneHeader, paneInset, r.height - paneHeader),
                ui::rect(r.x + r.width - paneInset, r.y + paneHeader, paneInset, r.height - paneHeader),
                ui::rect(r.x, r.y + r.height - paneInset, r.width, paneInset)};
            for (const auto &frame : frames) InvalidateRect(hwnd, &frame, FALSE);
        }
    }
}
bool App::inputReady(Tab *tab) {
    if (!tab || tab->ended || tab->closing || tab->files || tab->preview || !IsWindow(tab->terminal)) return false;
    DWORD_PTR ready = 0;
    return SendMessageTimeoutW(tab->terminal, WM_APP + 61, 0, 0, SMTO_ABORTIFHUNG, 100, &ready) && ready;
}
bool App::isTarget(Tab *tab) const {
    return tab && !tab->files && !tab->preview && !tab->ended && !tab->closing &&
        std::find(excludedPanes.begin(), excludedPanes.end(), tab) == excludedPanes.end();
}
void App::inputStatus() {
    bool sync = SendMessageW(control(SyncInput), BM_GETCHECK, 0, 0) == BST_CHECKED;
    bool all = SendMessageW(control(SendAll), BM_GETCHECK, 0, 0) == BST_CHECKED;
    int count = 0; for (auto *tab : panes) if (isTarget(tab) && inputReady(tab)) ++count;
    commandStatus = sync ? L"LIVE · " + std::to_wstring(count) + L" ready · type in a target pane" :
        all ? L"Send → " + std::to_wstring(count) + L" ready targets" : L"Send → active pane";
    if (sync && active >= 0 && !isTarget(tabs[active].get())) commandStatus = L"LIVE paused · active pane excluded";
}
void App::toggleTarget(Tab *tab) {
    auto it = std::find(excludedPanes.begin(), excludedPanes.end(), tab);
    if (it == excludedPanes.end()) excludedPanes.push_back(tab); else excludedPanes.erase(it);
    inputStatus(); layout();
}
void App::targetsMenu() {
    auto menuPanes = panes;
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < panes.size(); ++i) {
        auto *tab = panes[i];
        auto name = std::to_wstring(i + 1) + L"  " + tab->profile.displayName();
        // Menu labels must not interpret a host alias as a mnemonic.
        for (size_t p = 0; (p = name.find(L'&', p)) != std::wstring::npos; p += 2) name.insert(p, 1, L'&');
        bool available = !tab->files && !tab->preview && !tab->ended && !tab->closing;
        AppendMenuW(menu, MF_STRING | (isTarget(tab) ? MF_CHECKED : 0) | (available ? 0 : MF_GRAYED), i + 1, name.c_str());
    }
    RECT r; GetWindowRect(control(Targets), &r);
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD, r.left, r.top, 0, hwnd, nullptr);
    DestroyMenu(menu);
    if (panes != menuPanes) return; // A connection can close while the menu's message loop is running.
    if (choice > 0 && choice <= (int)panes.size()) toggleTarget(panes[choice - 1]);
}
void App::zoomPane() {
    if (active < 0 || panes.size() < 2) return;
    paneZoom = !paneZoom; routingPanes.clear(); layout();
    focusActive();
}
void App::movePane(int direction) {
    if (active < 0 || panes.size() < 2 || paneZoom) return;
    auto it = std::find(panes.begin(), panes.end(), tabs[active].get());
    int next = wook::adjacentPane(paneRects, (int)(it - panes.begin()), direction);
    if (next < 0 || next >= (int)panes.size()) return;
    for (size_t i = 0; i < tabs.size(); ++i) if (tabs[i].get() == panes[next]) { select((int)i); break; }
}
void App::sendCommand() {
    if (active < 0 || panes.size() < 2 || paneZoom) return;
    auto text = ui::value(control(CommandText)); if (text.empty()) return;
    if (text.find_first_of(L"\r\n") != std::wstring::npos) throw std::runtime_error("Send one command line at a time.");
    text += L'\r';
    std::vector<unsigned char> bytes(sizeof(WsInputHeader) + text.size() * sizeof(wchar_t));
    WsInputHeader header{1, 0, (int)text.size()}; memcpy(bytes.data(), &header, sizeof(header));
    memcpy(bytes.data() + sizeof(header), text.data(), text.size() * sizeof(wchar_t));
    COPYDATASTRUCT packet{WSHELL_INPUT_MESSAGE, (DWORD)bytes.size(), bytes.data()};
    bool all = SendMessageW(control(SendAll), BM_GETCHECK, 0, 0) == BST_CHECKED;
    int sent = 0, skipped = 0;
    for (auto *tab : panes) if (all ? isTarget(tab) : tab == tabs[active].get()) {
        DWORD_PTR accepted = 0;
        if (inputReady(tab) && SendMessageTimeoutW(tab->terminal, WM_COPYDATA, (WPARAM)hwnd, (LPARAM)&packet, SMTO_ABORTIFHUNG, 500, &accepted) && accepted) ++sent;
        else ++skipped;
    }
    SecureZeroMemory(bytes.data(), bytes.size()); SecureZeroMemory(text.data(), text.size() * sizeof(wchar_t));
    commandStatus = L"Sent to " + std::to_wstring(sent) + L" terminal(s)" + (skipped ? L" · " + std::to_wstring(skipped) + L" unavailable / skipped" : L"");
    if (sent) SetWindowTextW(control(CommandText), L"");
    InvalidateRect(hwnd, nullptr, FALSE);
}
void App::relayInput(HWND source, const COPYDATASTRUCT *data) {
    if (active < 0 || paneZoom || panes.size() < 2 || SendMessageW(control(SyncInput), BM_GETCHECK, 0, 0) != BST_CHECKED ||
        !data || !wsInputValid(data->lpData, data->cbData)) return;
    // Sent input can overtake the child's posted focus notification. Verify the
    // actual focus before updating selection, so the first keystroke is not lost.
    if (tabs[active]->terminal != source) {
        GUITHREADINFO info{sizeof(info)};
        if (!GetGUIThreadInfo(GetWindowThreadProcessId(source, nullptr), &info) || info.hwndFocus != source) return;
        for (size_t i = 0; i < tabs.size(); ++i) if (tabs[i]->terminal == source &&
            std::find(panes.begin(), panes.end(), tabs[i].get()) != panes.end()) {
            active = (int)i; inputStatus(); layout(); break;
        }
    }
    if (tabs[active]->terminal != source || !isTarget(tabs[active].get()) || !inputReady(tabs[active].get())) return;
    if (std::find(panes.begin(), panes.end(), tabs[active].get()) == panes.end()) return;
    int sent = 1, skipped = 0;
    for (auto *tab : panes) if (tab->terminal != source && isTarget(tab)) {
        DWORD_PTR accepted = 0;
        if (inputReady(tab) && SendMessageTimeoutW(tab->terminal, WM_COPYDATA, (WPARAM)hwnd, (LPARAM)data, SMTO_ABORTIFHUNG, 500, &accepted) && accepted) ++sent;
        else ++skipped;
    }
    commandStatus = L"LIVE → " + std::to_wstring(sent) + L" terminal(s)" + (skipped ? L" · " + std::to_wstring(skipped) + L" skipped" : L"");
    RECT status = ui::rect(sidebar, height - 65, width - sidebar, 30); InvalidateRect(hwnd, &status, FALSE);
}
void visible(HWND hwnd, bool show) { ShowWindow(hwnd, show ? SW_SHOWNA : SW_HIDE); }
std::wstring lower(std::wstring text) { std::transform(text.begin(), text.end(), text.begin(), towlower); return text; }
void App::setNavigation(bool show) {
    if (navigationVisible == show) return;
    finishNavigationResize(false);
    wook::saveNavigationVisible(show);
    auto focus = GetFocus();
    bool restoreFocus = focus == control(NavigationToggle) || (!show && (focus == control(Search) || focus == control(HostList) ||
        focus == control(NewFolder) || focus == control(MoveHostUp) || focus == control(MoveHostDown) || focus == control(NavigationResize)));
    navigationVisible = show;
    layout();
    if (restoreFocus) { if (active < 0) SetFocus(control(Quick)); else focusActive(); }
}
void App::finishNavigationResize(bool save) {
    if (!navigationResizing) return;
    navigationResizing = false;
    if (GetCapture() == control(NavigationResize)) ReleaseCapture();
    int requested = navigationPreferredWidth;
    navigationPreferredWidth = navigationStartWidth;
    if (save && requested != navigationStartWidth) {
        try { wook::saveNavigationWidth(requested); }
        catch (...) { layout(); throw; }
        navigationPreferredWidth = requested;
    }
    layout();
}
void App::clearConnectionTooltip() {
    if (connectionHover < 0) return;
    connectionHover = -1;
    SendMessageW(tooltips, TTM_POP, 0, 0);
    TOOLINFOW tip{sizeof(tip)}; tip.hwnd = control(HostList); tip.uId = connectionTip;
    SendMessageW(tooltips, TTM_DELTOOLW, 0, (LPARAM)&tip);
}
void App::hoverConnection(POINT point) {
    auto list = control(HostList);
    RECT client{}, row{}; GetClientRect(list, &client);
    auto item = SendMessageW(list, LB_ITEMFROMPOINT, 0, MAKELPARAM(point.x, point.y));
    int index = -1;
    if (navigationVisible && !GetCapture() && PtInRect(&client, point) && !HIWORD(item) &&
        LOWORD(item) < connectionRows.size() && SendMessageW(list, LB_GETITEMRECT, LOWORD(item), (LPARAM)&row) != LB_ERR &&
        PtInRect(&row, point)) index = LOWORD(item);
    if (index != connectionHover) {
        clearConnectionTooltip();
        if (index >= 0) {
            connectionHover = index;
            TOOLINFOW tip{sizeof(tip)}; tip.hwnd = list; tip.uId = connectionTip;
            IntersectRect(&tip.rect, &row, &client); tip.lpszText = LPSTR_TEXTCALLBACKW;
            SendMessageW(tooltips, TTM_ADDTOOLW, 0, (LPARAM)&tip);
        }
    }
    if (index >= 0) {
        MSG event{}; event.hwnd = list; event.message = WM_MOUSEMOVE;
        event.lParam = MAKELPARAM(point.x, point.y); event.time = GetMessageTime();
        event.pt = point; ClientToScreen(list, &event.pt);
        SendMessageW(tooltips, TTM_RELAYEVENT, 0, (LPARAM)&event);
    }
}
std::wstring App::connectionTooltip() const {
    if (connectionHover < 0 || (size_t)connectionHover >= connectionRows.size()) return {};
    const auto &row = connectionRows[connectionHover];
    if (row.profile < 0) {
        auto folder = std::find_if(folders.begin(), folders.end(), [&](const auto &f) { return f.name == row.folder; });
        bool collapsed = folder != folders.end() && folder->collapsed && connectionQuery.empty();
        return L"Folder: " + row.folder + L"\n" + std::to_wstring(row.count) +
            (row.count == 1 ? L" saved host" : L" saved hosts") + (connectionQuery.empty() ? L"" : L" matching search") +
            L"\n" + (collapsed ? L"Collapsed" : L"Expanded") +
            (connectionQuery.empty() ? L" · Click the arrow or press Enter to toggle" : L" · Clear search to collapse");
    }
    const auto &p = profiles[row.profile];
    auto protocol = p.protocol; std::transform(protocol.begin(), protocol.end(), protocol.begin(), towupper);
    auto address = p.host.find(L':') != std::wstring::npos ? L"[" + p.host + L"]" : p.host;
    std::wstring text = p.displayName() + L"\n" + protocol + L" terminal";
    if (p.displayName() != p.name) text += L"\nSaved name: " + p.name;
    text += L"\n" + (p.user.empty() ? L"" : p.user + L"@") + address;
    if (p.protocol != L"serial" && p.protocol != L"local") text += L":" + std::to_wstring(p.port);
    text += L"\nFolder: " + (p.group.empty() ? L"No folder" : p.group);
    return text;
}
void App::hostActions() {
    updateMenu();
    EnableWindow(control(MoveHostUp), canMoveConnection(-1));
    EnableWindow(control(MoveHostDown), canMoveConnection(1));
    InvalidateRect(hwnd, nullptr, FALSE);
}
std::wstring App::connectionSelection() const {
    auto index = SendMessageW(control(HostList), LB_GETCURSEL, 0, 0);
    if (index < 0 || (size_t)index >= connectionRows.size()) return {};
    const auto &row = connectionRows[index];
    if (row.profile < 0) return L"folder:" + row.folder;
    return (size_t)row.profile < profiles.size() ? L"host:" + profiles[row.profile].name : L"";
}
std::wstring App::selectedFolder() const {
    auto key = connectionSelection();
    return key.starts_with(L"folder:") ? key.substr(7) : L"";
}
void App::filter(std::wstring selection) {
    clearConnectionTooltip();
    auto query = lower(ui::value(control(Search)));
    bool queryChanged = query != connectionQuery;
    bool reveal = !selection.empty();
    connectionQuery = query;
    if (selection.empty() && !queryChanged) selection = connectionSelection();
    auto top = SendMessageW(control(HostList), LB_GETTOPINDEX, 0, 0);
    filtered.clear(); connectionRows.clear();
    SendMessageW(control(HostList), WM_SETREDRAW, FALSE, 0);
    SendMessageW(control(HostList), LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < profiles.size(); ++i) {
        auto &p = profiles[i];
        if (!query.empty() && lower(p.name + L" " + p.alias + L" " + p.host + L" " + p.group + L" " + p.user).find(query) == std::wstring::npos) continue;
        filtered.push_back(i);
        if (p.group.empty()) connectionRows.push_back({(int)i});
    }
    for (const auto &folder : folders) {
        std::vector<size_t> children;
        for (auto i : filtered) if (profiles[i].group == folder.name) children.push_back(i);
        if (!query.empty() && children.empty() && lower(folder.name).find(query) == std::wstring::npos) continue;
        connectionRows.push_back({-1, folder.name, children.size()});
        if (!folder.collapsed || !query.empty()) for (auto i : children) connectionRows.push_back({(int)i, folder.name});
    }
    int selected = -1, firstHost = -1;
    for (size_t i = 0; i < connectionRows.size(); ++i) {
        const auto &row = connectionRows[i];
        std::wstring key, text;
        if (row.profile < 0) {
            key = L"folder:" + row.folder;
            auto folder = std::find_if(folders.begin(), folders.end(), [&](const auto &f) { return f.name == row.folder; });
            text = L"Folder: " + row.folder + (folder->collapsed && query.empty() ? L", collapsed, " : L", expanded, ") + std::to_wstring(row.count) + L" hosts";
        } else {
            key = L"host:" + profiles[row.profile].name; text = L"Terminal: " + profiles[row.profile].displayName();
            if (firstHost < 0) firstHost = (int)i;
        }
        if (key == selection) selected = (int)i;
        SendMessageW(control(HostList), LB_ADDSTRING, 0, (LPARAM)text.c_str());
    }
    if (selected < 0) selected = firstHost >= 0 ? firstHost : connectionRows.empty() ? -1 : 0;
    SendMessageW(control(HostList), LB_SETCURSEL, selected, 0);
    if (top >= 0 && !queryChanged && !reveal) SendMessageW(control(HostList), LB_SETTOPINDEX, std::min((int)top, std::max(0, (int)connectionRows.size() - 1)), 0);
    SendMessageW(control(HostList), WM_SETREDRAW, TRUE, 0);
    InvalidateRect(control(HostList), nullptr, TRUE);
    hostActions();
    visible(control(HostList), navigationVisible && !connectionRows.empty());
}
void App::refresh(std::wstring selection) {
    if (selection.empty()) selection = connectionSelection();
    auto next = wook::loadProfiles(); auto groups = wook::loadFolders(next);
    filtered.clear(); connectionRows.clear(); profiles = std::move(next); folders = std::move(groups); filter(selection);
}
void App::refreshConnections(const std::wstring &selection) {
    for (auto window : workspaces) window->refresh(window == this ? selection : L"");
}
Profile *App::selectedHost() {
    auto i = SendMessageW(control(HostList), LB_GETCURSEL, 0, 0);
    if (i < 0 || (size_t)i >= connectionRows.size()) return nullptr;
    auto index = connectionRows[i].profile;
    return index >= 0 && (size_t)index < profiles.size() ? &profiles[index] : nullptr;
}
bool App::canMoveConnection(int direction) const {
    if (!ui::value(control(Search)).empty()) return false;
    auto key = connectionSelection();
    if (key.starts_with(L"folder:")) {
        for (size_t i = 0; i < folders.size(); ++i) if (folders[i].name == key.substr(7))
            return direction < 0 ? i > 0 : i + 1 < folders.size();
    } else if (key.starts_with(L"host:")) {
        for (size_t i = 0; i < profiles.size(); ++i) if (profiles[i].name == key.substr(5)) {
            for (int j = (int)i + direction; j >= 0 && j < (int)profiles.size(); j += direction)
                if (profiles[j].group == profiles[i].group) return true;
            return false;
        }
    }
    return false;
}
void App::moveConnection(int direction) {
    if (!canMoveConnection(direction)) return;
    auto key = connectionSelection(); auto folder = selectedFolder();
    if (!folder.empty()) wook::moveFolder(folder, direction);
    else if (auto p = selectedHost()) wook::moveProfileBy(p->name, direction);
    refreshConnections(key);
    auto index = SendMessageW(control(HostList), LB_GETCURSEL, 0, 0);
    SendMessageW(control(HostList), LB_SETCURSEL, index, 0); SetFocus(control(HostList));
}
void App::activateConnection() {
    if (!selectedFolder().empty()) action(ToggleFolder); else action(ConnectHost);
}
void App::layoutNavigation() {
    struct Placement { HWND window; RECT rect; };
    std::vector<Placement> changed;
    auto place = [&](int id, int x, int y, int width, int height) {
        auto window = control(id);
        RECT previous{}; GetWindowRect(window, &previous); MapWindowPoints(nullptr, hwnd, (POINT *)&previous, 2);
        auto next = ui::rect(x, y, width, height);
        if (!EqualRect(&previous, &next)) changed.push_back({window, next});
    };
    place(NavigationResize, sidebar - 7, 0, 7, height);
    place(NavigationToggle, sidebar - 44, 12, 32, 32);
    int navigationWidth = navigationVisible ? sidebar : navigationPreferredWidth;
    place(Search, 26, 64, navigationWidth - 52, 22);
    place(NewFolder, 18, 102, navigationWidth - 122, 30);
    place(MoveHostUp, navigationWidth - 96, 102, 34, 30);
    place(MoveHostDown, navigationWidth - 54, 102, 34, 30);
    place(HostList, 10, 140, navigationWidth - 24, std::max(55, height - 178));
    if (!changed.empty()) {
        // Finish the whole navigation geometry before scheduling any paints.
        // MoveWindow(TRUE) paints each control in the middle of a drag frame.
        constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
        auto batch = BeginDeferWindowPos((int)changed.size());
        for (const auto &item : changed) {
            if (!batch) break;
            auto r = item.rect;
            batch = DeferWindowPos(batch, item.window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, flags);
        }
        if (!batch || !EndDeferWindowPos(batch)) for (const auto &item : changed) {
            auto r = item.rect;
            SetWindowPos(item.window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, flags);
        }
        // Lists must repaint every row when their width changes, including the
        // scrollbar frame. Buttons paint a complete image without erasing first.
        for (const auto &item : changed) RedrawWindow(item.window, nullptr, nullptr,
            RDW_INVALIDATE | RDW_FRAME | (item.window == control(HostList) ? RDW_ERASE : RDW_NOERASE));
    }
    auto caption = navigationVisible ? L"Hide hosts" : L"Show hosts";
    if (ui::value(control(NavigationToggle)) != caption) SetWindowTextW(control(NavigationToggle), caption);
    for (int id : {NavigationResize, Search, HostList, NewFolder, MoveHostUp, MoveHostDown}) {
        bool show = navigationVisible && (id != HostList || !connectionRows.empty());
        if (bool(GetWindowLongPtrW(control(id), GWL_STYLE) & WS_VISIBLE) != show) visible(control(id), show);
    }
}
void App::layout(bool revealTab) {
    ui::DpiScope dpiScope(hwnd);
    int previousWidth = width, previousHeight = height, previousSidebar = sidebar;
    // Layout also runs on background tab exit and terminal attachment, not just
    // WM_SIZE. An iconic window's client size is not a usable terminal size:
    // forwarding it would shrink the SSH PTY and reflow output into a few columns.
    // Keep the last usable extent, but still reconcile tabs/panes and routing.
    RECT client{};
    if (!IsIconic(hwnd) && GetClientRect(hwnd, &client) && client.right > 0 && client.bottom > 0) {
        width = MulDiv(client.right, 96, ui::dpi); height = MulDiv(client.bottom, 96, ui::dpi);
    }
    sidebar = navigationVisible ? wook::navigationWidth(navigationPreferredWidth, width) : sidebarCollapsed;
    bool navigationChanged = width != previousWidth || height != previousHeight || sidebar != previousSidebar;
    if (navigationChanged) clearConnectionTooltip();
    int available = width - sidebar - 163 - 118;
    strip = wook::tabStrip(available, (int)tabs.size());
    revealTab |= tabArea != available || tabCount != (int)tabs.size() || tabSelection != active;
    tabScroll = wook::tabStripStart(tabScroll, (int)tabs.size(), strip.capacity, revealTab ? active : -1);
    tabArea = available; tabCount = (int)tabs.size(); tabSelection = active;
    ui::place(control(TabsPrevious), sidebar + 112, 9, 32, 35);
    ui::place(control(TabsNext), width - 205, 9, 32, 35);
    ui::place(control(TabsList), width - 161, 9, 110, 35);
    visible(control(TabsPrevious), strip.overflow);
    visible(control(TabsNext), strip.overflow);
    visible(control(TabsList), !tabs.empty());
    EnableWindow(control(TabsPrevious), tabScroll > 0);
    EnableWindow(control(TabsNext), tabScroll + strip.capacity < (int)tabs.size());
    auto range = strip.overflow ? std::to_wstring(tabScroll + 1) + L"–" + std::to_wstring(std::min((int)tabs.size(), tabScroll + strip.capacity)) + L" / " : L"";
    auto listText = range + std::to_wstring(tabs.size()) + (strip.overflow ? L" ▾" : L" tabs ▾");
    if (ui::value(control(TabsList)) != listText) SetWindowTextW(control(TabsList), listText.c_str());
    for (int i = 0; i < wook::maxTabs; ++i) {
        TOOLINFOW tip{sizeof(tip)}; tip.hwnd = hwnd; tip.uId = 1000 + i;
        if (i >= tabScroll && i < std::min((int)tabs.size(), tabScroll + strip.capacity))
            tip.rect = ui::rect(sidebar + 112 + (strip.overflow ? 36 : 0) + (i - tabScroll) * strip.width,
                                9, strip.width - 5, 35);
        SendMessageW(tooltips, TTM_NEWTOOLRECTW, 0, (LPARAM)&tip);
    }
    layoutNavigation();
    int left = sidebar + 48, span = std::max(360, width - left - 48), card = (span - 17) / 2;
    ui::place(control(Quick), left + 17, 246, std::max(100, span - 166), 25);
    ui::place(control(QuickConnect), left + span - 123, 235, 123, 46);
    ui::place(control(HomeNew), left + 22, 437, card - 44, 40);
    ui::place(control(HomePreview), left + card + 39, 437, card - 44, 40);
    ui::place(control(LocalCmd), left + span - 336, 536, 166, 40);
    ui::place(control(LocalPowerShell), left + span - 160, 536, 138, 40);
    ui::place(control(Duplicate), width - 330, 64, 95, 33);
    ui::place(control(Split), width - 434, 64, 95, 33);
    ui::place(control(FilesSession), width - 522, 64, 80, 33);
    bool showFiles = active >= 0 && !tabs[active]->preview && !tabs[active]->files && tabs[active]->profile.protocol == L"ssh";
    toolbarLeft = width - (showFiles ? 522 : 434);
    for (auto id : {sessionTip, statusTip}) {
        TOOLINFOW tip{sizeof(tip)}; tip.hwnd = hwnd; tip.uId = id;
        if (id == sessionTip && active >= 0) tip.rect = ui::rect(sidebar + 18, 60, std::max(1, toolbarLeft - sidebar - 24), 48);
        if (id == statusTip) tip.rect = ui::rect(sidebar + 18, height - 30, std::max(1, width - sidebar - 230), 26);
        SendMessageW(tooltips, TTM_NEWTOOLRECTW, 0, (LPARAM)&tip);
    }
    ui::place(control(Reconnect), width - 226, 64, 102, 33);
    ui::place(control(SessionSettings), width - 115, 64, 95, 33);
    ui::place(control(SaveCurrent), width - 126, height - 30, 116, 27);
    for (int id : {Quick, QuickConnect, HomeNew, HomePreview, LocalCmd, LocalPowerShell}) visible(control(id), active < 0);
    for (int id : {Duplicate, Reconnect, SessionSettings}) visible(control(id), active >= 0);
    visible(control(Split), active >= 0);
    visible(control(SaveCurrent), active >= 0 && !tabs[active]->preview && tabs[active]->transient && tabs[active]->profile.protocol != L"local");
    visible(control(FilesSession), showFiles);
    EnableWindow(control(SessionSettings), active >= 0 && !tabs[active]->files && tabs[active]->profile.protocol != L"local");
    panes.erase(std::remove_if(panes.begin(), panes.end(), [&](Tab *p) {
        return std::none_of(tabs.begin(), tabs.end(), [&](const auto &t) { return t.get() == p; });
    }), panes.end());
    if (active >= 0) {
        if (splitCount == 1) panes = {tabs[active].get()};
        else {
            if (panes.empty()) panes.push_back(tabs[active].get());
            for (auto &t : tabs) if ((int)panes.size() < splitCount && std::find(panes.begin(), panes.end(), t.get()) == panes.end()) panes.push_back(t.get());
        }
    }
    if (active < 0 || panes.size() < 2) paneZoom = false;
    bool commandBar = active >= 0 && panes.size() > 1 && !paneZoom;
    if (routingPanes != panes || !commandBar) {
        SendMessageW(control(SendAll), BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(control(SyncInput), BM_SETCHECK, BST_UNCHECKED, 0);
        commandStatus = L"Send → active pane"; routingPanes = panes; excludedPanes.clear();
    }
    for (int id : {CommandText, SendCommand, SendAll, SyncInput, Targets}) visible(control(id), commandBar);
    ui::place(control(CommandText), sidebar+18, height-133, width-sidebar-132, 26);
    ui::place(control(SendCommand), width-104, height-141, 88, 37);
    ui::place(control(SendAll), sidebar+16, height-101, 190, 26);
    ui::place(control(SyncInput), sidebar+218, height-101, 180, 26);
    ui::place(control(Targets), width-172, height-102, 156, 28);
    int targets = 0; for (auto *tab : panes) if (isTarget(tab)) ++targets;
    SetWindowTextW(control(Targets), (L"Targets: " + std::to_wstring(targets) + L" / " + std::to_wstring(panes.size())).c_str());
    paneRects = wook::splitRects(std::max(1, (int)panes.size()), sidebar + 1, 113, width - sidebar - 1, std::max(40, height - 148 - (commandBar ? 124 : 0)));
    if (paneZoom) for (size_t i = 0; i < panes.size(); ++i) paneRects[i] = panes[i] == tabs[active].get() ?
        wook::PaneRect{sidebar+1,113,width-sidebar-1,height-148} : wook::PaneRect{};
    for (size_t i = 0; i < tabs.size(); ++i) {
        auto &tab = *tabs[i];
        if (IsWindow(tab.terminal)) {
            if (commandBar && SendMessageW(control(SyncInput), BM_GETCHECK, 0, 0) == BST_CHECKED && isTarget(&tab) && std::find(panes.begin(), panes.end(), &tab) != panes.end())
                SetPropW(tab.terminal, L"wShell.SyncInput", (HANDLE)1);
            else RemovePropW(tab.terminal, L"wShell.SyncInput");
            auto pane = std::find(panes.begin(), panes.end(), &tab);
            if (active >= 0 && pane != panes.end() && (!paneZoom || (int)i == active)) {
                auto r = paneRects[pane - panes.begin()];
                int inset = panes.size() > 1 ? paneInset : 0, header = panes.size() > 1 ? paneHeader : 0;
                ui::place(tab.terminal, r.x + inset, r.y + header, r.width - inset * 2, std::max(10, r.height - header - inset));
                ShowWindow(tab.terminal, SW_SHOWNA);
            } else ShowWindow(tab.terminal, SW_HIDE);
        }
    }
    updateMenu();
    InvalidateRect(hwnd, nullptr, TRUE);
}
void App::select(int index) {
    ui::DpiScope dpiScope(hwnd);
    int next = std::clamp(index, -1, (int)tabs.size() - 1);
    if (next >= 0 && splitCount > 1 && std::find(panes.begin(), panes.end(), tabs[next].get()) == panes.end()) {
        paneZoom = false;
        auto old = active >= 0 ? std::find(panes.begin(), panes.end(), tabs[active].get()) : panes.end();
        if (old != panes.end()) *old = tabs[next].get();
        else if (!panes.empty()) panes[0] = tabs[next].get();
    }
    active = next;
    layout(true);
    if (active >= 0 && panes.size() > 1 && !paneZoom) inputStatus();
    if (active < 0) SetFocus(control(Quick));
    focusActive();
}
void App::setSplit(int count) {
    if (active < 0 || count < 1 || count > 4 || count > (int)tabs.size()) return;
    splitCount = count; panes = {tabs[active].get()};
    paneZoom = false;
    for (auto &t : tabs) if ((int)panes.size() < count && t.get() != tabs[active].get()) panes.push_back(t.get());
    layout();
    focusActive();
}
void App::splitMenu() {
    HMENU menu = CreatePopupMenu();
    const wchar_t *labels[] = {L"Single pane", L"2 panes — side by side", L"3 panes — left + stacked right", L"4 panes — grid"};
    for (int i = 1; i <= 4; ++i) AppendMenuW(menu, MF_STRING | (splitCount == i ? MF_CHECKED : 0) | ((int)tabs.size() < i ? MF_GRAYED : 0), i, labels[i - 1]);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (panes.size() < 2 ? MF_GRAYED : 0), 5, paneZoom ? L"Restore split\tCtrl+Shift+Enter" : L"Zoom active pane\tCtrl+Shift+Enter");
    AppendMenuW(menu, MF_STRING | (panes.size() < 2 || paneZoom ? MF_GRAYED : 0), 6, L"Sync keyboard\tCtrl+Shift+B");
    AppendMenuW(menu, MF_STRING | (panes.size() < 2 || paneZoom ? MF_GRAYED : 0), 7, L"Focus command bar\tCtrl+Shift+K");
    RECT r; GetWindowRect(control(Split), &r);
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD, r.left, r.bottom, 0, hwnd, nullptr);
    DestroyMenu(menu);
    if (choice >= 1 && choice <= 4) setSplit(choice);
    else if (choice >= 5 && choice <= 7) command(choice + 7);
}
void App::paint(HDC dc) {
    ui::fill(dc, ui::rect(0, 0, width, height), ui::bg);
    ui::fill(dc, ui::rect(0, 0, sidebar, height), ui::panel);
    ui::fill(dc, ui::rect(sidebar, 0, 1, height), ui::line);
    if (navigationVisible) {
        ui::label(dc, L"CONNECTIONS", ui::rect(20, 18, 120, 23), ui::TextSize::caption, ui::muted, true);
        auto count = ui::value(control(Search)).empty() ? std::to_wstring(profiles.size()) : std::to_wstring(filtered.size()) + L" / " + std::to_wstring(profiles.size());
        ui::label(dc, count, ui::rect(138, 18, sidebar - 190, 23), ui::TextSize::caption, ui::muted, false, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        ui::round(dc, ui::rect(18, 54, sidebar - 36, 40), ui::raised);
        if (connectionRows.empty()) {
            ui::label(dc, profiles.empty() ? L"No saved connections." : L"No matching connections.", ui::rect(24, 154, sidebar - 48, 25), ui::TextSize::body, ui::muted);
            ui::label(dc, profiles.empty() ? L"Host → New host to add one." : L"Try another name or address.", ui::rect(24, 182, sidebar - 48, 22), ui::TextSize::caption, ui::muted);
        }
    }
    ui::fill(dc, ui::rect(sidebar + 1, 51, width - sidebar, 1), ui::line);
    hits.clear(); home = ui::rect(sidebar + 9, 9, 96, 35);
    if (active < 0) ui::round(dc, home, ui::raised, ui::line, 8);
    ui::label(dc, L"Workspace", home, ui::TextSize::body, active < 0 ? ui::bright : ui::muted, active < 0, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    int x = sidebar + 112 + (strip.overflow ? 36 : 0), tabWidth = strip.width;
    for (int i = tabScroll; i < (int)tabs.size() && i < tabScroll + strip.capacity; ++i) {
        RECT r = ui::rect(x, 9, tabWidth - 5, 35);
        auto &tab = *tabs[i];
        bool selected = i == active, colored = !tab.profile.tabColor.empty();
        auto color = hostColor(tab.profile);
        ui::round(dc, r, colored ? ui::tint(color, ui::bg, selected ? 38 : 24) : selected ? ui::raised : ui::panel,
                  selected ? ui::accent : colored ? ui::tint(color, ui::line, 45) : ui::line, 8);
        if (colored) ui::fill(dc, ui::rect(x+5, 11, tabWidth-15, 5), color);
        else ui::fill(dc, ui::rect(x+5, 19, 3, 17), color);
        if (selected) ui::fill(dc, ui::rect(x+10, 41, tabWidth-25, 3), ui::accent);
        ui::label(dc, tab.preview ? L"Color preview" : (tab.files ? L"SFTP · " : L"") + tab.profile.displayName(), ui::rect(x + 13, 15, tabWidth - 49, 25), ui::TextSize::caption, selected ? ui::bright : ui::text, selected);
        RECT cross = ui::rect(x + tabWidth - 33, 14, 24, 25);
        ui::label(dc, L"×", cross, ui::TextSize::section, ui::muted, false, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        hits.push_back({r, i, false}); hits.push_back({cross, i, true}); x += tabWidth;
    }
    plus = ui::rect(width - 40, 11, 30, 31);
    ui::label(dc, L"+", plus, ui::TextSize::title, ui::muted, false, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (active < 0) {
        int left = sidebar + 48, span = std::max(360, width - left - 48);
        ui::label(dc, L"LESS FRICTION. MORE FLOW.", ui::rect(left, 102, span, 24), ui::TextSize::caption, ui::accent, true);
        ui::label(dc, L"Your servers. One quiet workspace.", ui::rect(left, 138, span, 50), ui::TextSize::title, ui::bright, true);
        ui::label(dc, L"A familiar terminal, with room for every connection.", ui::rect(left, 192, span, 29), ui::TextSize::body, ui::muted);
        ui::round(dc, ui::rect(left, 235, span - 134, 46), ui::raised, ui::line, 12);
        ui::label(dc, L"QUICK CONNECT", ui::rect(left, 299, 140, 23), ui::TextSize::caption, ui::muted, true);
        ui::label(dc, L"user@hostname:22   or   ssh://user@[::1]:22", ui::rect(left + 139, 299, span - 139, 23), ui::TextSize::caption, ui::muted, false, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        int gap = 17, card = (span - gap) / 2;
        ui::round(dc, ui::rect(left, 348, card, 145), ui::panel, ui::raised, 16);
        ui::round(dc, ui::rect(left + card + gap, 348, card, 145), ui::panel, ui::raised, 16);
        ui::label(dc, L"A home for every host", ui::rect(left + 22, 365, card - 44, 30), ui::TextSize::section, ui::bright, true);
        ui::label(dc, L"Save it once. Open it in a new tab.", ui::rect(left + 22, 402, card - 44, 24), ui::TextSize::body, ui::muted);
        ui::label(dc, L"Made for the command line", ui::rect(left + card + gap + 22, 365, card - 44, 30), ui::TextSize::section, ui::bright, true);
        ui::label(dc, L"Warm colors. Sharp type. Full color.", ui::rect(left + card + gap + 22, 402, card - 44, 24), ui::TextSize::body, ui::muted);
        ui::round(dc, ui::rect(left, 511, span, 84), ui::panel, ui::raised, 16);
        ui::label(dc, L"Local terminal", ui::rect(left + 22, 526, span - 376, 27), ui::TextSize::section, ui::bright, true);
        ui::label(dc, L"Work on this computer.", ui::rect(left + 22, 558, span - 376, 22), ui::TextSize::body, ui::muted);
        if (height >= 738) {
        int y = std::max(620, height - 142);
        ui::label(dc, L"BUILT TO STAY OUT OF YOUR WAY", ui::rect(left, y, span, 21), ui::TextSize::caption, ui::muted, true);
        ui::label(dc, L"SSH  /  Local shell  /  Serial     ·     Tabs that travel with you", ui::rect(left, y + 32, span, 26), ui::TextSize::body, ui::text);
        ui::label(dc, L"Ctrl + Shift + T   new connection       Ctrl + Tab   switch tabs", ui::rect(left, y + 66, span, 22), ui::TextSize::caption, ui::muted, false, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
    } else {
        auto &tab = *tabs[active];
        int titleWidth = std::max(40, toolbarLeft - sidebar - 34);
        ui::label(dc, tab.preview ? L"Terminal preview" : tab.profile.displayName(), ui::rect(sidebar + 22, 61, titleWidth, 24), ui::TextSize::body, ui::bright, true);
        std::wstring endpoint = tab.preview ? L"Local preview · no connection" : tab.profile.protocol == L"local" ? L"Local terminal · this computer" : tab.profile.protocol + L"  /  " + (tab.profile.user.empty() ? L"" : tab.profile.user + L"@") + tab.profile.host + L":" + std::to_wstring(tab.profile.port);
        ui::label(dc, endpoint, ui::rect(sidebar + 22, 85, titleWidth, 19), ui::TextSize::caption, ui::muted);
        ui::fill(dc, ui::rect(sidebar, 112, width - sidebar, 1), ui::raised);
        if (panes.size() > 1) {
            for (size_t i = 0; i < panes.size(); ++i) {
                auto r = paneRects[i]; bool focused = panes[i] == &tab;
                if (r.width == 0) continue;
                bool typing = focused && keyboardPane && keyboardPane == panes[i]->terminal;
                COLORREF frame = !focused ? ui::line : typing && panePulseBright ? RGB(255, 164, 82) : ui::accent;
                ui::fill(dc, ui::rect(r.x, r.y, r.width, r.height), frame);
                ui::fill(dc, ui::rect(r.x+paneInset, r.y+paneInset, r.width-paneInset*2, r.height-paneInset*2), ui::bg);
                ui::fill(dc, ui::rect(r.x+paneInset, r.y+paneInset, r.width-paneInset*2, paneHeader-paneInset), focused ? ui::raised : ui::panel);
                ui::fill(dc, ui::rect(r.x+9,r.y+9,3,26), hostColor(panes[i]->profile));
                ui::label(dc, std::to_wstring(i+1) + L"  " + panes[i]->profile.displayName(),
                    ui::rect(r.x+18,r.y+4,r.width-86,20), ui::TextSize::caption, focused ? ui::bright : ui::text, focused);
                bool sync = SendMessageW(control(SyncInput), BM_GETCHECK, 0, 0) == BST_CHECKED;
                std::wstring state = focused ? (typing ? L"ACTIVE" : L"SELECTED") : L"INACTIVE";
                state += panes[i]->files ? L" · SFTP" : panes[i]->preview ? L" · PREVIEW" : panes[i]->ended ? L" · ENDED" :
                    !isTarget(panes[i]) ? L" · EXCLUDED" : sync ? L" · SYNC ON" : L" · SYNC OFF";
                ui::label(dc, state, ui::rect(r.x+18,r.y+23,r.width-86,17), ui::TextSize::caption, focused || (sync && isTarget(panes[i])) ? ui::accent : ui::muted, focused);
                auto zoom = ui::rect(r.x+r.width-62,r.y+8,53,28);
                ui::round(dc, zoom, ui::raised);
                ui::label(dc, paneZoom ? L"Back" : L"Zoom", zoom, ui::TextSize::caption, ui::text, false, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                if (!IsWindow(panes[i]->terminal)) ui::label(dc, panes[i]->ended ? L"Session ended · Reconnect" : L"Connecting…", ui::rect(r.x+12,r.y+40,r.width-24,28), ui::TextSize::body, ui::muted);
            }
        } else if (!IsWindow(tab.terminal)) {
            int cx = sidebar + 56;
            ui::label(dc, tab.ended ? L"This session has ended." : tab.closing ? L"Closing session…" : L"Preparing your terminal…", ui::rect(cx, 220, width - cx - 40, 50), ui::TextSize::title, ui::bright, true);
            ui::label(dc, tab.ended ? L"Reconnect to start again, or open another host." : L"Complete any connection or configuration dialog to continue.", ui::rect(cx, 279, width - cx - 40, 30), ui::TextSize::body, ui::muted);
        }
    }
    if (active >= 0 && panes.size() > 1 && !paneZoom) {
        ui::round(dc, ui::rect(sidebar+12,height-143,width-sidebar-125,42), ui::raised);
        ui::label(dc, commandStatus, ui::rect(sidebar+18,height-68,width-sidebar-36,28), ui::TextSize::caption, ui::accent);
    }
    ui::fill(dc, ui::rect(0, height - 32, width, 32), ui::panel);
    ui::fill(dc, ui::rect(0, height - 33, width, 1), ui::line);
    if (navigationVisible) {
        ui::label(dc, L"●  LOCAL DATA", ui::rect(20, height - 30, sidebar - 114, 26), ui::TextSize::caption, ui::accent, true);
        ui::label(dc, std::to_wstring(tabs.size()) + L" tabs", ui::rect(sidebar - 94, height - 30, 75, 26), ui::TextSize::caption, ui::muted, false, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    auto status = menuHint;
    if (status.empty()) {
        if (auto host = selectedHost()) status = L"Host: " + host->displayName() + L" · " + host->host;
        else status = L"F10  Menus   ·   Ctrl+Shift+P  Find a host";
    }
    ui::label(dc, status, ui::rect(sidebar + 20, height - 30, width - sidebar - 230, 26), ui::TextSize::caption, ui::muted);
    if (active < 0 || !tabs[active]->transient || tabs[active]->preview || tabs[active]->profile.protocol == L"local")
        ui::label(dc, L"NATIVE  ·  WINDOWS x64", ui::rect(width - 200, height - 30, 180, 26), ui::TextSize::caption, ui::muted, false, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}
void App::launch(const wook::LaunchRequest &request) {
    auto profile = wook::resolveLaunchProfile(request, profiles);
    connect(profile, true, false, false, request.files, {request.password.data(), request.password.size()}, request.remotePath);
}
void App::connect(const Profile &requested, bool saved, bool preview, bool advanced, bool files, std::wstring_view password, const std::wstring &remotePath) {
    Profile profile = requested;
    if (files && profile.protocol != L"ssh") throw std::runtime_error("SFTP requires an SSH host.");
    // Queued launches can run before the timer reaps the last batch of closed terminals.
    if (tabs.size() >= wook::maxTabs) poll();
    if (tabs.size() >= wook::maxTabs) throw std::runtime_error("Close a tab before opening more than 32 sessions.");
    if (saved && std::find(profiles.begin(), profiles.end(), profile) == profiles.end()) refreshConnections();
    bool local = profile.protocol == L"local";
    if (!preview && !advanced && !local) wook::validateProfile(profile);
    if (!preview && !advanced && profile.protocol == L"ssh" && !profile.keyFile.empty()) {
        auto key = preparePrivateKey(hwnd, profile.keyFile);
        if (key.empty()) return;
        if (key != profile.keyFile) {
            profile.keyFile = key;
            if (saved) { wook::saveProfile(profile, profile.name); refresh(); }
        }
    }
    wchar_t self[32768]; GetModuleFileNameW(nullptr, self, 32768);
    std::wstring engine = self;
    auto tab = std::make_unique<Tab>(); tab->profile = profile; tab->preview = preview; tab->transient = !saved;
    tab->storageName = saved ? profile.name : L"__wook_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(tab->id);
    if (!saved) {
        wchar_t *path = wsPath(L"sessions", wook::utf8(tab->storageName).c_str());
        WsStore *store = wsOpen(path, true); free(path);
        if (!store) throw std::runtime_error("Cannot create temporary session settings.");
        wook::applyTheme(store, profile.fontSize);
        auto set = [&](const char *key, const std::wstring &value) { wsSet(store, key, wook::utf8(value).c_str()); };
        set("HostName", profile.host); set("UserName", profile.user); set("Protocol", profile.protocol);
        set("PortNumber", std::to_wstring(profile.port)); set("PublicKeyFile", profile.keyFile);
        if (profile.protocol == L"serial") { set("SerialLine", profile.host); set("SerialSpeed", std::to_wstring(profile.port)); }
        if (local) {
            wchar_t system[32768]{}; GetSystemDirectoryW(system, 32768);
            auto shell = std::wstring(system) + (profile.host == L"powershell" ? L"\\WindowsPowerShell\\v1.0\\powershell.exe" : L"\\cmd.exe");
            auto options = profile.host == L"powershell" ? L" -NoLogo" : L" /D";
#ifdef WOOK_UI_TEST
            if (profile.host == L"powershell") options = L" -NoLogo -NoProfile";
#endif
            set("RemoteCommand", wook::quoteArg(shell) + options);
        }
        bool ok = wsSave(store); wsClose(store);
        if (!ok) throw std::runtime_error("Cannot save temporary session settings.");
    }
    if (!password.empty()) tab->launchPassword = std::make_unique<wook::LaunchPassword>(profile, password);
    if (files) {
        tab->files = true;
        tab->terminal = createSftpView(hwnd, job, tab->storageName, saved, tab->launchPassword ? tab->launchPassword->name() : L"", remotePath);
        tabs.push_back(std::move(tab)); select((int)tabs.size() - 1); return;
    }
    std::wstring args = wook::quoteArg(engine) + L" --terminal -load " + wook::quoteArg(tab->storageName);
    if (preview) args += L" -wook-preview";
    if (advanced) { tab->configuring = true; args += L" -wook-config"; }
    if (local) args += L" -wook-local";
    SetEnvironmentVariableW(L"WOOK_PARENT_HWND", std::to_wstring((uintptr_t)hwnd).c_str());
    SetEnvironmentVariableW(L"WOOK_PARENT_PID", std::to_wstring(GetCurrentProcessId()).c_str());
    SetEnvironmentVariableW(L"WOOK_EDIT_SESSION", advanced && saved ? tab->storageName.c_str() : nullptr);
    SetEnvironmentVariableW(L"WOOK_PASSWORD_SESSION", tab->launchPassword ? tab->launchPassword->name().c_str() : saved ? tab->storageName.c_str() : nullptr);
    STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION process{};
    wchar_t homeDirectory[32768]{};
    if (local) GetEnvironmentVariableW(L"USERPROFILE", homeDirectory, 32768);
    BOOL created = CreateProcessW(engine.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                                  nullptr, local && *homeDirectory ? homeDirectory : directory.c_str(), &startup, &process);
    DWORD error = GetLastError();
    SetEnvironmentVariableW(L"WOOK_PARENT_HWND", nullptr);
    SetEnvironmentVariableW(L"WOOK_PARENT_PID", nullptr);
    SetEnvironmentVariableW(L"WOOK_EDIT_SESSION", nullptr);
    SetEnvironmentVariableW(L"WOOK_PASSWORD_SESSION", nullptr);
    if (!created) throw std::runtime_error("Cannot start the terminal process (Windows error " + std::to_string(error) + ").");
    if (!AssignProcessToJobObject(job, process.hProcess)) {
        TerminateProcess(process.hProcess, 1); CloseHandle(process.hThread); CloseHandle(process.hProcess);
        throw std::runtime_error("Cannot supervise the terminal process.");
    }
    tab->process = process.hProcess; tab->pid = process.dwProcessId;
    ResumeThread(process.hThread); CloseHandle(process.hThread);
    tabs.push_back(std::move(tab)); select((int)tabs.size() - 1);
}
void App::localShell(bool powershell) {
    Profile profile; profile.name = powershell ? L"PowerShell" : L"Command Prompt";
    profile.protocol = L"local"; profile.host = powershell ? L"powershell" : L"cmd";
    connect(profile, false);
}
int App::tabIndex(uint64_t id) const {
    auto found = std::find_if(tabs.begin(), tabs.end(), [id](const auto &tab) { return tab->id == id; });
    return found == tabs.end() ? -1 : (int)(found - tabs.begin());
}
void App::closeTabs(CloseTabs scope, uint64_t anchor) {
    int reference = tabIndex(anchor);
    if (scope != CloseTabs::all && reference < 0) return;
    std::vector<uint64_t> targets;
    int live = 0;
    for (int i = 0; i < (int)tabs.size(); ++i) {
        auto &tab = *tabs[i];
        if (scope == CloseTabs::others && tab.id == anchor) continue;
        if (scope == CloseTabs::right && i <= reference) continue;
        targets.push_back(tab.id);
        if (!tab.ended && !tab.preview && !tab.closing) ++live;
    }
    if (targets.empty()) return;
    if (!confirmTabClose(hwnd, targets.size(), live)) return;
    // Timer messages keep running in native menus and confirmation dialogs.
    // Only close the original identities, even if their indexes have changed.
    if (scope != CloseTabs::all && tabIndex(anchor) < 0) return;
    if (scope == CloseTabs::others) select(tabIndex(anchor));
    for (auto it = targets.rbegin(); it != targets.rend(); ++it) closeTab(tabIndex(*it), true);
}
void App::closeTab(int index, bool confirmed) {
    if (GetPropW(hwnd, L"wShell.DragActive")) return;
    if (index < 0 || index >= (int)tabs.size()) return;
    auto id = tabs[index]->id;
    if (!confirmed && !tabs[index]->ended && !tabs[index]->preview && !tabs[index]->closing &&
        !confirmTabClose(hwnd, 1, 1)) return;
    index = tabIndex(id);
    if (index < 0) return;
    auto &tab = *tabs[index];
    if (tab.files || tab.ended || WaitForSingleObject(tab.process, 0) == WAIT_OBJECT_0) {
        if (tab.files && IsWindow(tab.terminal)) DestroyWindow(tab.terminal);
        if (tab.transient) { wchar_t *path = wsPath(L"sessions", wook::utf8(tab.storageName).c_str()); wsRemove(path); free(path); }
        bool wasActive = active == index;
        tabs.erase(tabs.begin() + index);
        if (wasActive) active = std::min(index, (int)tabs.size() - 1);
        else if (active > index) --active;
        if (tabs.size() < 2) { splitCount = 1; paneZoom = false; }
        select(std::min(active, (int)tabs.size() - 1)); return;
    }
    if (tab.closing) return;
    tab.closing = true;
    if (IsWindow(tab.terminal)) PostMessageW(tab.terminal, WM_CLOSE, 0, 0);
    else EnumWindows([](HWND child, LPARAM pidValue) -> BOOL {
        DWORD owner; GetWindowThreadProcessId(child, &owner);
        if (owner == (DWORD)pidValue) PostMessageW(child, WM_CLOSE, 0, 0);
        return TRUE;
    }, tab.pid);
    InvalidateRect(hwnd, nullptr, FALSE);
}
void App::attachTerminal(HWND terminal, DWORD pid) {
    DWORD owner = 0;
    if (!pid || !GetWindowThreadProcessId(terminal, &owner) || owner != pid ||
        GetParent(terminal) != hwnd || !(GetWindowLongPtrW(terminal, GWL_STYLE) & WS_CHILD)) return;
    for (auto &tab : tabs) {
        if (tab->pid != pid || tab->ended || tab->files) continue;
        if (tab->terminal) {
            // Polling can find the child before the engine finishes setting its initial size.
            if (tab->terminal == terminal) layout();
            return;
        }
        tab->terminal = terminal;
        layout();
        if (tab->closing) PostMessageW(terminal, WM_CLOSE, 0, 0);
        else if (active >= 0 && tabs[active] == tab && GetForegroundWindow() == hwnd) focusActive();
        // Only the connection settings dialog can save host changes during startup.
        if (tab->configuring) { tab->configuring = false; refreshConnections(); }
        return;
    }
}
void App::poll() {
    for (int i = (int)tabs.size() - 1; i >= 0; --i) {
        auto &tab = *tabs[i];
        if (tab.files || tab.ended) continue;
        if (WaitForSingleObject(tab.process, 0) == WAIT_OBJECT_0) {
            tab.ended = true; tab.terminal = nullptr;
            routingPanes.clear();
            if (tab.closing) { closeTab(i); continue; }
            if (tab.configuring) refreshConnections();
            layout();
        } else if (!tab.terminal) {
            // A connected engine may have missed its one-shot attachment notification.
            for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                DWORD pid = 0; GetWindowThreadProcessId(child, &pid);
                if (pid == tab.pid) { attachTerminal(child, pid); break; }
            }
        }
    }
    refreshPaneFocus();
}
void App::command(int code) {
    if (GetPropW(hwnd,L"wShell.DragActive")) return;
    if (code >= 30 && code <= 33) { movePane(code - 30); return; }
    if (code >= 20 && code < 29) { select(code - 21); return; }
    switch (code) {
    case 1: select(-1); SetFocus(control(Quick)); break;
    case 2:
        if (active >= 0) { auto &t = *tabs[active]; connect(t.profile, !t.transient, t.preview, false, t.files); } break;
    case 3: closeTab(active); break;
    case 4:
        if (active >= 0) {
            routingPanes.clear(); layout();
            auto &t = *tabs[active];
            if (t.ended) {
                Profile p = t.profile; bool saved = !t.transient, preview = t.preview;
                closeTab(active); connect(p, saved, preview);
            } else if (IsWindow(t.terminal) &&
                wsMessageBoxW(hwnd, L"Restart this connection? The current session will be disconnected.", L"Reconnect", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                PostMessageW(t.terminal, WM_APP + 60, 0, 0);
        } break;
    case 5: select(active >= (int)tabs.size() - 1 ? -1 : active + 1); break;
    case 6: select(active < 0 ? (int)tabs.size() - 1 : active - 1); break;
    case 7: setNavigation(true); SetFocus(control(Search)); SendMessageW(control(Search), EM_SETSEL, 0, -1); break;
    case 8:
        if (!fullscreen) {
            GetWindowPlacement(hwnd, &placement);
            MONITORINFO info{sizeof(info)}; GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
            SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(hwnd, HWND_TOP, info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top, SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_OVERLAPPEDWINDOW);
            SetWindowPlacement(hwnd, &placement);
            SetWindowPos(hwnd, nullptr, 0,0,0,0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        }
        fullscreen = !fullscreen; updateMenu(); break;
    case 9: SendMessageW(hwnd, WM_CLOSE, 0, 0); break;
    case 10: localShell(); break;
    case 11: splitMenu(); break;
    case 12: zoomPane(); break;
    case 13:
        if (active >= 0 && panes.size() > 1 && !paneZoom) SendMessageW(control(SyncInput), BM_CLICK, 0, 0);
        break;
    case 14:
        if (active >= 0 && panes.size() > 1 && !paneZoom) SetFocus(control(CommandText));
        break;
    case 15: setNavigation(!navigationVisible); break;
    }
}
void App::action(int id) {
    if (GetPropW(hwnd,L"wShell.DragActive")) return;
    if (id == SendCommand) { sendCommand(); return; }
    if (id == SendAll || id == SyncInput) {
        inputStatus(); layout();
        if (id == SyncInput) focusActive();
        else if (id == SendAll) SetFocus(control(CommandText));
        return;
    }
    switch (id) {
    case MenuNewConnection: command(1); break;
    case MenuCloseTab: command(3); break;
    case MenuNextTab: command(5); break;
    case MenuPreviousTab: command(6); break;
    case MenuSearch: command(7); break;
    case MenuFullscreen: command(8); break;
    case MenuExit: command(9); break;
    case MenuKeyManager: showKeyManager(hwnd); break;
    case MenuApplicationSettings: showApplicationSettings(hwnd); break;
    case MenuExport: settingsBackup(true); break;
    case MenuImport: settingsBackup(false); break;
    case MenuLicenses: wook::showLicenses(hwnd); break;
    case MenuDataFolder: {
        wchar_t *root = wsRoot();
        if (!root) throw std::runtime_error("Cannot locate the wShell data folder.");
        std::wstring path = root; free(root);
        ShellExecuteW(hwnd, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    }
    case MenuSinglePane: case MenuTwoPanes: case MenuThreePanes: case MenuFourPanes:
        setSplit(id - MenuSinglePane + 1); break;
    case MenuZoom: command(12); break;
    case MenuSync: command(13); break;
    case MenuCommandBar: command(14); break;
    case TabsPrevious: scrollTabs(-1); break;
    case TabsNext: scrollTabs(1); break;
    case TabsList: { RECT r; GetWindowRect(control(TabsList), &r); allTabsMenu({r.right, r.bottom}); break; }
    case NavigationToggle: command(15); break;
    case NewFolder: {
        std::wstring name;
        if (editFolder(hwnd, name, false)) { SetWindowTextW(control(Search), L""); refreshConnections(L"folder:" + name); }
        break;
    }
    case RenameFolder: {
        auto name = selectedFolder();
        if (!name.empty() && editFolder(hwnd, name, true)) {
            SetWindowTextW(control(Search), L""); refreshConnections(L"folder:" + name);
        }
        break;
    }
    case DeleteHost:
        if (auto host = selectedHost()) deleteHost(*host);
        break;
    case DeleteFolder: {
        auto name = selectedFolder();
        if (name.empty()) break;
        auto message = L"Delete the folder \"" + name + L"\"?\r\n\r\nSaved hosts will move out of the folder. Their connection settings and open terminal tabs will be kept.";
        if (wsMessageBoxW(hwnd, message.c_str(), L"Delete folder", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
            wook::deleteFolder(name); refreshConnections();
        }
        break;
    }
    case ToggleFolder: {
        if (!ui::value(control(Search)).empty()) break;
        auto name = selectedFolder();
        for (const auto &folder : folders) if (folder.name == name) {
            wook::collapseFolder(name, !folder.collapsed); refreshConnections(L"folder:" + name); break;
        }
        break;
    }
    case MoveHostUp: moveConnection(-1); break;
    case MoveHostDown: moveConnection(1); break;
    case Split: splitMenu(); break;
    case Targets: targetsMenu(); break;
    case NewHost: case HomeNew: {
        Profile p; p.group = selectedFolder();
        if (p.group.empty()) if (auto selected = selectedHost()) p.group = selected->group;
        if (editHost(hwnd, p, false)) {
            if (!p.group.empty()) wook::collapseFolder(p.group, false);
            SetWindowTextW(control(Search), L""); refreshConnections(L"host:" + p.name);
        }
        break;
    }
    case EditHost: {
        auto selected = selectedHost(); if (!selected) break;
        Profile p = *selected; auto oldName = p.name;
        if (editHost(hwnd, p, true)) {
            for (auto &tab : tabs) if (tab->profile.name == oldName && !tab->transient) { tab->profile.alias = p.alias; tab->profile.tabColor = p.tabColor; }
            if (!p.group.empty()) wook::collapseFolder(p.group, false);
            refreshConnections(L"host:" + p.name); layout();
        }
        break;
    }
    case ConnectHost: if (auto p = selectedHost()) connect(*p, true); break;
    case FilesHost: if (auto p = selectedHost()) connect(*p, true, false, false, true); break;
    case FilesSession: if (active >= 0) { auto &t = *tabs[active]; connect(t.profile, !t.transient, false, false, true); } break;
    case QuickConnect: {
        auto e = wook::parseEndpoint(ui::value(control(Quick)));
        Profile p; p.name = e.host; p.host = e.host; p.user = e.user; p.port = e.port; p.protocol = e.protocol;
        if (wook::utf8(p.name).size() > 100) p.name = L"Quick connection";
        connect(p, false); break;
    }
    case Preview: case HomePreview: { Profile p; p.name = L"Color preview"; connect(p, false, true); break; }
    case LocalCmd: localShell(); break;
    case LocalPowerShell: localShell(true); break;
    case Advanced: {
        if (auto p = selectedHost()) connect(*p, true, false, true);
        else { Profile empty; empty.name = L"Connection settings"; connect(empty, false, false, true); }
        break;
    }
    case Duplicate: command(2); break;
    case Reconnect: command(4); break;
    case SessionSettings:
        if (active >= 0 && !tabs[active]->files && tabs[active]->profile.protocol != L"local" && IsWindow(tabs[active]->terminal)) PostMessageW(tabs[active]->terminal, WM_SYSCOMMAND, 0x0050, 0);
        break;
    case SaveCurrent:
        if (active >= 0 && !tabs[active]->preview) { Profile p = tabs[active]->profile; if (editHost(hwnd, p, false)) refresh(); }
        break;
    case Shortcuts: wsShowShortcuts(hwnd); break;
    case About: showAbout(hwnd); break;
    }
}
void App::createMenu() {
    menuBar.create(hwnd, {
        {L"&File", {{MenuNewConnection, L"&New connection\tCtrl+Shift+T"},
            {LocalCmd, L"Command &Prompt\tCtrl+Shift+L"}, {LocalPowerShell, L"Power&Shell"}, {0, nullptr},
            {MenuExport, L"&Export settings…"}, {MenuImport, L"&Import settings…"}, {0, nullptr}, {MenuExit, L"E&xit\tAlt+F4"}}},
        {L"&Host", {{NewHost, L"&New host…"}, {NewFolder, L"New &folder…"}, {0, nullptr},
            {ConnectHost, L"&Connect"}, {FilesHost, L"Open &SFTP"}, {EditHost, L"&Edit host…"},
            {Advanced, L"Host se&ttings…"}, {0, nullptr}, {DeleteHost, L"&Delete host…"}}},
        {L"&Session", {{Duplicate, L"&Duplicate tab\tCtrl+Shift+D"}, {Reconnect, L"&Reconnect…\tCtrl+Shift+R"},
            {FilesSession, L"Open &Files"}, {SessionSettings, L"Se&ttings…"}, {SaveCurrent, L"&Save as host…"},
            {0, nullptr}, {MenuCloseTab, L"&Close tab\tCtrl+Shift+W"}}},
        {L"&View", {{NavigationToggle, L"&Hosts panel\tCtrl+Shift+H"}, {MenuSearch, L"Find a &connection\tCtrl+Shift+P"},
            {TabsList, L"All &tabs…"}, {MenuPreviousTab, L"&Previous tab\tCtrl+Shift+Tab"}, {MenuNextTab, L"&Next tab\tCtrl+Tab"}, {0, nullptr},
            {MenuSinglePane, L"&1 pane"}, {MenuTwoPanes, L"&2 panes — side by side"},
            {MenuThreePanes, L"&3 panes — left + stacked right"}, {MenuFourPanes, L"&4 panes — grid"},
            {MenuZoom, L"&Zoom active pane\tCtrl+Shift+Enter"}, {MenuSync, L"S&ync keyboard\tCtrl+Shift+B"},
            {MenuCommandBar, L"Co&mmand bar\tCtrl+Shift+K"}, {0, nullptr},
            {MenuFullscreen, L"&Full screen\tF11"}, {Preview, L"Color pre&view"}}},
        {L"&Tools", {{MenuKeyManager, L"&SSH key manager…"}, {MenuApplicationSettings, L"&Application settings…"},
            {0, nullptr}, {MenuDataFolder, L"Open &data folder"}}},
        {L"H&elp", {{Shortcuts, L"&Keyboard shortcuts…"}, {MenuLicenses, L"&Open-source licenses…"},
            {0, nullptr}, {About, L"&About wShell…"}}}
    });
}
void App::updateMenu() {
    auto host = selectedHost();
    for (auto id : {ConnectHost, EditHost, DeleteHost}) menuBar.enable(id, host != nullptr);
    menuBar.enable(FilesHost, host && host->protocol == L"ssh");
    // Host settings can also create a connection when no saved host is selected.
    auto tab = active >= 0 ? tabs[active].get() : nullptr;
    bool session = tab && !tab->closing;
    for (auto id : {Duplicate, MenuCloseTab}) menuBar.enable(id, session);
    menuBar.enable(Reconnect, session && !tab->preview && !tab->files && (tab->ended || IsWindow(tab->terminal)));
    menuBar.enable(FilesSession, session && !tab->preview && !tab->files && tab->profile.protocol == L"ssh");
    menuBar.enable(SessionSettings, session && !tab->preview && !tab->files && !tab->ended &&
        tab->profile.protocol != L"local" && IsWindow(tab->terminal));
    menuBar.enable(SaveCurrent, session && !tab->preview && tab->profile.protocol != L"local");
    for (auto id : {TabsList, MenuNextTab, MenuPreviousTab}) menuBar.enable(id, !tabs.empty());
    menuBar.check(NavigationToggle, navigationVisible);
    menuBar.check(MenuFullscreen, fullscreen);
    for (int i = 0; i < 4; ++i) {
        menuBar.enable(MenuSinglePane + i, session && (int)tabs.size() >= i + 1);
        menuBar.check(MenuSinglePane + i, active >= 0 && splitCount == i + 1);
    }
    menuBar.enable(MenuZoom, session && panes.size() > 1);
    menuBar.check(MenuZoom, paneZoom);
    menuBar.enable(MenuSync, session && panes.size() > 1 && !paneZoom);
    menuBar.check(MenuSync, SendMessageW(control(SyncInput), BM_GETCHECK, 0, 0) == BST_CHECKED);
    menuBar.enable(MenuCommandBar, session && panes.size() > 1 && !paneZoom);
}
void App::menuSelection(unsigned id) {
    menuHint.clear();
    if (id == NewHost) {
        auto folder = selectedFolder();
        if (folder.empty()) if (auto host = selectedHost()) folder = host->group;
        menuHint = folder.empty() ? L"Save a new host" : L"New host in " + folder;
    } else if (id == ConnectHost || id == FilesHost || id == EditHost || id == Advanced || id == DeleteHost) {
        if (auto host = selectedHost()) menuHint = L"Saved host: " + host->displayName() + L" · " + host->host;
        else if (id == Advanced) menuHint = L"Configure a new connection";
        else menuHint = L"Select a saved host in Connections";
    } else if (id == Duplicate || id == Reconnect || id == FilesSession || id == SessionSettings || id == SaveCurrent || id == MenuCloseTab) {
        menuHint = active >= 0 ? L"Active session: " + tabs[active]->profile.displayName() : L"No active session";
    }
    RECT status = ui::rect(sidebar, height - 32, width - sidebar, 32);
    InvalidateRect(hwnd, &status, FALSE);
}
void App::settingsBackup(bool exporting) {
    wchar_t path[32768] = L"wShell-settings.wshell";
    OPENFILENAMEW ofn{sizeof(ofn)}; ofn.hwndOwner = hwnd; ofn.lpstrFile = path; ofn.nMaxFile = 32768;
    ofn.lpstrTitle = exporting ? L"Export settings — passwords are excluded" : L"Import settings — passwords must be entered again";
    ofn.lpstrFilter = L"wShell settings (*.wshell)\0*.wshell\0\0"; ofn.lpstrDefExt = L"wshell";
    ofn.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (exporting ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (exporting ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn)) {
        auto result = exporting ? wook::exportSettings(path) : wook::importSettings(path);
        refresh(); wsMessageBoxW(hwnd, result.c_str(), L"wShell · Settings backup", MB_OK | MB_ICONINFORMATION);
    }
}
void App::scrollTabs(int delta) {
    tabScroll = wook::tabStripStart(tabScroll + delta, (int)tabs.size(), strip.capacity);
    layout(); // Browsing the strip must preserve the active pane and keyboard focus.
}
bool App::wheelTabs(UINT message, WPARAM keys, LPARAM position) {
    POINT p{GET_X_LPARAM(position), GET_Y_LPARAM(position)}; ScreenToClient(hwnd, &p);
    RECT band = ui::rect(sidebar + 108, 0, width - sidebar - 108, 51);
    if (!PtInRect(&band, p)) return false;
    if (strip.overflow) {
        wheelDelta += (message == WM_MOUSEHWHEEL ? 1 : -1) * GET_WHEEL_DELTA_WPARAM(keys);
        int steps = wheelDelta / WHEEL_DELTA; wheelDelta %= WHEEL_DELTA;
        if (steps) scrollTabs(steps);
    }
    return true;
}
void App::allTabsMenu(POINT point) {
    std::vector<uint64_t> items;
    auto anchor = active >= 0 ? tabs[active]->id : 0;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (active < 0 ? MF_CHECKED : 0), 1, L"Workspace");
    for (size_t i = 0; i < tabs.size(); ++i) {
        items.push_back(tabs[i]->id);
        auto &t = *tabs[i];
        auto label = std::to_wstring(i + 1) + L"  " + (t.files ? L"SFTP · " : L"") + t.profile.displayName();
        if (!t.preview && t.profile.protocol != L"local") label += L"  —  " + (t.profile.user.empty() ? L"" : t.profile.user + L"@") + t.profile.host;
        if (t.ended) label += L" (ended)";
        for (size_t p = 0; (p = label.find(L'&', p)) != std::wstring::npos; p += 2) label.insert(p, 1, L'&');
        AppendMenuW(menu, MF_STRING | ((int)i == active ? MF_CHECKED : 0), i + 2, label.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (anchor && tabs.size() > 1 ? 0 : MF_GRAYED), 100, L"Close other tabs");
    AppendMenuW(menu, MF_STRING | (tabs.empty() ? MF_GRAYED : 0), 101, L"Close all tabs");
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, point.x, point.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
    if (choice == 1) select(-1);
    else if (choice >= 2 && choice - 2 < (int)items.size()) {
        int index = tabIndex(items[choice - 2]);
        if (index >= 0) select(index);
    }
    else if (choice == 100) closeTabs(CloseTabs::others, anchor);
    else if (choice == 101) closeTabs(CloseTabs::all);
}
void App::deleteHost(Profile host) {
    if (wsMessageBoxW(hwnd, L"Delete this saved host? Existing terminal tabs will stay open.", L"Delete host", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
        for (const auto &group : folders) if (group.name == host.group) { wook::collapseFolder(group.name, group.collapsed); break; }
        wook::deleteProfile(host.name); refreshConnections();
    }
}
void App::hostMenu(POINT point) {
    auto selected = selectedHost();
    auto folder = selectedFolder();
    Profile host; if (selected) host = *selected;
    auto choices = folders;
    HMENU menu = CreatePopupMenu();
    if (selected) {
        AppendMenuW(menu, MF_STRING, 1, L"Connect in new tab");
        AppendMenuW(menu, MF_STRING, 2, L"Edit host…\tF2");
        AppendMenuW(menu, MF_STRING, 3, L"Duplicate host…");
        AppendMenuW(menu, MF_STRING, 4, L"Connection settings");
        auto move = CreatePopupMenu();
        AppendMenuW(move, MF_STRING | (host.group.empty() ? MF_CHECKED | MF_GRAYED : 0), 1000, L"No folder");
        for (size_t i = 0; i < choices.size(); ++i) {
            // Ampersands in user-provided names are literal, not menu mnemonics.
            std::wstring label;
            for (auto c : choices[i].name) { label += c; if (c == L'&') label += c; }
            AppendMenuW(move, MF_STRING | (host.group == choices[i].name ? MF_CHECKED | MF_GRAYED : 0), 1001 + i, label.c_str());
        }
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)move, L"Move to folder");
    } else if (!folder.empty()) {
        AppendMenuW(menu, MF_STRING | (ui::value(control(Search)).empty() ? 0 : MF_GRAYED), ToggleFolder, L"Expand / collapse\tEnter");
        AppendMenuW(menu, MF_STRING, RenameFolder, L"Rename folder…\tF2");
        AppendMenuW(menu, MF_STRING, NewHost, L"New host in folder…");
    }
    AppendMenuW(menu, MF_STRING, NewFolder, L"New folder…");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (canMoveConnection(-1) ? 0 : MF_GRAYED), MoveHostUp, L"Move up\tCtrl+Up");
    AppendMenuW(menu, MF_STRING | (canMoveConnection(1) ? 0 : MF_GRAYED), MoveHostDown, L"Move down\tCtrl+Down");
    if (selected || !folder.empty()) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (selected) AppendMenuW(menu, MF_STRING, DeleteHost, L"&Delete host\tDel");
    else if (!folder.empty()) AppendMenuW(menu, MF_STRING, DeleteFolder, L"&Delete folder…\tDel");
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD, point.x, point.y, 0, hwnd, nullptr); DestroyMenu(menu);
    if (choice >= 1000 && choice <= 1000 + (int)choices.size() && selected) {
        wook::moveProfile(host.name, choice == 1000 ? L"" : choices[choice - 1001].name);
        refreshConnections(L"host:" + host.name); return;
    }
    if (choice == DeleteHost && selected) { deleteHost(host); return; }
    if (choice >= NewFolder || choice == NewHost) { action(choice); return; }
    if (choice == 1) action(ConnectHost); else if (choice == 2) action(EditHost); else if (choice == 4) action(Advanced);
    else if (choice == 3) { Profile p = host; p.name += L" copy"; if (editHost(hwnd, p, false)) refreshConnections(L"host:" + p.name); }
}
void App::tabMenu(int index, POINT point) {
    if (index < 0 || index >= (int)tabs.size()) return;
    auto anchor = tabs[index]->id;
    select(index); HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"Duplicate tab\tCtrl+Shift+D");
    AppendMenuW(menu, MF_STRING, 2, L"Reconnect");
    AppendMenuW(menu, MF_STRING, 3, L"Close tab\tCtrl+Shift+W");
    AppendMenuW(menu, MF_STRING | (tabs.size() > 1 ? 0 : MF_GRAYED), 11, L"Close other tabs");
    AppendMenuW(menu, MF_STRING | (index + 1 < (int)tabs.size() ? 0 : MF_GRAYED), 12, L"Close tabs to the right");
    AppendMenuW(menu, MF_STRING, 10, L"Close all tabs");
    AppendMenuW(menu, MF_STRING, 13, L"Move to new window");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (index > 0 ? 0 : MF_GRAYED), 4, L"Move left");
    AppendMenuW(menu, MF_STRING | (index + 1 < (int)tabs.size() ? 0 : MF_GRAYED), 5, L"Move right");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 6, L"Event log");
    AppendMenuW(menu, MF_STRING, 7, L"Copy all terminal output");
    AppendMenuW(menu, MF_STRING, 8, L"Clear scrollback");
    AppendMenuW(menu, MF_STRING, 9, L"Reset terminal");
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD, point.x, point.y, 0, hwnd, nullptr); DestroyMenu(menu);
    index = tabIndex(anchor);
    if (!choice || index < 0) return;
    if (choice == 13) { detachTab(index, point); return; }
    if (choice == 10) { closeTabs(CloseTabs::all); return; }
    if (choice == 11 || choice == 12) { closeTabs(choice == 11 ? CloseTabs::others : CloseTabs::right, anchor); return; }
    select(index);
    if (choice == 1) command(2); else if (choice == 2) command(4); else if (choice == 3) command(3);
    else if (choice == 4 && index > 0) { std::swap(tabs[index], tabs[index - 1]); select(index - 1); }
    else if (choice == 5 && index + 1 < (int)tabs.size()) { std::swap(tabs[index], tabs[index + 1]); select(index + 1); }
    else if (choice >= 6 && choice <= 9 && IsWindow(tabs[index]->terminal)) {
        const int messages[] = {0x0010, 0x0170, 0x0060, 0x0070};
        PostMessageW(tabs[index]->terminal, WM_SYSCOMMAND, messages[choice - 6], 0);
    }
}

LRESULT CALLBACK editProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto *app = (App *)data;
    ui::DpiScope dpiScope(hwnd);
    if (GetDlgCtrlID(hwnd) == HostList) {
        if (msg == WM_NOTIFY && ((NMHDR *)lp)->hwndFrom == app->tooltips)
            return SendMessageW(app->hwnd, msg, wp, lp);
        if (msg == WM_MOUSEMOVE) {
            app->hoverConnection({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0}; TrackMouseEvent(&track);
        }
        if (msg == WM_MOUSELEAVE || msg == WM_MOUSEWHEEL || msg == WM_VSCROLL || msg == WM_KEYDOWN ||
            msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == LB_SETTOPINDEX || msg == LB_SETCURSEL)
            app->clearConnectionTooltip();
    }
    if (msg == WM_GETDLGCODE && GetDlgCtrlID(hwnd) == HostList && wp == VK_RETURN)
        return DefSubclassProc(hwnd, msg, wp, lp) | DLGC_WANTMESSAGE;
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) PostMessageW(app->hwnd, WM_APP + 47, 0, 0);
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        if (GetDlgCtrlID(hwnd) == HostList) {
            PostMessageW(app->hwnd, WM_COMMAND, app->selectedFolder().empty() ? ConnectHost : ToggleFolder, 0); return 0;
        }
        PostMessageW(app->hwnd, WM_COMMAND, GetDlgCtrlID(hwnd) == CommandText ? SendCommand : GetDlgCtrlID(hwnd) == Quick ? QuickConnect : ConnectHost, 0); return 0;
    }
    if (GetDlgCtrlID(hwnd) == HostList && msg == WM_KEYDOWN) {
        if (wp == VK_F2) { PostMessageW(app->hwnd, WM_COMMAND, app->selectedFolder().empty() ? EditHost : RenameFolder, 0); return 0; }
        if (wp == VK_DELETE && !(GetKeyState(VK_CONTROL) & 0x8000) &&
            !(GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
            if (!(lp & (1LL << 30)))
                PostMessageW(app->hwnd, WM_COMMAND, app->selectedFolder().empty() ? DeleteHost : DeleteFolder, 0);
            return 0;
        }
        if ((GetKeyState(VK_CONTROL) & 0x8000) && (wp == VK_UP || wp == VK_DOWN)) {
            PostMessageW(app->hwnd, WM_COMMAND, wp == VK_UP ? MoveHostUp : MoveHostDown, 0); return 0;
        }
        if ((wp == VK_LEFT || wp == VK_RIGHT) && !app->selectedFolder().empty()) {
            auto name = app->selectedFolder();
            for (const auto &folder : app->folders) if (folder.name == name && folder.collapsed != (wp == VK_LEFT)) {
                PostMessageW(app->hwnd, WM_COMMAND, ToggleFolder, 0); break;
            }
            return 0;
        }
    }
    if (GetDlgCtrlID(hwnd) == HostList && msg == WM_LBUTTONUP && GET_X_LPARAM(lp) < ui::px(42)) {
        auto item = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, lp);
        RECT row{}; POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (!HIWORD(item) && SendMessageW(hwnd, LB_GETITEMRECT, LOWORD(item), (LPARAM)&row) != LB_ERR &&
            PtInRect(&row, point) && !app->selectedFolder().empty()) PostMessageW(app->hwnd, WM_COMMAND, ToggleFolder, 0);
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE && GetDlgCtrlID(hwnd) != HostList) {
        SetWindowTextW(hwnd, L""); return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, editProc, 1);
    return DefSubclassProc(hwnd, msg, wp, lp);
}
LRESULT CALLBACK navigationResizeProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto &app = *(App *)data;
    ui::DpiScope dpiScope(hwnd);
    try {
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{}; auto dc = BeginPaint(hwnd, &ps); RECT r{}; GetClientRect(hwnd, &r);
            ui::fill(dc, r, app.navigationHot || app.navigationResizing ? ui::raised : ui::panel);
            auto color = app.navigationResizing || GetFocus() == hwnd ? ui::accent : app.navigationHot ? ui::muted : ui::line;
            RECT line{r.right / 2, 0, r.right / 2 + std::max(1, ui::px(1)), r.bottom}; ui::fill(dc, line, color);
            RECT grip{r.right / 2 - ui::px(1), r.bottom / 2 - ui::px(18), r.right / 2 + ui::px(2), r.bottom / 2 + ui::px(18)};
            ui::fill(dc, grip, app.navigationHot || app.navigationResizing ? ui::accent : ui::muted);
            EndPaint(hwnd, &ps); return 0;
        }
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_SIZEWE)); return TRUE;
        case WM_LBUTTONDOWN: {
            if (!app.navigationVisible) return 0;
            app.clearConnectionTooltip(); SendMessageW(app.tooltips, TTM_POP, 0, 0);
            app.navigationStartWidth = app.navigationPreferredWidth;
            POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; MapWindowPoints(hwnd, app.hwnd, &point, 1);
            app.navigationDragOffset = MulDiv(point.x, 96, ui::dpi) - app.sidebar;
            app.navigationResizing = true; SetCapture(hwnd); InvalidateRect(hwnd, nullptr, FALSE); return 0;
        }
        case WM_MOUSEMOVE: {
            if (!app.navigationHot) { app.navigationHot = true; InvalidateRect(hwnd, nullptr, FALSE); }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0}; TrackMouseEvent(&track);
            if (app.navigationResizing) {
                POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; MapWindowPoints(hwnd, app.hwnd, &point, 1);
                int width = wook::navigationWidth(MulDiv(point.x, 96, ui::dpi) - app.navigationDragOffset, app.width);
                if (width != app.sidebar) { app.navigationPreferredWidth = width; app.layout(); }
            }
            return 0;
        }
        case WM_MOUSELEAVE: app.navigationHot = false; InvalidateRect(hwnd, nullptr, FALSE); return 0;
        case WM_LBUTTONUP: app.finishNavigationResize(true); return 0;
        case WM_CAPTURECHANGED: case WM_CANCELMODE: app.finishNavigationResize(false); return 0;
        case WM_GETDLGCODE: return DLGC_WANTARROWS;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE && app.navigationResizing) { app.finishNavigationResize(false); return 0; }
            if (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_HOME) {
                int width = wp == VK_HOME ? sidebarExpanded : wook::navigationWidth(app.sidebar + (wp == VK_LEFT ? -16 : 16), app.width);
                wook::saveNavigationWidth(width); app.navigationPreferredWidth = width; app.layout(); return 0;
            }
            break;
        case WM_SETFOCUS: case WM_KILLFOCUS: InvalidateRect(hwnd, nullptr, FALSE); break;
        case WM_NCDESTROY: RemoveWindowSubclass(hwnd, navigationResizeProc, 1); break;
        }
    } catch (const std::exception &error) { ui::error(app.hwnd, error); return 0; }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
LRESULT CALLBACK navigationButtonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    // WM_DRAWITEM covers the entire client area. Native button erasure would
    // expose the system background before the finished image is copied below.
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, navigationButtonProc, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
}
void drawNavigationButton(const DRAWITEMSTRUCT *item, ui::TextSize size, const wchar_t *caption = nullptr) {
    auto r = item->rcItem;
    int width = r.right - r.left, height = r.bottom - r.top;
    auto memory = CreateCompatibleDC(item->hDC);
    auto bitmap = CreateCompatibleBitmap(item->hDC, width, height);
    if (!memory || !bitmap) {
        if (memory) DeleteDC(memory);
        if (bitmap) DeleteObject(bitmap);
        ui::drawButton(item, false, size, caption); return;
    }
    auto previous = SelectObject(memory, bitmap);
    SetWindowOrgEx(memory, r.left, r.top, nullptr);
    auto buffered = *item; buffered.hDC = memory;
    ui::drawButton(&buffered, false, size, caption);
    BitBlt(item->hDC, r.left, r.top, width, height, memory, r.left, r.top, SRCCOPY);
    SelectObject(memory, previous); DeleteObject(bitmap); DeleteDC(memory);
}
LRESULT CALLBACK scrollButtonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto &app = *(App *)data;
    if (msg == WM_LBUTTONDOWN) app.scrollButtonFocus = GetFocus();
    auto result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_LBUTTONUP) {
        // Reaching an edge disables the clicked button and can clear its focus.
        if (GetForegroundWindow() == app.hwnd && IsWindow(app.scrollButtonFocus) && IsWindowVisible(app.scrollButtonFocus))
            SetFocus(app.scrollButtonFocus);
        app.scrollButtonFocus = nullptr;
    }
    return result;
}
LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ui::DpiScope dpiScope(hwnd);
    auto *app = (App *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    try {
        if (msg == WM_CREATE) {
            app = (App *)((CREATESTRUCTW *)lp)->lpCreateParams; app->hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
            workspaces.push_back(app);
            ui::dpi = GetDpiForWindow(hwnd); ui::dark(hwnd);
            auto addButton = [&](int id, const wchar_t *text) { app->controls[id - Search] = ui::button(hwnd, text, id); };
            app->controls[Search - Search] = ui::edit(hwnd, L"Name, alias, address…", Search);
            app->controls[Quick - Search] = ui::edit(hwnd, L"user@hostname", Quick);
            SetWindowSubclass(app->control(Search), editProc, 1, (DWORD_PTR)app);
            SetWindowSubclass(app->control(Quick), editProc, 1, (DWORD_PTR)app);
            app->controls[HostList - Search] = ui::control(hwnd, L"LISTBOX", L"Saved hosts", HostList,
                LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP);
            SendMessageW(app->control(HostList), LB_SETITEMHEIGHT, 0, ui::px(65));
            SetWindowSubclass(app->control(HostList), editProc, 1, (DWORD_PTR)app);
            addButton(NavigationToggle, L"Hide hosts");
            app->controls[NavigationResize - Search] = ui::control(hwnd, L"STATIC", L"Resize hosts panel", NavigationResize, SS_NOTIFY | WS_TABSTOP);
            SetWindowSubclass(app->control(NavigationResize), navigationResizeProc, 1, (DWORD_PTR)app);
            addButton(NewFolder, L"+ Folder"); addButton(MoveHostUp, L"↑"); addButton(MoveHostDown, L"↓");
            for (int id : {NavigationToggle, NewFolder, MoveHostUp, MoveHostDown})
                SetWindowSubclass(app->control(id), navigationButtonProc, 1, 0);
            SetWindowTextW(app->control(MoveHostUp), L"Move up"); SetWindowTextW(app->control(MoveHostDown), L"Move down");
            addButton(TabsPrevious, L"‹"); addButton(TabsNext, L"›"); addButton(TabsList, L"All tabs ▾");
            SetWindowSubclass(app->control(TabsPrevious), scrollButtonProc, 1, (DWORD_PTR)app);
            SetWindowSubclass(app->control(TabsNext), scrollButtonProc, 1, (DWORD_PTR)app);
            addButton(FilesSession, L"Files");
            addButton(QuickConnect, L"Connect →"); addButton(HomeNew, L"+ Add a host"); addButton(HomePreview, L"Color preview →");
            addButton(Duplicate, L"Duplicate"); addButton(Reconnect, L"Reconnect");
            addButton(SessionSettings, L"Settings");
            addButton(LocalCmd, L"Command Prompt"); addButton(LocalPowerShell, L"PowerShell");
            addButton(SaveCurrent, L"Save host…");
            addButton(Split, L"Split");
            app->controls[CommandText-Search] = ui::edit(hwnd, L"Command · Enter to send", CommandText);
            SendMessageW(app->control(CommandText), EM_SETLIMITTEXT, 8192, 0);
            SetWindowSubclass(app->control(CommandText), editProc, 1, (DWORD_PTR)app);
            addButton(SendCommand, L"Send");
            app->controls[SendAll-Search] = ui::checkbox(hwnd, L"Send to targets", SendAll);
            app->controls[SyncInput-Search] = ui::checkbox(hwnd, L"Sync keyboard", SyncInput);
            addButton(Targets, L"Targets");
            app->tooltips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                0, 0, 0, 0, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(app->tooltips, TTM_SETMAXTIPWIDTH, 0, ui::px(440));
            SetWindowTheme(app->tooltips, L"", L"");
            SendMessageW(app->tooltips, TTM_SETTIPBKCOLOR, ui::raised, 0);
            SendMessageW(app->tooltips, TTM_SETTIPTEXTCOLOR, ui::bright, 0);
            SendMessageW(app->tooltips, WM_SETFONT, (WPARAM)ui::font(ui::TextSize::caption), FALSE);
            SendMessageW(app->tooltips, TTM_SETDELAYTIME, TTDT_INITIAL, 650);
            SendMessageW(app->tooltips, TTM_SETDELAYTIME, TTDT_RESHOW, 150);
            SendMessageW(app->tooltips, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
            for (int i = 0; i < wook::maxTabs; ++i) {
                TOOLINFOW tip{sizeof(tip)}; tip.uFlags = TTF_SUBCLASS; tip.hwnd = hwnd; tip.uId = 1000 + i;
                tip.lpszText = LPSTR_TEXTCALLBACKW; SendMessageW(app->tooltips, TTM_ADDTOOLW, 0, (LPARAM)&tip);
            }
            for (auto id : {sessionTip, statusTip}) {
                TOOLINFOW tip{sizeof(tip)}; tip.uFlags = TTF_SUBCLASS; tip.hwnd = hwnd; tip.uId = id;
                tip.lpszText = LPSTR_TEXTCALLBACKW; SendMessageW(app->tooltips, TTM_ADDTOOLW, 0, (LPARAM)&tip);
            }
            for (int id : {NavigationToggle, NavigationResize, NewFolder, MoveHostUp, MoveHostDown, Search, SessionSettings, TabsPrevious, TabsNext, TabsList,
                Quick, QuickConnect, HomeNew, HomePreview, LocalCmd, LocalPowerShell, FilesSession, Duplicate, Reconnect, Split,
                SaveCurrent, CommandText, SendCommand, SendAll, SyncInput, Targets}) {
                TOOLINFOW tip{sizeof(tip)}; tip.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                tip.hwnd = hwnd; tip.uId = (UINT_PTR)app->control(id); tip.lpszText = LPSTR_TEXTCALLBACKW;
                SendMessageW(app->tooltips, TTM_ADDTOOLW, 0, (LPARAM)&tip);
            }
            app->createMenu(); app->refresh(); app->layout(); SetTimer(hwnd, 1, 350, nullptr); return 0;
        }
        if (!app) return DefWindowProcW(hwnd, msg, wp, lp);
        switch (msg) {
        case WM_INITMENUPOPUP: app->updateMenu(); break;
        case WM_MENUCHAR:
            if (app->menuBar.contains((HMENU)lp)) return app->menuBar.mnemonic((HMENU)lp, LOWORD(wp));
            break;
        case WM_ENTERMENULOOP: {
            app->menuOpen = true;
            GUITHREADINFO info{sizeof(info)};
            app->menuFocus = GetGUIThreadInfo(0, &info) ? info.hwndFocus : GetFocus();
            break;
        }
        case WM_EXITMENULOOP:
            app->menuOpen = false; app->menuSelection(0);
            if (GetForegroundWindow() == hwnd && IsWindow(app->menuFocus) && IsWindowVisible(app->menuFocus) &&
                IsChild(hwnd, app->menuFocus)) SetFocus(app->menuFocus);
            app->menuFocus = nullptr;
            break;
        case WM_MENUSELECT:
            if (HIWORD(wp) == 0xffff || !app->menuBar.contains((HMENU)lp) || (HIWORD(wp) & MF_POPUP)) app->menuSelection(0);
            else app->menuSelection(LOWORD(wp));
            break;
        case WM_MEASUREITEM:
            if (app->menuBar.measure(*(MEASUREITEMSTRUCT *)lp)) return TRUE;
            break;
        case WM_NCPAINT: case WM_NCACTIVATE: {
            auto result = DefWindowProcW(hwnd, msg, wp, lp);
            app->menuBar.drawBorder();
            return result;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps); RECT r; GetClientRect(hwnd, &r);
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom));
            auto old = SelectObject(memory, bitmap); app->paint(memory);
            BitBlt(dc, 0,0,r.right,r.bottom,memory,0,0,SRCCOPY);
            SelectObject(memory, old); DeleteObject(bitmap); DeleteDC(memory); EndPaint(hwnd, &ps); return 0;
        }
        case WM_SIZE: if (wp != SIZE_MINIMIZED) app->layout(); return 0;
        case WM_GETMINMAXINFO: ((MINMAXINFO *)lp)->ptMinTrackSize = {ui::px(980), ui::px(740)}; return 0;
        case WM_DPICHANGED: {
            app->finishNavigationResize(false); app->clearConnectionTooltip();
            ui::dpi = HIWORD(wp); auto r = (RECT *)lp;
            for (auto control : app->controls) if (control) SendMessageW(control, WM_SETFONT, (WPARAM)ui::font(), TRUE);
            SendMessageW(app->control(HostList), LB_SETITEMHEIGHT, 0, ui::px(65));
            SendMessageW(app->tooltips, TTM_SETMAXTIPWIDTH, 0, ui::px(440));
            SendMessageW(app->tooltips, WM_SETFONT, (WPARAM)ui::font(ui::TextSize::caption), FALSE);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right-r->left,r->bottom-r->top,SWP_NOZORDER | SWP_NOACTIVATE);
            DrawMenuBar(hwnd); return 0;
        }
        case WM_CTLCOLORLISTBOX: case WM_CTLCOLOREDIT: {
            COLORREF color = msg == WM_CTLCOLORLISTBOX ? ui::panel : ui::raised;
            SetTextColor((HDC)wp, ui::text); SetBkColor((HDC)wp, color);
            static HBRUSH panel = CreateSolidBrush(ui::panel), raised = CreateSolidBrush(ui::raised);
            return (LRESULT)(msg == WM_CTLCOLORLISTBOX ? panel : raised);
        }
        case WM_DRAWITEM: {
            auto d = (DRAWITEMSTRUCT *)lp;
            if (d->CtlType == ODT_MENU) return app->menuBar.draw(*d) ? TRUE : DefWindowProcW(hwnd, msg, wp, lp);
            if (d->CtlID == HostList) {
                if (d->itemID >= app->connectionRows.size()) return TRUE;
                const auto &row = app->connectionRows[d->itemID];
                bool selected = d->itemState & ODS_SELECTED; ui::fill(d->hDC, d->rcItem, ui::panel);
                RECT r = d->rcItem; InflateRect(&r, -ui::px(3), -ui::px(3));
                int y = MulDiv(r.top, 96, ui::dpi);
                int right = MulDiv(r.right, 96, ui::dpi) - 8;
                if (row.profile < 0) {
                    ui::round(d->hDC, r, ui::tint(ui::accent, ui::panel, selected ? 16 : 7), selected ? ui::accent : ui::line, 8);
                    auto folder = std::find_if(app->folders.begin(), app->folders.end(), [&](const auto &f) { return f.name == row.folder; });
                    bool collapsed = folder != app->folders.end() && folder->collapsed && ui::value(app->control(Search)).empty();
                    ui::label(d->hDC, collapsed ? L"▸" : L"▾", ui::rect(6, y + 11, 22, 32), ui::TextSize::body, ui::accent, true, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    // Draw a folder shape instead of relying on an optional emoji font.
                    ui::round(d->hDC, ui::rect(32, y + 18, 12, 9), ui::accent, ui::accent, 3);
                    ui::round(d->hDC, ui::rect(32, y + 23, 24, 17), ui::accent, ui::accent, 3);
                    ui::fill(d->hDC, ui::rect(35, y + 27, 18, 1), ui::tint(ui::bright, ui::accent, 35));
                    ui::label(d->hDC, row.folder, ui::rect(66, y + 7, std::max(1, right - 66), 25), ui::TextSize::body, selected ? ui::bright : ui::text, true);
                    ui::label(d->hDC, L"Folder · " + std::to_wstring(row.count) + (row.count == 1 ? L" host" : L" hosts"),
                        ui::rect(66, y + 31, std::max(1, right - 66), 22), ui::TextSize::caption, ui::muted);
                } else {
                    const auto &p = app->profiles[row.profile];
                    int indent = p.group.empty() ? 0 : 28;
                    if (indent) {
                        bool lastChild = d->itemID + 1 >= app->connectionRows.size() ||
                            app->connectionRows[d->itemID + 1].profile < 0 || app->connectionRows[d->itemID + 1].folder != row.folder;
                        RECT guide{ui::px(22), d->rcItem.top, ui::px(23), lastChild ? ui::px(y + 29) : d->rcItem.bottom};
                        ui::fill(d->hDC, guide, ui::line);
                        ui::fill(d->hDC, ui::rect(23, y + 28, 12, 1), ui::line);
                        r.left += ui::px(indent);
                    }
                    if (selected) ui::round(d->hDC, r, ui::raised, ui::accent, 8);
                    ui::round(d->hDC, ui::rect(13 + indent, y + 12, 28, 33), ui::panel, ui::line, 6);
                    ui::label(d->hDC, L">_", ui::rect(13 + indent, y + 12, 28, 33), ui::TextSize::body, hostColor(p), true, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    ui::label(d->hDC, p.displayName(), ui::rect(50 + indent, y + 7, std::max(1, right - 50 - indent), 25), ui::TextSize::body, selected ? ui::bright : ui::text, true);
                    auto protocol = p.protocol; std::transform(protocol.begin(), protocol.end(), protocol.begin(), towupper);
                    std::wstring detail = protocol + L" · " + (p.user.empty() ? L"" : p.user + L"@") + p.host;
                    ui::label(d->hDC, detail, ui::rect(50 + indent, y + 31, std::max(1, right - 50 - indent), 22), ui::TextSize::caption, ui::muted);
                }
                if (d->itemState & ODS_FOCUS) { RECT f = r; InflateRect(&f,-3,-3); DrawFocusRect(d->hDC,&f); }
            } else if (d->CtlID == NavigationToggle)
                drawNavigationButton(d, ui::TextSize::section, app->navigationVisible ? L"‹" : L"›");
            else if (d->CtlID == MoveHostUp || d->CtlID == MoveHostDown)
                drawNavigationButton(d, ui::TextSize::body, d->CtlID == MoveHostUp ? L"↑" : L"↓");
            else if (d->CtlID == NewFolder) drawNavigationButton(d, ui::TextSize::body);
            else ui::drawButton(d, d->CtlID == QuickConnect,
                                  d->CtlID == TabsList ? ui::TextSize::caption : ui::TextSize::body);
            return TRUE;
        }
        case WM_COMMAND:
            if (!lp && HIWORD(wp) == 0) {
                app->updateMenu();
                auto state = GetMenuState(app->menuBar.handle(), LOWORD(wp), MF_BYCOMMAND);
                if (state == (UINT)-1 || app->menuBar.enabled(LOWORD(wp))) app->action(LOWORD(wp));
            }
            else if (LOWORD(wp) == Search && HIWORD(wp) == EN_CHANGE) app->filter();
            else if (LOWORD(wp) == HostList && HIWORD(wp) == LBN_DBLCLK) app->activateConnection();
            else if (LOWORD(wp) == HostList && HIWORD(wp) == LBN_SELCHANGE) app->hostActions();
            else if (HIWORD(wp) == BN_CLICKED) app->action(LOWORD(wp));
            return 0;
        case WM_NOTIFY: {
            auto header = (NMHDR *)lp;
            if (header->hwndFrom == app->tooltips && header->code == TTN_GETDISPINFOW) {
                app->tooltipText.clear();
                if (header->idFrom == connectionTip) {
                    app->tooltipText = app->connectionTooltip();
                    ((NMTTDISPINFOW *)lp)->lpszText = app->tooltipText.data(); return 0;
                }
                bool tabTip = header->idFrom >= 1000 && header->idFrom < 1000 + app->tabs.size();
                if (tabTip || (header->idFrom == sessionTip && app->active >= 0)) {
                    auto &tab = *app->tabs[tabTip ? header->idFrom - 1000 : app->active];
                    app->tooltipText = tab.profile.displayName();
                    if (tab.profile.protocol == L"local") app->tooltipText += L"\nLocal terminal";
                    else if (tab.preview) app->tooltipText += L"\nTerminal color preview";
                    else app->tooltipText += std::wstring(tab.files ? L"\nSFTP · " : L"\nTerminal · ") + (tab.profile.user.empty() ? L"" : tab.profile.user + L"@") + tab.profile.host + L":" + std::to_wstring(tab.profile.port);
                    ((NMTTDISPINFOW *)lp)->lpszText = app->tooltipText.data(); return 0;
                }
                if (header->idFrom == statusTip) {
                    if (auto host = app->selectedHost()) app->tooltipText = L"Selected host: " + host->displayName() + L"\n" + host->host + L":" + std::to_wstring(host->port);
                    else app->tooltipText = L"F10: Open menus\nCtrl+Shift+P: Find a saved connection";
                    ((NMTTDISPINFOW *)lp)->lpszText = app->tooltipText.data(); return 0;
                }
                int id = GetDlgCtrlID((HWND)header->idFrom);
                if (id == NavigationToggle) app->tooltipText = app->navigationVisible ? L"Hide hosts (Ctrl+Shift+H)" : L"Show hosts (Ctrl+Shift+H)";
                else if (id == NavigationResize) app->tooltipText = L"Drag to resize the hosts panel\nWhen focused, use Left / Right to resize or Home for the default width";
                else if (id == NewFolder) app->tooltipText = L"Create a folder for saved connections";
                else if (id == MoveHostUp || id == MoveHostDown) app->tooltipText = !ui::value(app->control(Search)).empty() ?
                    L"Clear search to change the saved order" : id == MoveHostUp ? L"Move selected host or folder up (Ctrl+Up)" : L"Move selected host or folder down (Ctrl+Down)";
                else if (id == Search) app->tooltipText = L"Search by name, alias, address, group or username (Ctrl+Shift+P)";
                else if (id == SessionSettings) app->tooltipText = L"Change settings for the active terminal";
                else if (id == TabsPrevious) app->tooltipText = L"Scroll to earlier tabs (or use the mouse wheel over the tab strip)";
                else if (id == TabsNext) app->tooltipText = L"Scroll to later tabs (or use the mouse wheel over the tab strip)";
                else if (id == TabsList) app->tooltipText = L"Show all open tabs and select one, including tabs outside the visible strip";
                else if (id == Quick) app->tooltipText = L"Quick connect · Enter user@hostname or ssh://user@hostname:port";
                else if (id == QuickConnect) app->tooltipText = L"Connect to the address in Quick connect";
                else if (id == HomeNew) app->tooltipText = L"Add a saved host";
                else if (id == HomePreview) app->tooltipText = L"Preview terminal colors without connecting to a server";
                else if (id == LocalCmd) app->tooltipText = L"Open a local Command Prompt terminal";
                else if (id == LocalPowerShell) app->tooltipText = L"Open a local PowerShell terminal";
                else if (id == FilesSession) app->tooltipText = L"Open SFTP files for the active SSH terminal";
                else if (id == Duplicate) app->tooltipText = L"Duplicate the active tab (Ctrl+Shift+D)";
                else if (id == Reconnect) app->tooltipText = L"Reconnect the active terminal (Ctrl+Shift+R)";
                else if (id == Split) app->tooltipText = L"Choose single, two, three or four terminal panes";
                else if (id == SaveCurrent) app->tooltipText = L"Save the active connection as a host";
                else if (id == CommandText) app->tooltipText = L"Type a command and press Enter to send\n" + app->commandStatus;
                else if (id == SendCommand) app->tooltipText = L"Send the command to the active pane, or to checked targets when Send to targets is enabled";
                else if (id == SendAll) app->tooltipText = L"Send commands to all selected, visible and connected target panes";
                else if (id == SyncInput) app->tooltipText = L"Synchronize keyboard input across selected, visible and connected target panes";
                else if (id == Targets) app->tooltipText = L"Choose which visible terminal panes receive shared commands and synchronized keyboard input";
                ((NMTTDISPINFOW *)lp)->lpszText = app->tooltipText.data();
                return 0;
            }
            break;
        }
        case WM_CONTEXTMENU: {
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            bool keyboard = p.x == -1;
            if (keyboard) {
                auto list = app->control(HostList); RECT r{};
                auto selected = SendMessageW(list, LB_GETCURSEL, 0, 0);
                if (selected >= 0 && SendMessageW(list, LB_GETITEMRECT, selected, (LPARAM)&r) != LB_ERR) {
                    p = {r.left + 30, r.top + 30}; ClientToScreen(list, &p);
                } else { GetWindowRect(list, &r); p = {r.left + 30, r.top + 30}; }
            }
            if ((HWND)wp == app->control(HostList)) {
                if (!keyboard) {
                    POINT local = p; ScreenToClient(app->control(HostList), &local);
                    auto item = SendMessageW(app->control(HostList), LB_ITEMFROMPOINT, 0, MAKELPARAM(local.x, local.y));
                    RECT row{};
                    bool hit = !HIWORD(item) && SendMessageW(app->control(HostList), LB_GETITEMRECT, LOWORD(item), (LPARAM)&row) != LB_ERR && PtInRect(&row, local);
                    SendMessageW(app->control(HostList), LB_SETCURSEL, hit ? LOWORD(item) : -1, 0); app->hostActions();
                }
                app->hostMenu(p);
            } else {
                POINT local=p; ScreenToClient(hwnd,&local);
                for (auto hit: app->hits) if (!hit.close && PtInRect(&hit.rect,local)) { app->tabMenu(hit.index,p); break; }
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if (app->active >= 0 && app->panes.size() > 1) {
                for (size_t i=0;i<app->panes.size();++i) {
                    auto r=app->paneRects[i]; RECT frame=ui::rect(r.x,r.y,r.width,r.height);
                    RECT zoom=ui::rect(r.x+r.width-62,r.y+8,53,28);
                    if (r.width > 0 && PtInRect(&frame,p)) for (size_t j=0;j<app->tabs.size();++j) if (app->tabs[j].get()==app->panes[i]) {
                        app->select((int)j); if (PtInRect(&zoom,p)) app->zoomPane(); return 0;
                    }
                }
            }
            if (PtInRect(&app->home,p)) { app->select(-1); return 0; }
            if (PtInRect(&app->plus,p)) { app->command(1); return 0; }
            for (auto it=app->hits.rbegin();it!=app->hits.rend();++it) if (PtInRect(&it->rect,p)) {
                int index=it->index; bool close=it->close;
                if (close) app->closeTab(index);
                else { app->dragTab=index; app->dragId=app->tabs[index]->id; app->dragStart=p; app->dragging=false; SetCapture(hwnd); app->select(index); }
                break;
            }
            return 0;
        }
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
            if (app->wheelTabs(msg, wp, lp)) return 0;
            break;
        case WM_APP + 48: case WM_APP + 49:
            return app->wheelTabs(msg == WM_APP + 48 ? WM_MOUSEWHEEL : WM_MOUSEHWHEEL, wp, lp);
        case WM_MOUSEMOVE:
            if (app->dragTab>=0 && (abs(GET_X_LPARAM(lp)-app->dragStart.x)>GetSystemMetrics(SM_CXDRAG) ||
                abs(GET_Y_LPARAM(lp)-app->dragStart.y)>GetSystemMetrics(SM_CYDRAG))) app->dragging=true;
            if (app->dragging) SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            return 0;
        case WM_CAPTURECHANGED: case WM_CANCELMODE:
            app->dragTab=-1; app->dragging=false;
            if (msg==WM_CANCELMODE && GetCapture()==hwnd) ReleaseCapture();
            return 0;
        case WM_KEYDOWN:
            if (wp==VK_ESCAPE && app->dragTab>=0) { ReleaseCapture(); return 0; }
            break;
        case WM_LBUTTONUP: {
            int from=app->dragTab>=0 ? app->tabIndex(app->dragId) : -1;
            bool dragging=app->dragging; app->dragTab=-1; app->dragging=false; ReleaseCapture();
            if (from>=0 && from<(int)app->tabs.size() && dragging) {
                POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                POINT screen=p; ClientToScreen(hwnd,&screen);
                auto target=GetAncestor(WindowFromPoint(screen),GA_ROOT);
                for (auto other:workspaces) if (other!=app && other->hwnd==target && IsWindowEnabled(target)) {
                    POINT local=screen; ScreenToClient(target,&local);
                    auto dpi=GetDpiForWindow(target);
                    if (local.x>=MulDiv(other->sidebar,(int)dpi,96) &&
                        local.y>=0 && local.y<MulDiv(52,(int)dpi,96)) app->moveTab(from,*other);
                    return 0;
                }
                RECT bounds{}; GetWindowRect(hwnd,&bounds);
                if (!PtInRect(&bounds,screen)) { app->detachTab(from,screen); return 0; }
                for (auto hit:app->hits) if (!hit.close && PtInRect(&hit.rect,p) && hit.index!=from) {
                    auto item=std::move(app->tabs[from]); app->tabs.erase(app->tabs.begin()+from);
                    app->tabs.insert(app->tabs.begin()+hit.index,std::move(item)); app->select(hit.index); break;
                }
            }
            return 0;
        }
        case WM_MBUTTONDOWN: {
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            for (auto hit:app->hits) if (!hit.close && PtInRect(&hit.rect,p)) { app->closeTab(hit.index); break; }
            return 0;
        }
        case WM_TIMER:
            app->poll();
#ifdef WOOK_UI_TEST
            if (!app->secondary && !GetPropW(hwnd,L"wShell.DragActive")) runUiSmoke(*app);
#endif
            return 0;
        case WM_APP + 42: app->attachTerminal((HWND)wp, (DWORD)lp); return 0;
        case WM_APP + 43: {
            if (lp) {
                bool owned=false;
                for (auto &t:app->tabs) if (t->terminal==(HWND)lp) owned=true;
                if (!owned) return 0;
            }
            app->command((int)wp); return 0;
        }
        case WM_APP + 46: {
            // Notifications can be queued across rapid clicks or arrive after
            // focus has moved to the command field. Read the actual owner.
            for (const auto &tab : app->tabs) if (tab->terminal == (HWND)wp) {
                app->refreshPaneFocus(); break;
            }
            return 0;
        }
        case WM_APP + 47: app->refreshPaneFocus(); return 0;
        case WM_APP + 50:
            for (const auto &tab : app->tabs) if (tab->terminal == (HWND)lp && IsWindowVisible(tab->terminal) &&
                !GetPropW(hwnd, L"wShell.DragActive")) {
                PostMessageW(hwnd, WM_SYSCOMMAND, SC_KEYMENU, wp); break;
            }
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) app->finishNavigationResize(false);
            PostMessageW(hwnd, WM_APP + 47, 0, 0); break;
        case WM_COPYDATA: {
            bool owned = false;
            for (auto &t : app->tabs) if (t->terminal == (HWND)wp) owned = true;
            auto *data = (const COPYDATASTRUCT *)lp;
            if (owned && data && data->dwData == WSHELL_INPUT_MESSAGE) { app->relayInput((HWND)wp, data); return TRUE; }
            if (!owned || !data || data->dwData != 44 || !data->lpData || data->cbData < 2 || data->cbData > 101) return FALSE;
            auto *name = (const char *)data->lpData;
            if (name[data->cbData - 1] != '\0') return FALSE;
            auto session = wook::wide(std::string(name, data->cbData - 1));
            app->refresh();
            for (auto &profile : app->profiles) if (profile.name == session) {
                Profile copy = profile; app->connect(copy, true); return TRUE;
            }
            return FALSE;
        }
        case WM_SETFOCUS:
            if (!app->menuOpen) app->focusActive();
            break;
        case WM_CLOSE: {
            if (GetPropW(hwnd,L"wShell.DragActive")) return 0;
            bool live=false; for (auto &tab:app->tabs) if (!tab->ended && !tab->preview) live=true;
            if (live && wsWorkspaceCloseDialog(hwnd)!=IDYES) return 0;
            for (auto &tab:app->tabs) if (IsWindow(tab->terminal)) PostMessageW(tab->terminal,WM_CLOSE,0,0);
            DestroyWindow(hwnd); return 0;
        }
        case wook::launchRelayMessage: {
            auto request = app->launchRelay ? app->launchRelay->take() : nullptr;
            if (!request) return 0;
            ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(hwnd);
            if (request->mode == wook::LaunchRequest::Mode::connect) app->launch(*request);
            return 0;
        }
        case WM_DESTROY:
            app->menuBar.destroy();
            std::erase(workspaces,app);
            if (app->launchRelay) {
                if (workspaces.empty()) app->launchRelay->stop();
                else { workspaces.front()->launchRelay=app->launchRelay; app->launchRelay->retarget(workspaces.front()->hwnd); }
                app->launchRelay=nullptr;
            }
            if (app->tooltips) DestroyWindow(app->tooltips);
            KillTimer(hwnd,1); if (workspaces.empty()) PostQuitMessage(0); return 0;
        }
    } catch (const std::exception &e) { ui::error(hwnd,e); }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
#ifdef WOOK_UI_TEST
#include "../tests/ui_smoke.inc"
#endif
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int show) {
    try {
        SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        auto command = std::wstring_view(commandLine);
        bool terminal = command == L"--terminal" || command.starts_with(L"--terminal ");
#ifdef WOOK_UI_TEST
        bool fontProbe = command == L"--font-probe";
        bool keyImportProbe = !terminal && GetEnvironmentVariableW(L"WOOK_TEST_KEY_IMPORT_ONLY", nullptr, 0);
        if (!terminal && !fontProbe) {
            auto isolated = wook::executableDirectory() + (keyImportProbe ? L"\\data" :
                L"\\ui-data-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
            SetEnvironmentVariableW(L"WOOK_DATA_DIR", isolated.c_str());
            fontPresentBeforeLoad = testFontEnumerable();
        }
#endif
        wshellLoadFonts();
        wsInitializeMessageDialogs();
#ifdef WOOK_UI_TEST
        if (fontProbe) return testFontEnumerable() ? 0 : 2;
        if (keyImportProbe) return runKeyImportTest();
#endif
        if (terminal) {
            auto arguments = wook::utf8(std::wstring(command));
            return wshellTerminalMain(instance, nullptr, arguments.data(), show);
        }
        struct OleScope {
            HRESULT result = OleInitialize(nullptr);
            ~OleScope() { if (SUCCEEDED(result)) OleUninitialize(); }
        } ole;
        if (FAILED(ole.result)) throw std::runtime_error("Cannot initialize file drag and drop.");
        auto launch = wook::parseLaunchCommand(GetCommandLineW());
        if (launch.mode == wook::LaunchRequest::Mode::help) {
            wsMessageBoxW(nullptr, wook::launchHelp, L"wShell · Launch arguments", MB_OK | MB_ICONINFORMATION); return 0;
        }
        wook::readLaunchPassword(launch);
        std::unique_ptr<wook::LaunchRelay> relay;
#ifndef WOOK_UI_TEST
        if (launch.mode != wook::LaunchRequest::Mode::preview) {
            relay = std::make_unique<wook::LaunchRelay>();
            if (relay->forward(launch)) return 0;
        }
#endif
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES}; InitCommonControlsEx(&controls);
        App app; app.directory=wook::executableDirectory();
        app.launchRelay = relay.get();
        app.navigationVisible = wook::loadNavigationVisible();
        app.navigationPreferredWidth = wook::loadNavigationWidth();
        app.sidebar = app.navigationVisible ? app.navigationPreferredWidth : sidebarCollapsed;
        std::wstring migrationError;
        if (!GetEnvironmentVariableW(L"WOOK_DATA_DIR", nullptr, 0)) {
            try { wook::migrateLegacySettings(app.directory + L"\\data"); }
            catch (const std::exception &error) {
                migrationError = L"Your previous data could not be fully imported. The original data folder is unchanged.\n\n" + wook::wide(error.what());
            }
        }
        wook::initializeDefaults();
        app.job=CreateJobObjectW(nullptr,nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!app.job || !SetInformationJobObject(app.job,JobObjectExtendedLimitInformation,&limit,sizeof(limit)))
            throw std::runtime_error("Cannot initialize process supervision.");
        WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc=windowProc; wc.hInstance=instance; wc.lpszClassName=L"WookShellMain";
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.hIcon=(HICON)LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,GetSystemMetrics(SM_CXICON),GetSystemMetrics(SM_CYICON),LR_SHARED);
        wc.hIconSm=(HICON)LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED);
        RegisterClassExW(&wc); ui::dpi=GetDpiForSystem();
        HWND hwnd=CreateWindowExW(0,wc.lpszClassName,L"wShell",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                                  CW_USEDEFAULT,CW_USEDEFAULT,ui::px(1230),ui::px(820),nullptr,nullptr,instance,&app);
        if (!hwnd) throw std::runtime_error("Cannot create the application window.");
        if (relay) relay->start(hwnd);
        ShowWindow(hwnd,show); UpdateWindow(hwnd);
        if (!migrationError.empty()) wsMessageBoxW(hwnd, migrationError.c_str(), L"wShell · Data migration", MB_OK | MB_ICONEXCLAMATION);
        if (launch.mode == wook::LaunchRequest::Mode::preview) app.action(Preview);
        else if (launch.mode == wook::LaunchRequest::Mode::connect) {
            app.launch(launch);
            launch.clearPassword();
        } else SetFocus(app.control(Quick));
        MSG msg;
        while (GetMessageW(&msg,nullptr,0,0)>0) {
            auto root = GetAncestor(msg.hwnd, GA_ROOT);
            App *current = nullptr;
            for (auto candidate : workspaces) if (candidate->hwnd == root) current = candidate;
            if (!current) { TranslateMessage(&msg); DispatchMessageW(&msg); continue; }
            ui::DpiScope dpiScope(current->hwnd);
            bool consumed=false;
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && current->navigationResizing) {
                current->finishNavigationResize(false); consumed = true;
            }
            if (msg.message == WM_MOUSEWHEEL || msg.message == WM_MOUSEHWHEEL)
                consumed = current->wheelTabs(msg.message, msg.wParam, msg.lParam);
            if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN || msg.message == WM_KEYUP || msg.message == WM_SYSKEYUP) {
                bool ctrl = GetKeyState(VK_CONTROL) & 0x8000, shift = GetKeyState(VK_SHIFT) & 0x8000, alt = GetKeyState(VK_MENU) & 0x8000;
                auto menuKey = wsMenuAccessKey((unsigned)msg.wParam, ctrl, shift, alt);
                if (menuKey >= 0) {
                    if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) && !(msg.lParam & (1LL << 30)) &&
                        !GetPropW(current->hwnd, L"wShell.DragActive"))
                        PostMessageW(current->hwnd, WM_SYSCOMMAND, SC_KEYMENU, menuKey);
                    consumed = true;
                }
            }
            if (!consumed && (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN)) {
                bool ctrl=GetKeyState(VK_CONTROL)&0x8000, shift=GetKeyState(VK_SHIFT)&0x8000, alt=GetKeyState(VK_MENU)&0x8000;
                int command=0;
                if (ctrl && msg.wParam==VK_TAB) command=shift?6:5;
                else if (ctrl && shift && msg.wParam=='T') command=1;
                else if (ctrl && shift && msg.wParam=='D') command=2;
                else if (ctrl && shift && msg.wParam=='W') command=3;
                else if (ctrl && shift && msg.wParam=='R') command=4;
                else if (ctrl && shift && msg.wParam=='P') command=7;
                else if (ctrl && shift && msg.wParam=='L') command=10;
                else if (ctrl && shift && msg.wParam=='S') command=11;
                else if (ctrl && shift && msg.wParam==VK_RETURN) command=12;
                else if (ctrl && shift && msg.wParam=='B') command=13;
                else if (ctrl && shift && msg.wParam=='K') command=14;
                else if (ctrl && shift && msg.wParam=='H') command=15;
                else if (ctrl && alt && msg.wParam>=VK_LEFT && msg.wParam<=VK_DOWN) command=30+(int)(msg.wParam-VK_LEFT);
                else if (alt && msg.wParam>='1' && msg.wParam<='9') command=20+(int)(msg.wParam-'1');
                else if (msg.wParam==VK_F11) command=8;
                if (command) {
                    try { current->command(command); } catch (const std::exception &e) { ui::error(current->hwnd,e); }
                    consumed=true;
                }
            }
            if (!consumed && !IsDialogMessageW(current->hwnd,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
        std::vector<App *> all{&app};
        for (auto &window : detachedWorkspaces) all.push_back(window.get());
        for (auto window : all) for (auto &tab:window->tabs) if (tab->process) WaitForSingleObject(tab->process,200);
        CloseHandle(app.job);
        for (auto window : all) for (auto &tab:window->tabs) if (tab->transient) {
            wchar_t *path=wsPath(L"sessions",wook::utf8(tab->storageName).c_str()); wsRemove(path); free(path);
        }
        for (auto &[key,font]:ui::fonts) DeleteObject(font);
        return 0;
    } catch (const std::exception &e) { ui::error(nullptr,e); return 1; }
}
