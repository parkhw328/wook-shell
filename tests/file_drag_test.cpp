#include "file_drag.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
struct OleScope {
    HRESULT result = OleInitialize(nullptr);
    ~OleScope() { if (SUCCEEDED(result)) OleUninitialize(); }
};
struct Window {
    HWND value = CreateWindowExW(0, L"STATIC", L"File drop fixture", WS_OVERLAPPEDWINDOW,
        0, 0, 300, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ~Window() { if (value) DestroyWindow(value); }
};
template<typename T> struct ComPointer {
    T *value{};
    ~ComPointer() { if (value) value->Release(); }
};
struct RegisteredTarget {
    HWND window;
    IDropTarget *value;
    ~RegisteredTarget() { RevokeDragDrop(window); value->Release(); }
};
}

int wmain() {
    try {
        OleScope ole; require(SUCCEEDED(ole.result), "OLE initialization");
        Window window; require(window.value != nullptr, "drop target window");
        bool ready = false, throws = false;
        unsigned accepted = 0, copied = 0;
        ComPointer<IDataObject> data{fileDrag::local({L"fixture-한글.txt"})};
        RegisteredTarget target{window.value, fileDrag::target(window.value,
            [&](IDataObject *object) {
                ++accepted;
                if (throws) throw std::runtime_error("temporary source failure");
                return ready && fileDrag::hasPaths(object);
            }, [&](IDataObject *object) {
                require(fileDrag::paths(object) == std::vector<std::wstring>{L"fixture-한글.txt"}, "drop contents");
                ++copied; return true;
            })};
        auto enter = [&](IDataObject *object, DWORD allowed = DROPEFFECT_COPY | DROPEFFECT_MOVE) {
            auto effect = allowed;
            require(target.value->DragEnter(object, 0, {}, &effect) == S_OK, "DragEnter result");
            return effect;
        };
        auto over = [&](DWORD allowed = DROPEFFECT_COPY | DROPEFFECT_MOVE) {
            auto effect = allowed;
            require(target.value->DragOver(0, {}, &effect) == S_OK, "DragOver result");
            return effect;
        };
        auto drop = [&](DWORD allowed = DROPEFFECT_COPY | DROPEFFECT_MOVE) {
            auto effect = allowed;
            require(target.value->Drop(data.value, 0, {}, &effect) == S_OK, "Drop result");
            return effect;
        };

        require(enter(data.value) == DROPEFFECT_NONE, "busy target must initially refuse");
        auto snapshot = fileDrag::status(target.value);
        require(snapshot.entered == 1 && snapshot.dropped == 0 && snapshot.returnedEffect == DROPEFFECT_NONE,
            "diagnostics must distinguish an app refusal from no delivered drag");
        ready = true;
        require(over() == DROPEFFECT_COPY, "ready target must recover without leaving and re-entering");
        ready = false;
        require(over() == DROPEFFECT_NONE, "target becoming busy must update cursor feedback");
        require(drop() == DROPEFFECT_NONE && copied == 0, "busy target must not start a transfer");
        ready = true;
        require(over() == DROPEFFECT_NONE, "Drop must end the retained drag");

        require(enter(data.value) == DROPEFFECT_COPY, "ready target must accept files");
        require(over(DROPEFFECT_MOVE) == DROPEFFECT_NONE, "copy-only transfer must not claim a move");
        require(drop() == DROPEFFECT_COPY && copied == 1, "accepted drop must start exactly one copy");
        snapshot = fileDrag::status(target.value);
        require(snapshot.dropped == 2 && snapshot.returnedEffect == DROPEFFECT_COPY,
            "diagnostics must record successful and refused drops");
        require(over() == DROPEFFECT_NONE, "successful Drop must clear the retained drag");

        enter(data.value);
        require(target.value->DragLeave() == S_OK, "DragLeave result");
        auto previous = accepted;
        require(over() == DROPEFFECT_NONE && accepted == previous, "DragLeave must discard the source");

        throws = true;
        require(enter(data.value) == DROPEFFECT_NONE, "source error must refuse the drag");
        throws = false;
        require(over() == DROPEFFECT_COPY, "temporary source error must not permanently refuse the drag");
        target.value->DragLeave();

        ComPointer<IDataObject> remote{fileDrag::remote({{L"remote.txt", 1}}, [](size_t, IStream **) { return E_NOTIMPL; })};
        require(enter(remote.value) == DROPEFFECT_NONE && over() == DROPEFFECT_NONE, "unsupported external data must stay refused");
        target.value->DragLeave();

        // Drop targets must retain incoming COM data across DragEnter/DragOver.
        // Release the source's reference before the next callback to exercise
        // the lifetime independently of the source process's drag stack.
        auto transient = fileDrag::local({L"fixture-한글.txt"});
        require(enter(transient) == DROPEFFECT_COPY, "transient source accepted");
        transient->Release();
        require(over() == DROPEFFECT_COPY, "target must retain the incoming data object");
        target.value->DragLeave();
        HRESULT format = E_PENDING;
        require(fileDrag::hasPaths(data.value, &format) && format == S_OK, "diagnostic path format accepted");
        require(!fileDrag::hasPaths(remote.value, &format) && FAILED(format), "diagnostic unsupported format preserved");
        auto report = fileDrag::diagnostics(target.value, format);
        require(report.find(L"fixture-한글") == std::wstring::npos && report.find(L"remote.txt") == std::wstring::npos,
            "diagnostics must not include file names");
        std::cout << "PASS: live drop availability, copy-only effects, refusal, cancellation and COM lifetime\n";
        return 0;
    } catch (const std::exception &e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
