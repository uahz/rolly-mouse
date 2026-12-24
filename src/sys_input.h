#pragma once

// Cross-platform low-level window/input isolation helper.
// Windows:
//  - Detaches Chinese/foreign IME context from the game window while focused
//    (WASD / Space / ESC work immediately without manually switching to English IME).
//  - Restores IME context on focus loss so desktop/chat apps keep Chinese input working.
//  - Blocks WM_INPUTLANGCHANGEREQUEST & suppresses IME candidate UI in WM_IME_SETCONTEXT.
//  - Collects RawInput relative mouse deltas (unbounded mouse-look, zero cursor-edge sticking, zero recoil).
//  - ESC uses SINGLE-SOURCE physical rising edge (GetAsyncKeyState sampled once per frame in Update()),
//    immune to IME swallowing WM_KEYDOWN and immune to dual-channel double-toggle race.
//  - Middle click uses SINGLE-SOURCE WM_MBUTTONDOWN latch (IME never eats mouse buttons).
// Non-Windows: same single-source latch state machine (supports deterministic test injection).

namespace sysin {

// hwndPtr = native HWND from raylib GetWindowHandle(). Pass nullptr on non-Win32.
void Init(void* hwndPtr);
void Shutdown();

// Call ONCE per frame at start of input handling (after raylib PollInputEvents, before state logic).
void Update();

// Mouse-look capture mode (only active in ST_PLAY with mouse-look enabled).
void SetMouseLookActive(bool active);
bool IsMouseLookActive();
void GetMouseDeltaConsume(float& outDx, float& outDy);

// Single-consumption edge queries (call at most once per frame each).
bool ConsumeEscapeEdge();
bool ConsumeMiddleClickEdge();

// Diagnostics / self-test: whether window IME context is currently detached.
bool IsImeDetached();
void* GetCurrentImc(); // returns HIMC on Windows (nullptr when detached); nullptr on non-Win32

// Deterministic self-test injection hooks (work on all platforms)
void TestInjectMouseDelta(float dx, float dy);
void TestInjectEscapePress();
void TestInjectMiddleClick();
void TestSimulatePhysicalEsc(bool down); // simulates physical GetAsyncKeyState sampling (cross-platform test)
void TestSetEscSuppressUntilRelease(bool v);
void TestClearInputOverrides(); // leave deterministic test mode and resync to real hardware state

} // namespace sysin
