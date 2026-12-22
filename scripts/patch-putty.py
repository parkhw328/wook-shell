"""Apply small, checked integration patches to the pinned upstream archive."""
from pathlib import Path
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / ".deps/putty"


def replace(text, old, new):
    if text.count(old) != 1:
        raise RuntimeError(f"Upstream patch context changed: {old[:90]!r}")
    return text.replace(old, new)


with zipfile.ZipFile(ROOT / ".tools/downloads/putty-src.zip") as archive:
    def original(name):
        return archive.read(name).decode("utf-8").replace("\r\n", "\n")

    # A new key makes the clipboard-first default apply to old saved sessions
    # without rewriting their settings. Explicit opt-out is persisted normally.
    conf_header = replace(original("conf.h"), "CONF_OPTION(no_mouse_rep,", '''CONF_OPTION(wshell_mouse_clipboard,
    VALUE_TYPE(BOOL),
    DEFAULT_BOOL(true),
    SAVE_KEYWORD("WookMouseClipboard"),
)
CONF_OPTION(no_mouse_rep,''')
    # Older saved sessions contain PuTTY's true ScrollOnDisp default. Use a
    # wShell key so those sessions also retain manually viewed history, while
    # the existing scrollback checkbox can still opt in and persist that choice.
    conf_header = replace(conf_header, '''CONF_OPTION(scroll_on_disp,
    VALUE_TYPE(BOOL),
    DEFAULT_BOOL(true),
    SAVE_KEYWORD("ScrollOnDisp"),
)''', '''CONF_OPTION(scroll_on_disp,
    VALUE_TYPE(BOOL),
    DEFAULT_BOOL(false),
    SAVE_KEYWORD("WookScrollOnDisp"),
)''')
    # Upgrade old ScrollOnKey=false defaults without rewriting session files.
    # The existing checkbox persists explicit opt-out under the new key.
    conf_header = replace(conf_header, '''CONF_OPTION(scroll_on_key,
    VALUE_TYPE(BOOL),
    DEFAULT_BOOL(false),
    SAVE_KEYWORD("ScrollOnKey"),
)''', '''CONF_OPTION(scroll_on_key,
    VALUE_TYPE(BOOL),
    DEFAULT_BOOL(true),
    SAVE_KEYWORD("WookScrollOnKey"),
)''')
    # Old sessions saved PuTTY's default, which discards Shift on arrows.
    # A wShell-specific key upgrades that default while preserving an explicit
    # choice of legacy Ctrl-toggles-app-mode made in the updated settings UI.
    conf_header = replace(conf_header, '''CONF_OPTION(sharrow_type,
    VALUE_TYPE(INT),
    DEFAULT_INT(SHARROW_APPLICATION),
    SAVE_KEYWORD("ShiftedArrowKeys"),''', '''CONF_OPTION(sharrow_type,
    VALUE_TYPE(INT),
    DEFAULT_INT(SHARROW_BITMAP),
    SAVE_KEYWORD("WookShiftedArrowKeys"),''')
    (SOURCE / "conf.h").write_text(conf_header, encoding="utf-8")
    terminal_header = replace(original("terminal/terminal.h"), "struct terminal_tag {", "struct terminal_tag {\n    uint64_t wshell_paste_epoch;\n    size_t wshell_local_paste_pending;\n    void (*wshell_input)(void *, int, int, const void *, int);\n    void *wshell_input_context;")
    terminal_header = replace(terminal_header, "void term_release_line(termline *line);",
                              "void term_release_line(termline *line);\n\nbool wshellApplicationMouse(Terminal *term);\nvoid wshellCopySelection(Terminal *term, int clipboard);")
    (SOURCE / "terminal/terminal.h").write_text(terminal_header, encoding="utf-8")
    terminal = original("terminal/terminal.c")
    terminal = replace(terminal, "void term_request_paste(Terminal *term, int clipboard)", '''void wshellCopySelection(Terminal *term, int clipboard)
{
    term_request_copy(term, &clipboard, 1);
    deselect(term);
    term_schedule_update(term);
}

void term_request_paste(Terminal *term, int clipboard)''')
    # Modified arrows use CSI even when an application enables DECCKM. The
    # upstream ordering otherwise discards modifiers (and consumes Alt).
    # Keep unmodified application arrows, VT52 and the legacy mode unchanged.
    terminal = replace(terminal, r'''        if (app_flg)
            p += sprintf(p, "\x1BO%c", xkey);
        else if (bitmap)
            p += sprintf(p, "\x1B[1;%d%c", bitmap, xkey);''', r'''        if (bitmap)
            p += sprintf(p, "\x1B[1;%d%c", bitmap, xkey);
        else if (app_flg)
            p += sprintf(p, "\x1BO%c", xkey);''')
    for signature, notify in [
        ("void term_keyinputw(Terminal *term, const wchar_t *widebuf, int len)", "1, 0, widebuf, len"),
        ("void term_keyinput(Terminal *term, int codepage, const void *str, int len)", "2, codepage, str, len"),
        ("void term_do_paste(Terminal *term, const wchar_t *data, size_t len)", "3, 0, data, (int)len")]:
        terminal = replace(terminal, signature + "\n{", signature + "\n{\n    if (term->wshell_input) term->wshell_input(term->wshell_input_context, " + notify + ");")
    # Ctrl+C can return to a shell without an alternate-screen exit. Stop the
    # producer at the actual ETX input boundary, including mirrored input.
    # Preserve encoding flags; a later explicit mouse enable resumes reporting.
    terminal = replace(terminal, "void term_keyinputw(Terminal *term, const wchar_t *widebuf, int len)", """static void wshellInterruptMouse(Terminal *term)
{
    /* Invalidate clipboard reads that have not arrived yet, too. */
    term->wshell_paste_epoch++;
    term->wshell_local_paste_pending = 0;
    term->xterm_mouse = 0;
    term->mouse_is_down = 0;
    term->raw_mouse_reported_x = term->raw_mouse_reported_y = -1;
    term_update_raw_mouse_mode(term);
}

void term_keyinputw(Terminal *term, const wchar_t *widebuf, int len)""")
    terminal = replace(terminal, "void term_keyinputw(Terminal *term, const wchar_t *widebuf, int len)\n{",
                       "void term_keyinputw(Terminal *term, const wchar_t *widebuf, int len)\n{\n    if (len == 1 && widebuf[0] == 3) wshellInterruptMouse(term);")
    terminal = replace(terminal, "void term_keyinput(Terminal *term, int codepage, const void *str, int len)\n{",
                       "void term_keyinput(Terminal *term, int codepage, const void *str, int len)\n{\n    if (len == 1 && ((const unsigned char *)str)[0] == 3) wshellInterruptMouse(term);")
    terminal = replace(terminal,
                       "    term_do_paste(term, term->last_selected_text, term->last_selected_len);",
                       "    if (!term->wshell_local_paste_pending) return;\n    term->wshell_local_paste_pending--;\n    term_do_paste(term, term->last_selected_text, term->last_selected_len);")
    terminal = replace(terminal,
                       "        queue_toplevel_callback(paste_from_clip_local, term);",
                       "        term->wshell_local_paste_pending++;\n        queue_toplevel_callback(paste_from_clip_local, term);")
    # Keep buttons and pointer motion local in clipboard-priority mode.
    # Only the wheel reaches a live alternate-screen application; Shift
    # continues to scroll terminal history. Explicit opt-out stays upstream.
    terminal = replace(terminal,
                       "    bool want_raw = (term->xterm_mouse != 0 && !term->xterm_mouse_forbidden);",
                       "    bool want_raw = (term->xterm_mouse != 0 && !term->xterm_mouse_forbidden &&\n                     !conf_get_bool(term->conf, CONF_wshell_mouse_clipboard));")
    terminal = replace(terminal, "void term_mouse(Terminal *term, Mouse_Button braw, Mouse_Button bcooked,", '''bool wshellApplicationMouse(Terminal *term)
{
    return conf_get_bool(term->conf, CONF_wshell_mouse_clipboard) &&
        term->alt_which != 0 && term->disptop == 0 &&
        term->xterm_mouse != 0 && !term->no_mouse_rep;
}

void term_mouse(Terminal *term, Mouse_Button braw, Mouse_Button bcooked,''')
    terminal = replace(terminal, "                      !term->no_mouse_rep &&", '''                      !term->no_mouse_rep &&
                      (!conf_get_bool(term->conf, CONF_wshell_mouse_clipboard) ||
                       (wshellApplicationMouse(term) && !shift &&
                        (braw == MBT_WHEEL_UP || braw == MBT_WHEEL_DOWN ||
                         braw == MBT_WHEEL_LEFT || braw == MBT_WHEEL_RIGHT))) &&''')
    # A crashed/interrupted TUI can leave mouse reporting enabled when it
    # returns to the shell. Reset at explicit alternate-screen exit only.
    for clear, reset in [("false", "false"), ("true", "true"), ("true", "false")]:
        call = f"            swap_screen(term, term->no_alt_screen ? 0 : state, {clear}, {reset});"
        terminal = replace(terminal, call, """            if (!state && term->alt_which && !term->no_alt_screen) {
                term->xterm_mouse = 0;
                term->xterm_extended_mouse = false;
                term->urxvt_extended_mouse = false;
                term_update_raw_mouse_mode(term);
            }
""" + call)
    (SOURCE / "terminal/terminal.c").write_text(terminal, encoding="utf-8")
    conpty = original("windows/conpty.c")
    conpty = replace(conpty, "    HANDLE outpipe, inpipe, hprocess;",
                     "    HANDLE outpipe, inpipe, hprocess;\n    HANDLE consoleInput;\n    bool consoleAttached;")
    conpty = replace(conpty, "static void conpty_terminate(ConPTY *conpty)", '''static BOOL WINAPI wookConsoleControl(DWORD event)
{
    /* The engine hosts the console; only its clients handle these signals. */
    return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT;
}

static void wookConsoleDetach(ConPTY *conpty)
{
    if (conpty->consoleInput != INVALID_HANDLE_VALUE) {
        CloseHandle(conpty->consoleInput);
        conpty->consoleInput = INVALID_HANDLE_VALUE;
    }
    if (conpty->consoleAttached) {
        FreeConsole();
        conpty->consoleAttached = false;
    }
}

static void conpty_terminate(ConPTY *conpty)''')
    conpty = replace(conpty, "static void conpty_terminate(ConPTY *conpty)\n{",
                     "static void conpty_terminate(ConPTY *conpty)\n{\n    wookConsoleDetach(conpty);")
    conpty = replace(conpty, "    conpty->exited = true;", "    conpty->exited = true;\n    wookConsoleDetach(conpty);")
    conpty = replace(conpty, "    conpty->pseudoconsole = pcon;", '''    conpty->pseudoconsole = pcon;
    /* Each local tab has its own engine process. Do not retain the launcher's
     * console. The child is not necessarily attached until its first output. */
    conpty->consoleInput = INVALID_HANDLE_VALUE;
    FreeConsole();''')
    conpty = replace(conpty, "    conpty->bufsize = handle_write(conpty->out, buf, len);", '''    if (len == 1 && buf[0] == 3) {
        /* Attach only to our own live child. Ignore Ctrl+C in the engine,
         * after child creation so CMD does not inherit the ignored signal. */
        if (!conpty->consoleAttached && !conpty->exited &&
            AttachConsole(GetProcessId(conpty->hprocess))) {
            conpty->consoleAttached = true;
            if (SetConsoleCtrlHandler(wookConsoleControl, TRUE))
                conpty->consoleInput = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (conpty->consoleInput == INVALID_HANDLE_VALUE)
                wookConsoleDetach(conpty);
        }
        DWORD mode;
        if (GetConsoleMode(conpty->consoleInput, &mode) &&
            (mode & ENABLE_PROCESSED_INPUT))
            FlushConsoleInputBuffer(conpty->consoleInput);
    }
    conpty->bufsize = handle_write(conpty->out, buf, len);''')
    (SOURCE / "windows/conpty.c").write_text(conpty, encoding="utf-8")
    window = original("windows/window.c")
    window = replace(window, "                if (wgs->send_raw_mouse &&", '''                if ((wgs->send_raw_mouse ||
                     (wshellApplicationMouse(wgs->term) && !shift_pressed)) &&''')
    window = replace(window, "    if (conf_get_bool(conf, CONF_mouseautocopy)) {",
                     "    if (conf_get_bool(conf, CONF_wshell_mouse_clipboard) || conf_get_bool(conf, CONF_mouseautocopy)) {")
    window = replace(window, "    switch (conf_get_int(conf, CONF_mousepaste)) {",
                     "    switch (conf_get_bool(conf, CONF_wshell_mouse_clipboard) ? CLIPUI_EXPLICIT : conf_get_int(conf, CONF_mousepaste)) {")
    window = replace(window, "static Mouse_Button translate_button(WinGuiSeat *wgs, Mouse_Button button)\n{", '''static Mouse_Button translate_button(WinGuiSeat *wgs, Mouse_Button button)
{
    if (conf_get_bool(wgs->conf, CONF_wshell_mouse_clipboard)) {
        if (button == MBT_LEFT) return MBT_SELECT;
        if (button == MBT_RIGHT) return MBT_PASTE;
        if (button == MBT_MIDDLE) return MBT_EXTEND;
    }''')
    window = replace(window, '''        if (message == WM_RBUTTONDOWN &&
            ((wParam & MK_CONTROL) ||
             (conf_get_int(wgs->conf, CONF_mouse_is_xterm) == MOUSE_WINDOWS))) {
            POINT cursorpos;

            /* Just in case this happened in mid-select */
            term_cancel_selection_drag(wgs->term);

            show_mouseptr(wgs, true);    /* make sure pointer is visible */
            GetCursorPos(&cursorpos);
            TrackPopupMenu(wgs->popup_menus[CTXMENU].menu,
                           TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
                           cursorpos.x, cursorpos.y,
                           0, hwnd, NULL);
            break;
        }''', '''        if (message == WM_RBUTTONUP && wgs->wshell_local_right_click) {
            wgs->wshell_local_right_click = false;
            return 0;
        }
        if (message == WM_RBUTTONDOWN) {
            POINT point = { X_POS(lParam), Y_POS(lParam) };
            if (wookRightButtonDown(wgs, wParam, is_alt_pressed(), point))
                return 0;
        }''')
    # Any-event tracking also reports passive motion. Preserve modifiers here
    # so Shift override suppresses it just as it suppresses clicks and drags.
    window = replace(window, '''            term_mouse(wgs->term, MBT_NOTHING, MBT_NOTHING, MA_MOVE,
                       TO_CHR_X(X_POS(lParam)),
                       TO_CHR_Y(Y_POS(lParam)), false,
                       false, false);''', '''            term_mouse(wgs->term, MBT_NOTHING, MBT_NOTHING, MA_MOVE,
                       TO_CHR_X(X_POS(lParam)),
                       TO_CHR_Y(Y_POS(lParam)), wParam & MK_SHIFT,
                       wParam & MK_CONTROL, is_alt_pressed());''')
    # Both initial and idle focus checks must recognise embedded child windows.
    focus_check = "term_set_focus(wgs->term, GetForegroundWindow() == wgs->term_hwnd);"
    if window.count(focus_check) != 2:
        raise RuntimeError("Upstream terminal focus checks changed")
    window = window.replace(focus_check, "term_set_focus(wgs->term, wookWindowHasFocus(wgs->term_hwnd));")
    window = replace(window, "                    term_keyinput(wgs->term, -1, buf, len);",
                     "                    wookTranslatedKey(wgs, message, wParam, lParam, buf, len);")
    window = replace(window, "int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)",
                     "int WINAPI wshellTerminalMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)")
    window = replace(window, "HINSTANCE hinst;", '#include "wook-window.h"\n\nHINSTANCE hinst;')
    # Reading the clipboard may block on another process. A request made before
    # Ctrl+C must not turn into a new paste after the foreground command exits.
    window = replace(window, "    HWND hwnd = (HWND)param;", "    WsClipboardRequest *request = param;\n    HWND hwnd = request->hwnd;")
    for unicode in ("true", "false"):
        window = replace(window,
                         f"            SendMessage(hwnd, WM_GOT_CLIPDATA,\n                        (WPARAM){unicode}, (LPARAM)clipdata);",
                         f"            request->data = clipdata;\n            SendMessage(hwnd, WM_GOT_CLIPDATA,\n                        (WPARAM){unicode}, (LPARAM)request);")
    window = replace(window, "        CloseClipboard();\n    }\n\n    return 0;\n}",
                     "        CloseClipboard();\n    }\n\n    sfree(request);\n    return 0;\n}")
    window = replace(window, "      case WM_GOT_CLIPDATA:\n        process_clipdata(wgs, (HGLOBAL)lParam, wParam);\n        return 0;",
                     "      case WM_GOT_CLIPDATA: {\n        const WsClipboardRequest *request = (const WsClipboardRequest *)lParam;\n        if (wookClipboardCurrent(wgs, request))\n            process_clipdata(wgs, request->data, wParam);\n        return 0;\n      }")
    window = replace(window, "    DWORD in_threadid; /* required for Win9x */", "    WsClipboardRequest *request = snew(WsClipboardRequest);\n    request->hwnd = wgs->term_hwnd;\n    request->epoch = wgs->term->wshell_paste_epoch;\n    request->data = NULL;\n    DWORD in_threadid; /* required for Win9x */")
    window = replace(window, "                                  wgs->term_hwnd, 0, &in_threadid);", "                                  request, 0, &in_threadid);")
    window = replace(window, "        CloseHandle(hThread);          /* we don't need the thread handle */", "        CloseHandle(hThread);          /* we don't need the thread handle */\n    else\n        sfree(request);")
    window = replace(window, "    SetWindowLongPtr(wgs->term_hwnd, GWLP_USERDATA, (LONG_PTR)wgs);",
                     """    SetWindowLongPtr(wgs->term_hwnd, GWLP_USERDATA, (LONG_PTR)wgs);
    wsSetEngineDialogHost(wgs->term_hwnd, wookParent);
    wgs->wshell_ime = wsImeCreate(wgs->term_hwnd, wookImeSend, mk_wcwidth, wgs);
    SetWindowLongPtr(wgs->term_hwnd, GWL_STYLE, GetWindowLongPtr(wgs->term_hwnd, GWL_STYLE) | WS_CLIPCHILDREN);""")
    window = replace(window, "static void wgs_cleanup(WinGuiSeat *wgs)\n{",
                     "static void wgs_cleanup(WinGuiSeat *wgs)\n{\n    wsImeDestroy(wgs->wshell_ime);")
    window = replace(window, "    ImmSetCompositionWindow(hIMC, &cf);",
                     "    ImmSetCompositionWindow(hIMC, &cf);\n    wookImePosition(wgs);")
    window = replace(window, "    if (cx == wgs->caret_x && cy == wgs->caret_y)\n        return;",
                     "    if (cx == wgs->caret_x && cy == wgs->caret_y) {\n        /* Font or DPI can change even at the same pixel position. */\n        wookImePosition(wgs);\n        return;\n    }")
    # WM_IME_CHAR is UTF-16 in a Unicode window, not a pair of legacy DBCS bytes.
    window = replace(window, "      case WM_IME_CHAR:\n        if (wParam & 0xFF00) {",
                     "      case WM_IME_CHAR:\n        if (unicode_window)\n            return WndProc(hwnd, WM_CHAR, wParam, lParam);\n        if (wParam & 0xFF00) {")
    # Do not keep a consumed high surrogate around for an unrelated later input.
    window = replace(window, "                term_keyinputw(wgs->term, pair, 2);",
                     "                wgs->pending_surrogate = 0;\n                term_keyinputw(wgs->term, pair, 2);")
    window = replace(window, "                term_keyinputw(wgs->term, &c, 1);",
                     "                wgs->pending_surrogate = 0;\n                term_keyinputw(wgs->term, &c, 1);")
    window = replace(window, "        run_toplevel_callbacks();",
                     "        run_toplevel_callbacks();\n        wookSftpResumeInput(wgs);")
    window = replace(window, "    dll_hijacking_protection();", "    dll_hijacking_protection();\n    wookWindowInit();")
    # Sizing a hidden engine before SetParent must not steal focus from a pending dialog.
    window = replace(window, "SWP_NOREDRAW | SWP_NOZORDER);",
                     "SWP_NOREDRAW | SWP_NOZORDER | (wookParent || wookSftp ? SWP_NOACTIVATE : 0));")
    window = replace(window, "    ShowWindow(wgs->term_hwnd, show);\n    SetForegroundWindow(wgs->term_hwnd);",
                     "    if (!wookParent && !wookSftp) {\n        ShowWindow(wgs->term_hwnd, show);\n        SetForegroundWindow(wgs->term_hwnd);\n    }")
    window = replace(window, "    gui_terminal_ready(wgs->term_hwnd, &wgs->seat, wgs->backend);",
                     "    wookWindowAttach(wgs->term_hwnd);\n    if (wookParent) reset_window(wgs, 2);\n    gui_terminal_ready(wgs->term_hwnd, &wgs->seat, wgs->backend);")
    window = replace(window, "    gui_term_process_cmdline(wgs->conf, cmdline);",
                     """    gui_term_process_cmdline(wgs->conf, cmdline);
    /* All wShell sessions stay independent of installed agents and sharing services. */
    wookIndependentConf(wgs->conf);
    if (wookParent) conf_set_bool(wgs->conf, CONF_warn_on_close, false);""")
    window = replace(window, "static void start_backend(WinGuiSeat *wgs)\n{",
                     "static void wookIndependentConf(Conf *conf);\nstatic void wookResetPassword(void);\n\nstatic void start_backend(WinGuiSeat *wgs)\n{\n    wookResetPassword();\n    wookIndependentConf(wgs->conf);")
    window = replace(window, "    spr = cmdline_get_passwd_input(p, &wgs->cmdline_get_passwd_state, true);",
                     "    if (wookSavedPassword(wgs->conf, p)) return SPR_OK;\n    if (wookSftp) return wookSftpPrompt(p);\n    spr = cmdline_get_passwd_input(p, &wgs->cmdline_get_passwd_state, true);")
    window = replace(window, '    char *title = dupprintf("%s Fatal Error", appname);\n    show_mouseptr(wgs, true);\n    MessageBox(wgs->term_hwnd, msg, title, MB_ICONERROR | MB_OK);', '''    char *title = dupprintf("%s Connection Error", appname);
    char *auth_help = NULL;
    if (strstr(msg, "No supported authentication methods available")) {
        auth_help = dupprintf("%s\\n\\nCheck the server's allowed methods above. For publickey authentication, select the matching private key in Edit host > Public key authentication.\\n\\nRegister its public .pub key on the server for this username. A .pub file alone cannot sign in. Import PEM/OpenSSH keys in the wShell key manager and save a PPK private key. GSSAPI requires a separately configured organization account.", msg);
    }
    show_mouseptr(wgs, true);
    MessageBox(wgs->term_hwnd, auth_help ? auth_help : msg, title, MB_ICONERROR | MB_OK);
    sfree(auth_help);''')
    window = replace(window, "            conf_cache_data(wgs);",
                     "            wookIndependentConf(wgs->conf);\n            conf_cache_data(wgs);")
    window = replace(window, "    switch (message) {\n      case WM_CREATE:",
                     "    if (wookImeMessage(wgs, message, wParam, &lParam)) return 0;\n    if (wookKey(hwnd, message, wParam, lParam)) return 0;\n    switch (message) {\n      case WM_COPYDATA: return wookInputReceive(wgs, wParam, lParam);\n      case WM_APP + 62: return wookReparent(hwnd, wParam, lParam);\n      case WM_APP + 61: return wgs && wgs->backend && backend_sendok(wgs->backend);\n      case WM_APP + 60:\n        if (wookParent && wgs) {\n            wsImeClear(wgs->wshell_ime);\n            close_session(wgs);\n            term_pwron(wgs->term, false);\n            start_backend(wgs);\n        }\n        return 0;\n      case WM_CREATE:")
    window = replace(window, "static void clear_full_screen(WinGuiSeat *wgs)\n{",
                     "static void clear_full_screen(WinGuiSeat *wgs)\n{\n    if (wookParent) return;")
    window = replace(window, "static bool is_full_screen(WinGuiSeat *wgs)\n{",
                     "static bool is_full_screen(WinGuiSeat *wgs)\n{\n    if (wookParent) return false;")
    window = replace(window, "static void make_full_screen(WinGuiSeat *wgs)\n{",
                     "static void make_full_screen(WinGuiSeat *wgs)\n{\n    if (wookParent) { PostMessageW(wookParent, WM_APP + 43, 8, (LPARAM)wgs->term_hwnd); return; }")
    window = replace(window, "                if (nflg != flag || nexflag != exflag) {",
                     "                if (wookParent) {\n                    nflg &= ~(WS_CAPTION | WS_BORDER | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_SYSMENU);\n                    nexflag &= ~(WS_EX_CLIENTEDGE | WS_EX_TOPMOST);\n                }\n                if (nflg != flag || nexflag != exflag) {")
    # Route upstream new/duplicate/saved-session menus into managed tabs.
    window = replace(window, "          case IDM_SAVEDSESS: {", '''          case IDM_SAVEDSESS: {
            if (wookParent) {
                if (wParam == IDM_SAVEDSESS) {
                    unsigned int sessno = ((lParam - IDM_SAVED_MIN) / MENU_SAVED_STEP) + 1;
                    if (sessno < (unsigned)sesslist.nsessions) {
                        const char *name = sesslist.sessions[sessno];
                        COPYDATASTRUCT data = {44, (DWORD)strlen(name) + 1, (void *)name};
                        SendMessageW(wookParent, WM_COPYDATA, (WPARAM)hwnd, (LPARAM)&data);
                    }
                } else PostMessageW(wookParent, WM_APP + 43, wParam == IDM_DUPSESS ? 2 : 1, (LPARAM)hwnd);
                break;
            }''')
    window = replace(window, 'static const SeatVtable win_seat_vt = {', 'static void wookSftpStarted(Seat *seat);\nstatic void wookSftpSent(Seat *seat, size_t backlog);\nstatic const SeatVtable win_seat_vt = {')
    window = replace(window, '.sent = nullseat_sent,', '.sent = wookSftpSent,')
    window = replace(window, '.notify_session_started = nullseat_notify_session_started,', '.notify_session_started = wookSftpStarted,')
    window = replace(window, '    return term_data(wgs->term, data, len);', '    if (wookSftp) return wookSftpOutput(type, data, len);\n    return term_data(wgs->term, data, len);')
    window = replace(window, '#include "putty.h"', '#include "putty.h"\n#include "wshell-message-dialog.h"')
    window = window.replace("MessageBox(", "wsMessageBoxA(")
    (SOURCE / "windows/window.c").write_text(window, encoding="utf-8")
    seat = original("windows/win-gui-seat.h")
    seat = replace(seat, "    HWND term_hwnd;", "    HWND term_hwnd;\n    struct WsIme *wshell_ime;")
    seat = replace(seat, "    bool send_raw_mouse;", "    bool send_raw_mouse;\n    bool wshell_local_right_click;")
    (SOURCE / "windows/win-gui-seat.h").write_text(seat, encoding="utf-8")

    # Explicit, locally assigned authentication metadata: never infer password prompts from server text.
    header = original("putty.h")
    header = replace(header, "struct prompts_t {", '''struct prompts_t {
    /* Borrowed until this prompt is freed; only populated for SSH password authentication. */
    const char *wshell_password_host, *wshell_password_user;
    int wshell_password_port;''')
    (SOURCE / "putty.h").write_text(header, encoding="utf-8")
    prompts = original("utils/prompts.c")
    prompts = replace(prompts, "    prompts_t *p = snew(prompts_t);", '''    prompts_t *p = snew(prompts_t);
    p->wshell_password_host = p->wshell_password_user = NULL;
    p->wshell_password_port = 0;''')
    (SOURCE / "utils/prompts.c").write_text(prompts, encoding="utf-8")
    auth = original("ssh/userauth2-client.c")
    auth = replace(auth, '                s->cur_prompt->name = dupstr("SSH password");', '''                s->cur_prompt->name = dupstr("SSH password");
                s->cur_prompt->wshell_password_host = s->hostname;
                s->cur_prompt->wshell_password_port = s->port;
                s->cur_prompt->wshell_password_user = s->username;''')
    (SOURCE / "ssh/userauth2-client.c").write_text(auth, encoding="utf-8")

    putty = original("windows/putty.c")
    putty = replace(putty, "static strbuf *demo_terminal_data = NULL;", "static strbuf *demo_terminal_data = NULL;\nstatic bool wookPreview = false;")
    putty = replace(putty, "static bool wookPreview = false;", "static bool wookPreview = false;\nstatic bool wookLocal = false;\nbool wookSftp = false;\nextern const BackendVtable conpty_backend;")
    putty = replace(putty, "    bool demo_config_box = false;", "    bool demo_config_box = false;\n    bool wookConfig = false;")
    putty = replace(putty, '            } else if (!strcmp(p, "-cleanup")) {', '''            } else if (!strcmp(p, "--terminal")) {
                /* Internal mode of the single wShell executable. */
            } else if (!strcmp(p, "-wook-config")) {
                wookConfig = true;
            } else if (!strcmp(p, "-wook-local")) {
                wookLocal = true;
            } else if (!strcmp(p, "-wook-sftp")) {
                wookSftp = true;
            } else if (!strcmp(p, "-wook-preview")) {
                wookPreview = true;
                demo_terminal_data = strbuf_new();
                put_dataz(demo_terminal_data,
                    "\\033[2J\\033[H\\r\\n  \\033[38;2;58;169;159mwShell\\033[0m  /  Terminal preview\\r\\n\\r\\n"
                    "  A little color. A lot of possibility.\\r\\n"
                    "  Flexoki Dark + JetBrains Mono\\r\\n\\r\\n"
                    "  \\033[32mSSH\\033[0m   \\033[34mUTF-8\\033[0m   \\033[35m256 colors\\033[0m   \\033[36mTrue Color\\033[0m\\r\\n\\r\\n"
                    "  \\033[31mred   \\033[32mgreen   \\033[33myellow   \\033[34mblue   \\033[35mmagenta   \\033[36mcyan\\033[0m\\r\\n\\r\\n");
                for (int i = 0; i < 64; ++i)
                    put_fmt(demo_terminal_data, "\\033[48;2;%d;%d;%dm ", 45 + i * 2, 100 + i, 145 - i);
                put_dataz(demo_terminal_data, "\\033[0m\\r\\n\\r\\n  \\033[2mLocal preview only. No server is connected.\\033[0m\\r\\n");
            } else if (!strcmp(p, "-cleanup")) {''')
    putty = replace(putty, "    if (demo_config_box) {", '''    if (wookConfig) {
        if (!do_config(conf)) cleanup_exit(0);
        const char *name = getenv("WOOK_EDIT_SESSION");
        if (name && *name) {
            char *err = save_settings(name, conf);
            if (err) { nonfatal("%s", err); sfree(err); cleanup_exit(1); }
        }
        special_launchable_argument = true;
    }
    if (demo_config_box) {''')
    putty = replace(putty, "    cmdline_run_saved(conf);", '''    cmdline_run_saved(conf);
    if (wookSftp) {
        special_launchable_argument = true;
        conf_set_int(conf, CONF_protocol, PROT_SSH);
        conf_set_int(conf, CONF_sshprot, 3);
        conf_set_str(conf, CONF_remote_cmd, "sftp");
        conf_set_bool(conf, CONF_ssh_subsys, true);
        conf_set_str(conf, CONF_remote_cmd2, "");
        conf_set_bool(conf, CONF_ssh_subsys2, false);
        conf_set_bool(conf, CONF_nopty, true);
        conf_set_bool(conf, CONF_ssh_no_shell, false);
        conf_set_bool(conf, CONF_x11_forward, false);
        conf_set_bool(conf, CONF_agentfwd, false);
        /* Match PSFTP's single-channel flow control. A terminal-sized channel
         * window repeatedly starves bulk downloads while pipe writes drain. */
        conf_set_bool(conf, CONF_ssh_simple, true);
        conf_set_int(conf, CONF_logtype, LGTYP_NONE);
        conf_set_int(conf, CONF_close_on_exit, FORCE_ON);
        const char *key;
        while ((key = conf_get_str_nthstrkey(conf, CONF_portfwd, 0)) != NULL)
            conf_del_str_str(conf, CONF_portfwd, key);
    }
    if (wookLocal) {
        special_launchable_argument = true;
        conf_set_int(conf, CONF_protocol, -1);
    }''')
    putty = replace(putty, "const struct BackendVtable *backend_vt_from_conf(Conf *conf)\n{", "const struct BackendVtable *backend_vt_from_conf(Conf *conf)\n{\n    if (wookLocal) return &conpty_backend;")
    putty = replace(putty, '        load_open_settings(NULL, conf);\n        conf_set_str(conf, CONF_host, "demo-server.example.com");\n        conf_set_int(conf, CONF_close_on_exit, FORCE_OFF);',
                    '        if (!wookPreview) load_open_settings(NULL, conf);\n        conf_set_str(conf, CONF_host, "demo-server.example.com");\n        conf_set_int(conf, CONF_close_on_exit, FORCE_OFF);')
    putty = replace(putty, "        schedule_timer(TICKSPERSEC, demo_terminal_screenshot, (void *)hwnd);", "        if (!wookPreview) schedule_timer(TICKSPERSEC, demo_terminal_screenshot, (void *)hwnd);")
    putty = replace(putty, 'return L"SimonTatham.PuTTY";', 'return L"WookShell.Terminal";')
    putty = replace(putty, '#include "putty.h"', '#include "putty.h"\n#include "wshell-message-dialog.h"')
    putty = putty.replace("MessageBox(", "wsMessageBoxA(")
    (SOURCE / "windows/putty.c").write_text(putty, encoding="utf-8")
    manifest = original("windows/putty.mft")
    manifest = replace(manifest, "       <dpiAware>true</dpiAware>",
                       '       <dpiAware>true</dpiAware>\n       <activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage>')
    (SOURCE / "windows/putty.mft").write_text(manifest, encoding="utf-8")
    resource = original("windows/putty.rc")
    resource = resource.replace('#define APPNAME "PuTTY"', '#define APPNAME "wShell Terminal (modified PuTTY)"')
    resource = replace(resource, 'IDI_MAINICON ICON "putty.ico"', 'IDI_MAINICON ICON "wshell.ico"')
    resource = replace(resource, 'IDI_CFGICON ICON "puttycfg.ico"', 'IDI_CFGICON ICON "wshell.ico"')
    (SOURCE / "windows/putty.rc").write_text(resource, encoding="utf-8")
    common = original("windows/putty-common.rc2").replace('#include "version.rc2"', '')
    common = common.replace('FONT 8, "MS Shell Dlg"', 'FONT 9, "JetBrains Mono"')
    (SOURCE / "windows/wshell-common.rc2").write_text(common, encoding="utf-8")
    resource = resource.replace('#include "putty-common.rc2"', '#include "wshell-common.rc2"')
    resource = replace(resource, '1 RT_MANIFEST "putty.mft"', '')
    (SOURCE / "windows/wshell-terminal.rc").write_text(resource, encoding="utf-8")

    # Do not present switches for external agent/sharing features that wShell disables.
    config = original("config.c")
    config = replace(config, '''ctrl_filesel(s, "Private key file for authentication:", 'k',
                         FILTER_KEY_FILES, false, "Select private key file",''', '''ctrl_filesel(s, "Private key or matching public key (.pub):", 'k',
                         FILTER_ALL_FILES, false, "Select SSH key file",''')
    config = replace(config, '''    ctrl_checkbox(s, "Shift overrides application's use of mouse", 'p',''', '''    ctrl_checkbox(s, "Prefer mouse copy and paste", NO_SHORTCUT,
                  HELPCTX(selection_shiftdrag), conf_checkbox_handler,
                  I(CONF_wshell_mouse_clipboard));
    ctrl_text(s, "Drag to copy. Right-click uses the choice in Tools > Application settings. "
              "Hold Shift while scrolling to browse terminal history.",
              HELPCTX(selection_shiftdrag));
    ctrl_checkbox(s, "Shift overrides application's use of mouse", 'p',''')
    config = replace(config, '''        if (!midsession) {
            s = ctrl_getset(b, "Connection/SSH", "sharing", "Sharing an SSH connection between PuTTY tools");

            ctrl_checkbox(s, "Share SSH connections if possible", 's',
                          HELPCTX(ssh_share),
                          conf_checkbox_handler,
                          I(CONF_ssh_connection_sharing));

            ctrl_text(s, "Permitted roles in a shared connection:",
                      HELPCTX(ssh_share));
            ctrl_checkbox(s, "Upstream (connecting to the real server)", 'u',
                          HELPCTX(ssh_share),
                          conf_checkbox_handler,
                          I(CONF_ssh_connection_sharing_upstream));
            ctrl_checkbox(s, "Downstream (connecting to the upstream PuTTY)", 'd',
                          HELPCTX(ssh_share),
                          conf_checkbox_handler,
                          I(CONF_ssh_connection_sharing_downstream));
        }

''', '')
    config = replace(config, '''            ctrl_checkbox(s, "Attempt authentication using Pageant", 'p',
                          HELPCTX(ssh_auth_pageant),
                          conf_checkbox_handler,
                          I(CONF_tryagent));
''', '')
    config = replace(config, '''            ctrl_checkbox(s, "Allow agent forwarding", 'f',
                          HELPCTX(ssh_auth_agentfwd),
                          conf_checkbox_handler, I(CONF_agentfwd));
''', '')
    (SOURCE / "config.c").write_text(config, encoding="utf-8")

    dialog = original("windows/dialog.c")
    dialog = replace(dialog, '#include "putty.h"', '#include "putty.h"\n#include "wshell-theme.h"')
    dialog = replace(dialog, '        char *str = dupprintf("%s Event Log", appname);',
                     '        wsThemeEventLog(hwnd);\n        char *str = dupprintf("%s Event Log", appname);')
    start = dialog.index("static INT_PTR GenericMainDlgProc(")
    end = dialog.index("\nvoid modal_about_box(", start)
    dialog = replace(dialog, dialog[start:end], '#include "wshell-config.h"\n')
    start = dialog.index("static INT_PTR CAConfigProc(")
    end = dialog.index("\nvoid show_ca_config_box(", start)
    dialog = replace(dialog, dialog[start:end], '''static INT_PTR CAConfigProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, void *ctx)
{
    return GenericMainDlgProc(hwnd, msg, wp, lp, ctx);
}
''')
    dialog = replace(dialog, '''void show_ca_config_box(dlgparam *dp)
{
    PortableDialogStuff *pds = pds_new(1);''', '''void show_ca_config_box(dlgparam *dp)
{
    PortableDialogStuff *pds = pds_new(2);''')
    dialog = replace(dialog, '#include "putty.h"', '#include "putty.h"\n#include "wshell-message-dialog.h"')
    dialog = dialog.replace("MessageBox(", "wsMessageBoxA(")
    dialog = replace(dialog, '''    EnableWindow(hwnd, 0);
    DialogBox(hinst, MAKEINTRESOURCE(IDD_ABOUTBOX), hwnd, AboutProc);
    EnableWindow(hwnd, 1);
    SetActiveWindow(hwnd);''', '''    wsShowAbout(hwnd);''')
    dialog = replace(dialog, '''    DialogBox(hinst, MAKEINTRESOURCE(IDD_ABOUTBOX), hwnd, AboutProc);''',
                     '''    wsShowAbout(hwnd);''')
    start = dialog.index("struct hostkey_dialog_ctx {")
    end = dialog.index("static const char *process_seatdialogtext(", start)
    dialog = replace(dialog, dialog[start:end], "")
    start = dialog.index("static INT_PTR HostKeyDialogProc(")
    end = dialog.index("const SeatDialogPromptDescriptions *win_seat_prompt_descriptions(", start)
    dialog = replace(dialog, dialog[start:end], "")
    dialog = replace(dialog, '''    struct hostkey_dialog_ctx ctx[1];
    ctx->text = text;
    ctx->helpctx = helpctx;

    int mbret = ShinyDialogBox(
        hinst, MAKEINTRESOURCE(IDD_HOSTKEY), "PuTTYHostKeyDialog",
        wgs->term_hwnd, HostKeyDialogProc, ctx);''', '''    strbuf *body = strbuf_new(), *details = strbuf_new();
    const char *heading = NULL;
    const char *title = process_seatdialogtext(body, &heading, text);
    strbuf *message = strbuf_new();
    if (heading) put_fmt(message, "%s\\r\\n\\r\\n", heading);
    put_data(message, body->s, body->len);
    for (SeatDialogTextItem *item = text->items, *end = item + text->nitems; item < end; item++) {
        if (item->type == SDT_MORE_INFO_KEY || item->type == SDT_MORE_INFO_VALUE_SHORT ||
            item->type == SDT_MORE_INFO_VALUE_BLOB)
            put_fmt(details, "%s\\r\\n\\r\\n", item->text);
    }
    int choice = wsHostKeyDialog(wgs->term_hwnd, title, message->s, details->s, heading != NULL);
    strbuf_free(body); strbuf_free(details); strbuf_free(message);
    int mbret = choice == IDYES ? IDC_HK_ACCEPT : choice == IDNO ? IDC_HK_ONCE : IDCANCEL;''')
    (SOURCE / "windows/dialog.c").write_text(dialog, encoding="utf-8")
    controls = original("windows/controls.c")
    controls = replace(controls, '#include "dialog.h"', '#include "dialog.h"\n#include "wshell-settings-ui.h"')
    controls = replace(controls, "    if (cp->hwnd) {\n        ctl = CreateWindowEx", '''    if (cp->hwnd) {
        if (GetPropW(cp->hwnd, L"wShell.SettingsPage")) {
            if (!strcmp(wclass, "LISTBOX")) wstyle = (wstyle & ~WS_VSCROLL) | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS;
            if (!strcmp(wclass, "COMBOBOX")) wstyle |= CBS_OWNERDRAWFIXED | CBS_HASSTRINGS;
        }
        ctl = CreateWindowEx''')
    controls = replace(controls, "        SendMessage(ctl, WM_SETFONT, cp->font, MAKELPARAM(true, 0));",
                       "        SendMessage(ctl, WM_SETFONT, cp->font, MAKELPARAM(true, 0));\n        wsSettingsStyleControl(ctl);")
    controls = replace(controls, "    if (name)\n        cp->ypos += STATICHEIGHT;",
                       "    if (name)\n        cp->ypos += STATICHEIGHT + (GetPropW(cp->hwnd, L\"wShell.SettingsPage\") ? 8 : 0);")
    controls = replace(controls, '''          cp->boxtext ? cp->boxtext : "", cp->boxid);
    cp->ypos += GAPYBOX;''', '''          cp->boxtext ? cp->boxtext : "", cp->boxid);
    cp->ypos += GAPYBOX + (GetPropW(cp->hwnd, L"wShell.SettingsPage") ? 4 : 0);''')
    controls = replace(controls, '#include "putty.h"', '#include "putty.h"\n#include "wshell-message-dialog.h"')
    controls = controls.replace("MessageBox(", "wsMessageBoxA(")
    (SOURCE / "windows/controls.c").write_text(controls, encoding="utf-8")
    message_box = original("windows/utils/message_box.c")
    message_box = replace(message_box, '#include "putty.h"', '#include "putty.h"\n\nint (*wshellMessageBoxIndirect)(const MSGBOXPARAMSW *) = NULL;')
    message_box = replace(message_box, '    int toret = MessageBoxIndirectW(&mbox);',
                          '    int toret = wshellMessageBoxIndirect ? wshellMessageBoxIndirect(&mbox) : MessageBoxIndirectW(&mbox);')
    (SOURCE / "windows/utils/message_box.c").write_text(message_box, encoding="utf-8")

    cmake = original("windows/CMakeLists.txt")
    cmake = replace(cmake, "  storage.c)", "  storage.c wook-store.c)")
    cmake = replace(cmake, "  storage.c\n", "  storage.c\n  wook-store.c\n")
    cmake = replace(cmake, "printing.c jump-list.c sizetip.c", "printing.c no-jump-list.c sizetip.c")
    cmake = replace(cmake, 'message("ConPTY not available; cannot build Windows pterm")',
                    'message(STATUS "ConPTY not available; optional pterm is not built")')
    cmake += '''
if(WSHELL_ROOT)
  add_library(wshell-terminal OBJECT window.c putty.c conpty.c help.c ${CMAKE_SOURCE_DIR}/stubs/no-console.c)
  target_compile_definitions(wshell-terminal PRIVATE _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000006)
  be_list(wshell-terminal wShell SSH SERIAL OTHERBACKENDS)
  add_dependencies(wshell-terminal generated_licence_h)
  add_library(wshell-keys STATIC "${WSHELL_ROOT}/src/keys.c")
  target_include_directories(wshell-keys PRIVATE "${WSHELL_ROOT}/src")
  add_subdirectory("${WSHELL_ROOT}" "${CMAKE_BINARY_DIR}/workspace")
endif()
'''
    (SOURCE / "windows/CMakeLists.txt").write_text(cmake, encoding="utf-8")
    nojump = original("windows/no-jump-list.c")
    nojump += "\nbool set_explicit_app_user_model_id(void) { return true; }\n"
    (SOURCE / "windows/no-jump-list.c").write_text(nojump, encoding="utf-8")

shutil.copyfile(ROOT / "patches/portable-storage.c", SOURCE / "windows/storage.c")
shutil.copyfile(ROOT / "patches/wook-window.h", SOURCE / "windows/wook-window.h")
shutil.copyfile(ROOT / "src/broadcast.h", SOURCE / "windows/wshell-broadcast.h")
shutil.copyfile(ROOT / "src/menu_keys.h", SOURCE / "windows/wshell-menu-keys.h")
shutil.copyfile(ROOT / "patches/wook-sftp.h", SOURCE / "windows/wook-sftp.h")
shutil.copyfile(ROOT / "src/prompt.h", SOURCE / "windows/wshell-prompt.h")
shutil.copyfile(ROOT / "src/message_dialog.h", SOURCE / "windows/wshell-message-dialog.h")
shutil.copyfile(ROOT / "src/theme.h", SOURCE / "windows/wshell-theme.h")
shutil.copyfile(ROOT / "patches/wshell-config.h", SOURCE / "windows/wshell-config.h")
shutil.copyfile(ROOT / "src/settings_ui.h", SOURCE / "windows/wshell-settings-ui.h")
shutil.copyfile(ROOT / "src/key_import.h", SOURCE / "windows/wshell-key-import.h")
shutil.copyfile(ROOT / "src/credentials.h", SOURCE / "windows/wshell-credentials.h")
shutil.copyfile(ROOT / "src/ime.h", SOURCE / "windows/wshell-ime.h")
shutil.copyfile(ROOT / "src/store.c", SOURCE / "windows/wook-store.c")
shutil.copyfile(ROOT / "src/store.h", SOURCE / "windows/wook-store.h")
# Shared implementation includes this short local filename.
shutil.copyfile(ROOT / "src/store.h", SOURCE / "windows/store.h")
shutil.copyfile(ROOT / "assets/wshell.ico", SOURCE / "windows/wshell.ico")
print("Applied portable storage, private fonts, preview, and tab-host integration.")
