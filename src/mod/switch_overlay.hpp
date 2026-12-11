#pragma once
// A black window with a spinner, over the game's window, while the game builds the next level (T291).
//
// Replacing a level (the takeover keys, the slice's swap) builds the whole next layer on the game's main thread, one to several seconds
// on a big level, with no frame drawn in between: the window freezes on the last picture and, after about five seconds, Windows greys it
// out as "not responding". The build cannot leave the main thread (sprites, batch nodes and GL belong to it), so what is shown meanwhile is
// shown by another thread: a click-through, never-activated popup of its own -- owned by the game's window, so above it and below every other application's, hidden when it is minimised, and moved and sized with it (the window's own timer) -- which draws with GDI and pumps its own messages.
// It uses nothing but the operating system's own DLLs and no GL; it is closed at the first frame of the new layer (hide), and by its own
// timer after a minute whatever happens. Windows only; on other platforms every call does nothing.
//
// Not for workers (their windows sit on the person's desktop; cfg switchoverlay=2 forces it there, for a test), and off with cfg switchoverlay=0.
#include <atomic>
#include <cmath>
#include <string>

#include "mod/fxcensus.hpp"
#include "mod/config.hpp"

#ifdef GEODE_IS_WINDOWS
#include <windows.h>
#endif
#ifdef GEODE_IS_ANDROID
#include <chrono>
#include <jni.h>
#include <Geode/cocos/platform/android/jni/JniHelper.h>
#include "mod/switch_overlay_dex.gen.hpp"
#endif

namespace p1 {
namespace switchoverlay {

// A section search (T292) holds the window from its first slice to its last, with no cap of its own: the main thread says it is alive every frame (g_beat), and the window closes if that stops for kBeatMs.
inline std::atomic<bool> g_hold{false};
inline std::atomic<int> g_layer{0}, g_horizon{0};   // written by the search at each layer boundary, read by the window's timer
inline std::atomic<unsigned long long> g_beat{0};
inline std::atomic<bool> g_pausing{false};   // Escape (Back on Android) was taken during a section search: the words say the menu waits for the layer boundary

#ifdef GEODE_IS_WINDOWS
inline std::atomic<HWND> g_hwnd{nullptr};
inline std::atomic<bool> g_open{false};   // a window is up or on its way
inline std::atomic<unsigned> g_frames{0};
inline std::atomic<unsigned long long> g_since{0};   // GetTickCount64 when it opened
inline std::string g_text = "Switching level";
inline HANDLE g_ready = nullptr;          // signalled when the window exists (or could not be made)
inline RECT g_rect{};                     // where it goes: the game window's client area, in screen pixels
inline HWND g_owner = nullptr;              // the game's window: the overlay is OWNED by it (above it, below every other application's window, hidden with it when it is minimised) and follows it
inline constexpr unsigned long long kMaxMs = 60000;   // closes by itself after this
inline constexpr unsigned long long kBeatMs = 120000;

// The game's own top-level window: this process's visible, unowned window with the largest client area (updateWindowTitle finds it the same way).
inline HWND gameWindow() {
    struct Ctx { DWORD pid; HWND best; long long area; } ctx{GetCurrentProcessId(), nullptr, 0};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != c->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER) != nullptr) return TRUE;
        RECT rc{};
        if (!GetClientRect(h, &rc)) return TRUE;
        const long long a = (long long)(rc.right - rc.left) * (long long)(rc.bottom - rc.top);
        if (a > c->area) { c->area = a; c->best = h; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

inline LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_NCHITTEST: return HTTRANSPARENT;                 // the mouse goes through it
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;              // it never takes the focus
        case WM_ERASEBKGND: return 1;                             // drawn whole in WM_PAINT, no flicker
        case WM_TIMER:
            ++g_frames;
            if (g_owner) {   // follow the game window: gone -> close; minimised -> the owner hides us; moved or resized -> the same rectangle
                if (!IsWindow(g_owner)) { DestroyWindow(h); return 0; }
                RECT crc{};
                if (!IsIconic(g_owner) && GetClientRect(g_owner, &crc) && crc.right - crc.left >= 64 && crc.bottom - crc.top >= 64) {
                    POINT tl{0, 0};
                    ClientToScreen(g_owner, &tl);
                    RECT cur{};
                    GetWindowRect(h, &cur);
                    const int nw = crc.right - crc.left, nh = crc.bottom - crc.top;
                    if (cur.left != tl.x || cur.top != tl.y || cur.right - cur.left != nw || cur.bottom - cur.top != nh)
                        SetWindowPos(h, nullptr, tl.x, tl.y, nw, nh, SWP_NOACTIVATE | SWP_NOZORDER);
                }
            }
            if (g_hold.load() ? (GetTickCount64() - g_beat.load() > kBeatMs) : (GetTickCount64() - g_since.load() > kMaxMs)) { DestroyWindow(h); return 0; }
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            const int W = rc.right - rc.left, H = rc.bottom - rc.top;
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, W, H);
            HGDIOBJ oldBmp = SelectObject(mem, bmp);
            HBRUSH bg = CreateSolidBrush(RGB(10, 8, 16));
            FillRect(mem, &rc, bg);
            DeleteObject(bg);
            // the spinner: twelve dots on a circle, the lit one going round
            const int cx = W / 2, cy = H / 2 - H / 14, R = (H < W ? H : W) / 14;
            const unsigned step = g_frames.load() % 12;
            for (int i = 0; i < 12; ++i) {
                const double a = (double)i * 3.14159265358979 / 6.0;
                const int px = cx + (int)(R * std::sin(a)), py = cy - (int)(R * std::cos(a));
                const int age = (int)((step + 12 - (unsigned)i) % 12);   // 0 = the lit one, then fading
                const int v = 255 - age * 18;
                HBRUSH dot = CreateSolidBrush(RGB(v, v, v));
                HGDIOBJ oldBr = SelectObject(mem, dot);
                HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
                const int r = R / 6 + 2;
                Ellipse(mem, px - r, py - r, px + r + 1, py + r + 1);
                SelectObject(mem, oldPen);
                SelectObject(mem, oldBr);
                DeleteObject(dot);
            }
            // the words, and how long it has been
            std::wstring txt(g_text.begin(), g_text.end());
            if (g_hold.load()) {
                txt = g_pausing.load() ? L"Pausing - waiting for this layer to end" : L"Section search";
                if (!g_pausing.load() && g_horizon.load() > 0) txt += L" - layer " + std::to_wstring(g_layer.load()) + L"/" + std::to_wstring(g_horizon.load());
            }
            const unsigned long long sec = (GetTickCount64() - g_since.load()) / 1000;
            txt += L" (" + std::to_wstring(sec) + L" s)";
            HFONT font = CreateFontW(-(H / 22 < 20 ? 20 : H / 22), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HGDIOBJ oldFont = SelectObject(mem, font);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, RGB(220, 220, 230));
            RECT tr{0, cy + R + H / 14, W, H};
            DrawTextW(mem, txt.c_str(), -1, &tr, DT_CENTER | DT_TOP | DT_SINGLELINE);
            SelectObject(mem, oldFont);
            DeleteObject(font);
            BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
            SelectObject(mem, oldBmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

inline DWORD WINAPI threadMain(LPVOID) {
    static ATOM s_cls = 0;
    if (!s_cls) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"gdsolver_switch_overlay";
        s_cls = RegisterClassExW(&wc);
    }
    HWND h = s_cls ? CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW, L"gdsolver_switch_overlay", L"", WS_POPUP,
                                     g_rect.left, g_rect.top, g_rect.right - g_rect.left, g_rect.bottom - g_rect.top, g_owner, nullptr, GetModuleHandleW(nullptr), nullptr)
                   : nullptr;
    if (!h) {
        g_open = false;
        if (g_ready) SetEvent(g_ready);
        return 0;
    }
    g_hwnd = h;
    geode::log::info("switch overlay: up ({}x{} at {},{})", (int)(g_rect.right - g_rect.left), (int)(g_rect.bottom - g_rect.top), (int)g_rect.left, (int)g_rect.top);
    ShowWindow(h, SW_SHOWNOACTIVATE);

    UpdateWindow(h);
    SetTimer(h, 1, 50, nullptr);
    if (g_ready) SetEvent(g_ready);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_hwnd = nullptr;
    g_open = false;
    geode::log::info("switch overlay: closed after {} ms", (long long)(GetTickCount64() - g_since.load()));
    return 0;
}
#endif

#ifdef GEODE_IS_ANDROID
// Android (T295): a black View with a spinner added to the game Activity's content, made and animated on the Android UI thread (a
// thread the level build does not hold), by a small Java class (src/mod/android/SwitchOverlay.java, embedded as a dex and loaded with
// InMemoryDexClassLoader). The Activity is found by reflection over the static fields of the game's own classes (no name to guess).
inline std::atomic<bool> g_open{false};
inline std::atomic<unsigned long long> g_since{0};
inline jclass g_cls = nullptr;
inline jmethodID g_mShow = nullptr, g_mUpdate = nullptr, g_mHide = nullptr;
inline jobject g_activity = nullptr;
inline int g_javaState = 0;   // 0 not tried, 1 ready, -1 failed (not tried again)

inline unsigned long long nowMs() {
    return (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline JNIEnv* jenv() {
    JavaVM* vm = cocos2d::JniHelper::getJavaVM();
    if (!vm) return nullptr;
    JNIEnv* env = nullptr;
    if (vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_OK) return env;
    if (vm->AttachCurrentThread(&env, nullptr) == JNI_OK) return env;
    return nullptr;
}

inline bool jclear(JNIEnv* env) {   // true when an exception was pending (and is now cleared)
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

// The Activity: the first value, in the static fields of these classes, that is an android.app.Activity.
inline jobject findActivity(JNIEnv* env) {
    jclass actCls = env->FindClass("android/app/Activity");
    jclass clsCls = env->FindClass("java/lang/Class");
    jclass fldCls = env->FindClass("java/lang/reflect/Field");
    if (!actCls || !clsCls || !fldCls) { jclear(env); return nullptr; }
    jmethodID getFields = env->GetMethodID(clsCls, "getDeclaredFields", "()[Ljava/lang/reflect/Field;");
    jmethodID setAcc = env->GetMethodID(fldCls, "setAccessible", "(Z)V");
    jmethodID get = env->GetMethodID(fldCls, "get", "(Ljava/lang/Object;)Ljava/lang/Object;");
    jmethodID getName = env->GetMethodID(fldCls, "getName", "()Ljava/lang/String;");
    static const char* kNames[] = {"org/cocos2dx/lib/Cocos2dxActivity", "org/cocos2dx/lib/Cocos2dxHelper", "com/customRobTop/BaseRobTopActivity",
                                   "com/customRobTop/DefaultRobTopActivity", "com/geode/launcher/GeometryDashActivity", "com/geode/launcher/utils/GeodeUtils"};
    for (const char* name : kNames) {
        jclass k = cocos2d::JniHelper::getClassID(name, env);
        if (!k) { jclear(env); continue; }
        auto fields = (jobjectArray)env->CallObjectMethod(k, getFields);
        if (jclear(env) || !fields) continue;
        const jsize n = env->GetArrayLength(fields);
        for (jsize i = 0; i < n; ++i) {
            jobject f = env->GetObjectArrayElement(fields, i);
            env->CallVoidMethod(f, setAcc, JNI_TRUE);
            jclear(env);
            jobject v = env->CallObjectMethod(f, get, (jobject) nullptr);
            if (jclear(env) || !v) { env->DeleteLocalRef(f); continue; }
            if (env->IsInstanceOf(v, actCls)) {
                auto fn = (jstring)env->CallObjectMethod(f, getName);
                const char* c = fn ? env->GetStringUTFChars(fn, nullptr) : nullptr;
                geode::log::info("switch overlay: the Activity is {}.{}", name, c ? c : "?");
                if (c) env->ReleaseStringUTFChars(fn, c);
                jobject g = env->NewGlobalRef(v);
                env->DeleteLocalRef(f);
                env->DeleteLocalRef(v);
                return g;
            }
            env->DeleteLocalRef(f);
            env->DeleteLocalRef(v);
        }
    }
    return nullptr;
}

inline bool javaInit(JNIEnv* env) {
    if (g_javaState != 0) return g_javaState > 0;
    g_javaState = -1;
    g_activity = findActivity(env);
    if (!g_activity) { geode::log::warn("switch overlay: no Activity found (no view)"); return false; }
    jclass dexCl = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    if (!dexCl || jclear(env)) { geode::log::warn("switch overlay: no InMemoryDexClassLoader (Android 8 or later needed)"); return false; }
    jclass actCls = env->FindClass("android/app/Activity");
    jmethodID getLoader = env->GetMethodID(actCls, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject parent = env->CallObjectMethod(g_activity, getLoader);
    jclear(env);
    jobject buf = env->NewDirectByteBuffer((void*)switchoverlay_dex::kDex, (jlong)switchoverlay_dex::kDexSize);
    jmethodID ctor = env->GetMethodID(dexCl, "<init>", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    if (!buf || !ctor) { jclear(env); return false; }
    jobject loader = env->NewObject(dexCl, ctor, buf, parent);
    if (jclear(env) || !loader) { geode::log::warn("switch overlay: the dex did not load"); return false; }
    jclass clCls = env->FindClass("java/lang/ClassLoader");
    jmethodID loadClass = env->GetMethodID(clCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring cn = env->NewStringUTF("gdsolver.SwitchOverlay");
    auto cls = (jclass)env->CallObjectMethod(loader, loadClass, cn);
    if (jclear(env) || !cls) { geode::log::warn("switch overlay: the overlay class is missing from the dex"); return false; }
    g_cls = (jclass)env->NewGlobalRef(cls);
    g_mShow = env->GetStaticMethodID(g_cls, "show", "(Landroid/app/Activity;Ljava/lang/String;Z)V");
    g_mUpdate = env->GetStaticMethodID(g_cls, "update", "(Ljava/lang/String;)V");
    g_mHide = env->GetStaticMethodID(g_cls, "hide", "()V");
    if (jclear(env) || !g_mShow || !g_mUpdate || !g_mHide) { geode::log::warn("switch overlay: the overlay methods are missing"); return false; }
    g_javaState = 1;
    geode::log::info("switch overlay: the view class is loaded ({} dex bytes)", (unsigned)switchoverlay_dex::kDexSize);
    return true;
}

inline void callShow(const char* what, bool hold) {
    JNIEnv* env = jenv();
    if (!env || !javaInit(env)) { g_open = false; return; }
    jstring s = env->NewStringUTF(what);
    env->CallStaticVoidMethod(g_cls, g_mShow, g_activity, s, (jboolean)hold);
    if (jclear(env)) { geode::log::warn("switch overlay: show threw"); g_open = false; }
    env->DeleteLocalRef(s);
}

inline void callUpdate(const std::string& text) {
    JNIEnv* env = jenv();
    if (!env || g_javaState <= 0) return;
    jstring s = env->NewStringUTF(text.c_str());
    env->CallStaticVoidMethod(g_cls, g_mUpdate, s);
    jclear(env);
    env->DeleteLocalRef(s);
}

inline void callHide() {
    JNIEnv* env = jenv();
    if (!env || g_javaState <= 0) return;
    env->CallStaticVoidMethod(g_cls, g_mHide);
    jclear(env);
}

inline std::string holdText() {
    std::string t = g_pausing.load() ? "Pausing - waiting for this layer to end" : "Section search";
    if (!g_pausing.load() && g_horizon.load() > 0) t += " - layer " + std::to_string(g_layer.load()) + "/" + std::to_string(g_horizon.load());
    return t;
}
#endif

// Whether this session should show one: on by default for the person's own game, forced with cfg switchoverlay=2 in a worker, off with 0.
inline bool wanted() {
    if (g_switchOverlay <= 0) return false;
    if (g_switchOverlay >= 2) return true;
    return workerTag() == "local";
}

// Opened before the level is replaced (main thread). Returns at once if one is up already, the game window is minimised or there is none, or the system will not make it.
inline void show(const char* what = "Switching level") {
#ifdef GEODE_IS_WINDOWS
    if (!wanted()) return;
    if (g_open.exchange(true)) { geode::log::info("switch overlay: show asked while one is up"); return; }
    HWND gd = gameWindow();
    RECT rc{};
    if (!gd || IsIconic(gd) || !GetClientRect(gd, &rc) || rc.right - rc.left < 64 || rc.bottom - rc.top < 64) { geode::log::info("switch overlay: no game window to cover"); g_open = false; return; }
    geode::log::info("switch overlay: show ({})", what ? what : "");
    POINT tl{0, 0};
    ClientToScreen(gd, &tl);
    g_rect = RECT{tl.x, tl.y, tl.x + (rc.right - rc.left), tl.y + (rc.bottom - rc.top)};
    g_owner = gd;
    g_text = what ? what : "Switching level";
    g_frames = 0;
    g_since = GetTickCount64();
    if (!g_ready) g_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ResetEvent(g_ready);
    HANDLE th = CreateThread(nullptr, 0, threadMain, nullptr, 0, nullptr);
    if (!th) { g_open = false; return; }
    CloseHandle(th);
    WaitForSingleObject(g_ready, 500);   // on screen before the heavy work starts (not for long: the window is made in a few ms)
#elif defined(GEODE_IS_ANDROID)
    if (!wanted()) return;
    if (g_open.exchange(true)) { geode::log::info("switch overlay: show asked while one is up"); return; }
    geode::log::info("switch overlay: show ({}) [view]", what ? what : "");
    g_since = nowMs();
    callShow(what ? what : "Switching level", g_hold.load());
#else
    (void)what;
#endif
}

// Closed at the first frame of the new layer (main thread); a no-op when none is up.
inline void hide() {
#ifdef GEODE_IS_WINDOWS
    g_hold = false;
    g_pausing = false;
    if (HWND h = g_hwnd.load()) { geode::log::info("switch overlay: hide"); PostMessageW(h, WM_CLOSE, 0, 0); }
#elif defined(GEODE_IS_ANDROID)
    g_hold = false;
    g_pausing = false;
    if (g_open.exchange(false)) { geode::log::info("switch overlay: hide [view] after {} ms", (long long)(nowMs() - g_since.load())); callHide(); }
#endif
}

// The section search (T292). Called by the main thread every frame (and once when the search is created) with whether a search is in flight: the window comes up with the first slice, stays up through
// all of it with no blinking -- a short gap between two searches does not close it, 20 frames without one do -- and goes when the search is over, however it ended (done, dropped, the session over, the level rebuilt).
inline void secTick(bool inFlight) {
    if (g_secUserPause) { if (g_hold.load()) hide(); return; }   // the pause menu of a section search is up: no window over it
#ifdef GEODE_IS_WINDOWS
    static int s_idle = 0;
    if (!g_hold.load()) {
        if (!inFlight || !wanted()) return;
        s_idle = 0;
        g_layer = 0; g_horizon = 0;
        g_beat = GetTickCount64();
        g_hold = true;
        show("Section search");
        if (!g_hwnd.load()) g_hold = false;   // none could be made: nothing to hold
        return;
    }
    g_beat = GetTickCount64();
    if (inFlight) s_idle = 0;
    else if (++s_idle > 20) hide();   // hide() also drops the hold
#elif defined(GEODE_IS_ANDROID)
    static int s_idle = 0;
    static unsigned long long s_upd = 0;
    const unsigned long long now = nowMs();
    if (!g_hold.load()) {
        if (!inFlight || !wanted()) return;
        s_idle = 0;
        g_layer = 0; g_horizon = 0;
        g_beat = now;
        g_hold = true;
        show("Section search");
        if (!g_open.load()) g_hold = false;   // none could be made: nothing to hold
        s_upd = now;
        return;
    }
    g_beat = now;
    if (inFlight) s_idle = 0;
    else if (++s_idle > 20) { hide(); return; }
    if (now - s_upd >= 250) { s_upd = now; callUpdate(holdText()); }   // the words and a sign of life for the view's own watchdog
#else
    (void)inFlight;
#endif
}

// Called at the top of every GJBaseGameLayer::update: a window is up and a frame has passed with no new PlayLayer::init (the build is over and the new layer has run) -> close it.
// (A pointer comparison would miss a new layer built at the old one's address.)
inline void frame() {
#ifdef GEODE_IS_WINDOWS
    static unsigned s_last = 0;
    static bool s_sawInit = false;
    if (!g_hwnd.load()) { s_last = g_plInits; s_sawInit = false; return; }
    if (g_plInits != s_last) { s_last = g_plInits; s_sawInit = true; return; }
    if (s_sawInit && g_hwnd.load()) { s_sawInit = false; hide(); }
#elif defined(GEODE_IS_ANDROID)
    static unsigned s_last = 0;
    static bool s_sawInit = false;
    if (!g_open.load()) { s_last = g_plInits; s_sawInit = false; return; }
    if (g_plInits != s_last) { s_last = g_plInits; s_sawInit = true; return; }
    if (s_sawInit) { s_sawInit = false; hide(); }
#endif
}

}  // namespace switchoverlay
}  // namespace p1
