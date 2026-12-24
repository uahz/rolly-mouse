#include "sys_input.h"
#include <cmath>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <imm.h>
#else
#include <raylib.h>
#endif

namespace {

// All WndProc callbacks are dispatched on the main thread by raylib's message pump (PollInputEvents),
// and raw-input packets are likewise read on the main thread -> plain state flags are single-threaded.
bool s_mouseLookActive = false;
bool s_imeDetached = false;
bool s_escLatched = false;
bool s_mmbLatched = false;
bool s_escPrevDown = false;
bool s_escSuppressUntilRelease = false; // set on focus loss so held ESC never fires on alt-tab return
float s_testDX = 0.0f, s_testDY = 0.0f;
bool s_escOverride = false;     // self-test hook: replace the real per-frame ESC poll
bool s_escOverrideDown = false;

#if defined(_WIN32)
HWND g_hwnd = nullptr;
WNDPROC g_origProc = nullptr;
HIMC g_savedImc = nullptr;       // window's original HIMC (borrowed; never destroyed by us)
HIMC g_defaultImc = nullptr;     // fallback HIMC created by us so IME works normally on focus loss
bool g_detached = false;
bool g_subclassed = false;
long g_rawDX = 0;
long g_rawDY = 0;

void DetachImeForGame() {
    if (!g_hwnd) return;
    if (!g_savedImc) g_savedImc = ImmGetContext(g_hwnd);
    // Both IMM32 and TSF-aware detach (Microsoft Pinyin on Win10/11 is TSF-backed):
    ImmAssociateContextEx(g_hwnd, nullptr, 0);
    ImmAssociateContext(g_hwnd, nullptr);
    g_detached = true;
    s_imeDetached = true;
}

void RestoreImeForDesktop() {
    if (!g_hwnd || !g_detached) return;
    HIMC use = g_savedImc ? g_savedImc : g_defaultImc;
    ImmAssociateContext(g_hwnd, use);
    g_detached = false;
    s_imeDetached = false;
}

LRESULT CALLBACK GameWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
        case WM_SETFOCUS:
            // Ensure IME context stays detached while playing in the game window
            DetachImeForGame();
            break;
        case WM_KILLFOCUS:
            RestoreImeForDesktop();
            s_mouseLookActive = false;
            s_escPrevDown = true; // suppress rising edge until user releases ESC
            s_escSuppressUntilRelease = true;
            s_escLatched = false;
            s_mmbLatched = false;
            g_rawDX = 0; g_rawDY = 0;
            break;
        case WM_INPUTLANGCHANGEREQUEST:
            return 0; // refuse layout/IME switch requests in game
        case WM_IME_SETCONTEXT: {
            LPARAM filtered = lParam & ~((LPARAM)ISC_SHOWUIALL); // ISC_SHOWUIALL=0xC000000F covers composition + guideline + all candidate windows (MSVC & MinGW)
            return CallWindowProc(g_origProc, hwnd, msg, wParam, filtered);
        }
        case WM_IME_CHAR:
        case WM_IME_COMPOSITION:
        case WM_IME_STARTCOMPOSITION:
            return 0; // swallow composed IME characters / composition UI
        case WM_MBUTTONDOWN:
            // Middle-click toggles mouse mode in gameplay (also harmless latch outside gameplay since main.cpp filters by state)
            s_mmbLatched = true;
            break;
        case WM_INPUT: {
            if (s_mouseLookActive) {
                UINT size = 0;
                if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) == 0 && size > 0 && size <= 256) {
                    BYTE buf[256];
                    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) == size) {
                        RAWINPUT* ri = reinterpret_cast<RAWINPUT*>(buf);
                        if (ri->header.dwType == RIM_TYPEMOUSE && (ri->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0) {
                            long dx = ri->data.mouse.lLastX;
                            long dy = ri->data.mouse.lLastY;
                            if (std::abs(dx) < 2000 && std::abs(dy) < 2000) {
                                g_rawDX += dx;
                                g_rawDY += dy;
                            }
                        }
                    }
                }
            }
            break;
        }
        case WM_ACTIVATEAPP:
            if (wParam == FALSE) {
                s_escPrevDown = true;
                s_escSuppressUntilRelease = true;
                s_escLatched = false;
                s_mmbLatched = false;
                g_rawDX = 0; g_rawDY = 0;
            }
            break;
        case WM_NCDESTROY:
            if (g_subclassed) {
                RestoreImeForDesktop();
                SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origProc));
                g_subclassed = false;
            }
            break;
        default:
            break;
    }
    return CallWindowProc(g_origProc, hwnd, msg, wParam, lParam);
}
#endif // _WIN32


// Shared physical ESC edge-detector (used by Win32 GetAsyncKeyState AND test simulation).
// Never clears s_escLatched/s_mmbLatched — latches are cleared ONLY by Consume*Edge().
void UpdateEscapeLatchState(bool down) {
    if (s_escSuppressUntilRelease) {
        if (!down) s_escSuppressUntilRelease = false;
    } else if (down && !s_escPrevDown) {
        s_escLatched = true;
    }
    s_escPrevDown = down;
}
} // namespace

namespace sysin {

void Init(void* hwndPtr) {
    s_mouseLookActive = false;
    s_escLatched = false;
    s_mmbLatched = false;
    s_escSuppressUntilRelease = false;
    s_escOverride = false;
    s_escOverrideDown = false;
    s_testDX = s_testDY = 0.0f;
#if defined(_WIN32)
    Shutdown();
    HWND hwnd = reinterpret_cast<HWND>(hwndPtr);
    if (!hwnd) { s_imeDetached = false; s_escPrevDown = false; return; }
    g_hwnd = hwnd;
    g_savedImc = ImmGetContext(hwnd);
    g_defaultImc = ImmCreateContext();
    g_origProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(GameWndProc)));
    g_subclassed = (g_origProc != nullptr);

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02; // mouse
    rid.dwFlags = 0;    // keep legacy mouse messages so UI buttons & clicks work normally
    rid.hwndTarget = hwnd;
    RegisterRawInputDevices(&rid, 1, sizeof(RAWINPUTDEVICE));

    bool down = ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0);
    s_escPrevDown = down;
    s_escSuppressUntilRelease = down;

    // Detach IME immediately on startup -> user never needs to manually switch to English input method
    DetachImeForGame();
#else
    (void)hwndPtr;
    s_imeDetached = true;
    s_escPrevDown = false;
#endif
}

void Shutdown() {
#if defined(_WIN32)
    if (g_hwnd) {
        RestoreImeForDesktop();
        if (g_subclassed && g_origProc) {
            SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origProc));
            g_subclassed = false;
        }
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01;
        rid.usUsage = 0x02;
        rid.dwFlags = RIDEV_REMOVE;
        rid.hwndTarget = nullptr;
        RegisterRawInputDevices(&rid, 1, sizeof(RAWINPUTDEVICE));
        if (g_defaultImc) { ImmDestroyContext(g_defaultImc); g_defaultImc = nullptr; }
        g_hwnd = nullptr;
        g_origProc = nullptr;
        g_savedImc = nullptr;
        g_detached = false;
    }
#endif
    s_mouseLookActive = false;
    s_escLatched = false;
    s_mmbLatched = false;
}

void Update() {
#if defined(_WIN32)
    if (g_hwnd && g_subclassed && GetFocus() == g_hwnd) {
        // Re-assert IME detach on focus if an external IME tool re-attached a context
        if (!g_detached || ImmGetContext(g_hwnd) != nullptr) DetachImeForGame();
    }
    // Single-source physical ESC rising edge (IME cannot swallow GetAsyncKeyState!).
    // CRITICAL: do NOT clear s_escLatched or s_mmbLatched here — they are cleared only by Consume*Edge().
    // Self-test physical simulation overrides the real poll so injected hold/release sequences
    // are not contradicted by the actual (unpressed) hardware key state on a real Windows desktop.
    bool escDown = s_escOverride ? s_escOverrideDown
                                : ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0);
    UpdateEscapeLatchState(escDown);
#else
    // Non-Windows (Linux selftest / dev): use raylib key states, single-source latch semantics
    if (s_escOverride) {
        UpdateEscapeLatchState(s_escOverrideDown);
    } else {
        if (IsKeyPressed(KEY_ESCAPE)) s_escLatched = true;
        if (IsMouseButtonPressed(MOUSE_MIDDLE_BUTTON)) s_mmbLatched = true;
    }
#endif
}

void SetMouseLookActive(bool active) {
    s_mouseLookActive = active;
    if (!active) {
        s_testDX = s_testDY = 0.0f;
#if defined(_WIN32)
        g_rawDX = 0; g_rawDY = 0;
#endif
    }
}

bool IsMouseLookActive() { return s_mouseLookActive; }

void GetMouseDeltaConsume(float& outDx, float& outDy) {
    if (!s_mouseLookActive) {
        outDx = outDy = 0.0f;
        s_testDX = s_testDY = 0.0f;
#if defined(_WIN32)
        g_rawDX = 0; g_rawDY = 0;
#endif
        return;
    }
#if defined(_WIN32)
    outDx = static_cast<float>(g_rawDX);
    outDy = static_cast<float>(g_rawDY);
    g_rawDX = 0; g_rawDY = 0;
#else
    if (IsWindowFocused()) {
        Vector2 md = GetMouseDelta();
        outDx = md.x;
        outDy = md.y;
    } else {
        outDx = outDy = 0.0f;
    }
#endif
    // Add any test-injected deltas (used on Linux/selftest and also safe on Windows diagnostics)
    outDx += s_testDX;
    outDy += s_testDY;
    s_testDX = s_testDY = 0.0f;
}

bool ConsumeEscapeEdge() {
    bool r = s_escLatched;
    s_escLatched = false;
    return r;
}

bool ConsumeMiddleClickEdge() {
    bool r = s_mmbLatched;
    s_mmbLatched = false;
    return r;
}

bool IsImeDetached() {
#if defined(_WIN32)
    if (g_hwnd && GetFocus() == g_hwnd) return (ImmGetContext(g_hwnd) == nullptr);
#endif
    return s_imeDetached;
}

void* GetCurrentImc() {
#if defined(_WIN32)
    return g_hwnd ? static_cast<void*>(ImmGetContext(g_hwnd)) : nullptr;
#else
    return nullptr;
#endif
}

void TestInjectMouseDelta(float dx, float dy) { s_testDX += dx; s_testDY += dy; }
void TestInjectEscapePress() { s_escLatched = true; }
void TestInjectMiddleClick() { s_mmbLatched = true; }
void TestSimulatePhysicalEsc(bool down) {
    s_escOverride = true;
    s_escOverrideDown = down;
    UpdateEscapeLatchState(down);
}
void TestSetEscSuppressUntilRelease(bool v) { s_escSuppressUntilRelease = v; }
void TestClearInputOverrides() {
    s_escOverride = false;
    s_escOverrideDown = false;
    s_escLatched = false;
    s_escSuppressUntilRelease = false;
#if defined(_WIN32)
    s_escPrevDown = ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0);
#else
    s_escPrevDown = false;
#endif
}

} // namespace sysin
