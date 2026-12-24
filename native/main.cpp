#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "vaxee_hid.hpp"

using namespace Gdiplus;

namespace {

constexpr wchar_t WND_CLASS[] = L"VAXEEHub_LiquidGlass_Wnd";
constexpr wchar_t APP_TITLE[] = L"VAXEE Hub";
constexpr wchar_t APP_USER_MODEL_ID[] = L"VAXEEHub.MouseDriver.1";
constexpr wchar_t MUTEX_NAME[] = L"Local\\VAXEEHub_Native_SingleInstance_v2";
constexpr wchar_t REG_APP_KEY[] = L"Software\\VAXEEHub";
constexpr wchar_t REG_RUN_KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t REG_RUN_VAL[] = L"VAXEEHub";

constexpr float LOGICAL_W = 560.0f;
constexpr float LOGICAL_H = 628.0f;

constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_STATE = WM_APP + 2;
constexpr UINT WM_APP_ACTION = WM_APP + 3;
constexpr UINT WM_APP_DIAG = WM_APP + 4;
constexpr UINT WM_APP_WAKE = WM_APP + 5;

constexpr UINT_PTR TIMER_POLL = 1;
constexpr UINT_PTR TIMER_HOTPLUG = 2;
constexpr UINT_PTR TIMER_ANIM = 3;
constexpr UINT_PTR TIMER_TRIM = 4;
constexpr UINT_PTR TIMER_RETRY = 5;
constexpr UINT_PTR TIMER_WAKE_REFRESH = 6;
constexpr UINT_PTR TIMER_REARM_RAW = 7;

constexpr UINT MENU_SHOW = 1001;
constexpr UINT MENU_REFRESH = 1002;
constexpr UINT MENU_COMP = 1003;
constexpr UINT MENU_MSYNC = 1004;
constexpr UINT MENU_AUTOSTART = 1005;
constexpr UINT MENU_EXIT = 1006;
constexpr UINT MENU_RATE_BASE = 2000;

constexpr DWORD DBT_DEVNODES_CHANGED_VAL = 0x0007;

struct Palette {
    bool dark;
    Color canvas_top;
    Color canvas_bot;
    Color card_top;
    Color card_bot;
    Color card_border_top;
    Color card_border_bot;
    Color card_sheen;
    Color text_primary;
    Color text_secondary;
    Color text_tertiary;
    Color divider;
    Color track_bg;
    Color track_border;
    Color accent_bg;
    Color accent_fg;
    Color hover_bg;
    Color btn_bg;
    Color btn_hover;
    Color btn_border;
    Color switch_off_bg;
    Color switch_thumb_off;
    Color switch_thumb_on;
    Color input_bg;
    Color input_border;
    Color err_text;
};

const Palette LIGHT_PAL = {
    false,
    Color(84, 246, 247, 250),
    Color(64, 242, 244, 248),
    Color(206, 255, 255, 255),
    Color(156, 249, 250, 253),
    Color(245, 255, 255, 255),
    Color(26, 0, 0, 0),
    Color(215, 255, 255, 255),
    Color(255, 17, 17, 19),
    Color(255, 92, 92, 98),
    Color(255, 122, 122, 128),
    Color(20, 0, 0, 0),
    Color(16, 0, 0, 0),
    Color(18, 0, 0, 0),
    Color(255, 17, 17, 19),
    Color(255, 255, 255, 255),
    Color(18, 0, 0, 0),
    Color(165, 255, 255, 255),
    Color(28, 0, 0, 0),
    Color(28, 0, 0, 0),
    Color(36, 0, 0, 0),
    Color(255, 255, 255, 255),
    Color(255, 255, 255, 255),
    Color(205, 255, 255, 255),
    Color(32, 0, 0, 0),
    Color(255, 220, 38, 38),
};

const Palette DARK_PAL = {
    true,
    Color(102, 18, 18, 22),
    Color(136, 14, 14, 18),
    Color(30, 255, 255, 255),
    Color(14, 255, 255, 255),
    Color(72, 255, 255, 255),
    Color(16, 255, 255, 255),
    Color(44, 255, 255, 255),
    Color(255, 245, 245, 247),
    Color(255, 161, 161, 166),
    Color(255, 120, 120, 126),
    Color(22, 255, 255, 255),
    Color(18, 255, 255, 255),
    Color(26, 255, 255, 255),
    Color(255, 245, 245, 247),
    Color(255, 17, 17, 19),
    Color(22, 255, 255, 255),
    Color(22, 255, 255, 255),
    Color(54, 255, 255, 255),
    Color(42, 255, 255, 255),
    Color(40, 255, 255, 255),
    Color(255, 245, 245, 247),
    Color(255, 17, 17, 19),
    Color(22, 255, 255, 255),
    Color(40, 255, 255, 255),
    Color(255, 248, 113, 113),
};

// Hit-test region IDs
enum HitId {
    HIT_NONE = 0,
    HIT_DRAG,
    HIT_BTN_THEME,
    HIT_BTN_REFRESH,
    HIT_BTN_MIN,
    HIT_BTN_CLOSE,
    HIT_RATE_0,
    HIT_RATE_1,
    HIT_RATE_2,
    HIT_RATE_3,
    HIT_RATE_4,
    HIT_SW_COMP,
    HIT_SW_MSYNC,
    HIT_SLIDER,
    HIT_DPI_BOX,
    HIT_BTN_APPLY,
    HIT_CHK_AUTOSTART,
    HIT_CHK_MINTRAY,
    HIT_BTN_DIAG,
};

struct Layout {
    RectF drag_area;
    RectF emblem;
    RectF btn_theme, btn_refresh, btn_min, btn_close;
    RectF card_bat;
    RectF bat_bar;
    RectF card_poll;
    RectF seg_track;
    RectF seg_item[5];
    RectF card_ctrl;
    RectF sw_comp;
    RectF sw_msync;
    RectF slider;
    RectF dpi_box;
    RectF btn_apply;
    RectF chk_autostart;
    RectF chk_mintray;
    RectF btn_diag;
    RectF status_bar;
};

Layout build_layout() {
    Layout L{};
    float mx = 22.0f;
    float cw = LOGICAL_W - mx * 2.0f; // 516

    // Top Header (y: 18..56)
    L.emblem = RectF(mx + 2, 20, 32, 32);
    L.drag_area = RectF(mx, 14, 348, 44);
    float bx = LOGICAL_W - mx - 30;
    L.btn_close   = RectF(bx, 21, 30, 30); bx -= 38;
    L.btn_min     = RectF(bx, 21, 30, 30); bx -= 38;
    L.btn_refresh = RectF(bx, 21, 30, 30); bx -= 38;
    L.btn_theme   = RectF(bx, 21, 30, 30);

    // Card 1: Battery (y: 68..154)
    L.card_bat = RectF(mx, 68, cw, 86);
    L.bat_bar  = RectF(mx + 20, 68 + 64, cw - 40, 7);

    // Card 2: Polling Rate (y: 168..274)
    L.card_poll = RectF(mx, 168, cw, 106);
    L.seg_track = RectF(mx + 20, 168 + 44, cw - 40, 44);
    float sw = (L.seg_track.Width - 8.0f) / 5.0f;
    for (int i = 0; i < 5; ++i) {
        L.seg_item[i] = RectF(L.seg_track.X + 4.0f + i * sw, L.seg_track.Y + 4.0f, sw, L.seg_track.Height - 8.0f);
    }

    // Card 3: Performance + DPI (y: 288..540)
    L.card_ctrl = RectF(mx, 288, cw, 250);
    L.sw_comp   = RectF(mx + cw - 20 - 46, 288 + 23, 46, 26);
    L.sw_msync  = RectF(mx + cw - 20 - 46, 288 + 94, 46, 26);
    L.slider    = RectF(mx + 20, 288 + 194, 286, 28);
    L.dpi_box   = RectF(mx + 20 + 296, 288 + 191, 98, 34);
    L.btn_apply = RectF(mx + cw - 20 - 72, 288 + 191, 72, 34);

    // Footer (y: 554..614)
    L.chk_autostart = RectF(mx + 4, 554, 102, 24);
    L.chk_mintray   = RectF(mx + 118, 554, 140, 24);
    L.btn_diag      = RectF(mx + cw - 46, 554, 46, 24);
    L.status_bar    = RectF(mx + 4, 590, cw - 8, 22);
    return L;
}

// Registry helpers
bool reg_is_light_taskbar() {
    DWORD val = 0, sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        return val == 1;
    }
    return false;
}

bool reg_read_dword(const wchar_t* name, DWORD def_val, DWORD& out) {
    DWORD sz = sizeof(out);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_APP_KEY, name, RRF_RT_REG_DWORD, nullptr, &out, &sz) == ERROR_SUCCESS) {
        return true;
    }
    out = def_val;
    return false;
}

void reg_write_dword(const wchar_t* name, DWORD val) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_APP_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        RegCloseKey(k);
    }
}

bool is_autostart_enabled() {
    wchar_t buf[512] = {};
    DWORD sz = sizeof(buf);
    return RegGetValueW(HKEY_CURRENT_USER, REG_RUN_KEY, REG_RUN_VAL, RRF_RT_REG_SZ, nullptr, buf, &sz) == ERROR_SUCCESS && buf[0] != 0;
}

bool set_autostart(bool enabled) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return false;
    bool ok = false;
    if (enabled) {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring cmd = L"\"";
        cmd += exe;
        cmd += L"\" --minimized";
        ok = RegSetValueExW(k, REG_RUN_VAL, 0, REG_SZ, (const BYTE*)cmd.c_str(),
                            (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    } else {
        LONG r = RegDeleteValueW(k, REG_RUN_VAL);
        ok = (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(k);
    return ok;
}

void apply_dwm_glass(HWND hwnd, bool dark) {
    MARGINS m = {-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &m);
    int d = dark ? 1 : 0;
    DwmSetWindowAttribute(hwnd, 20, &d, sizeof(d));
    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
    int backdrop = 3; // DWMSBT_TRANSIENTWINDOW (Acrylic)
    DwmSetWindowAttribute(hwnd, 38, &backdrop, sizeof(backdrop));
}

void set_app_user_model_id() {
    HMODULE sh = LoadLibraryW(L"shell32.dll");
    if (!sh) return;
    using Fn = HRESULT(WINAPI*)(PCWSTR);
    auto fn = (Fn)GetProcAddress(sh, "SetCurrentProcessExplicitAppUserModelID");
    if (fn) fn(APP_USER_MODEL_ID);
}

void trim_memory() {
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

// GDI+ helper: rounded rect path
void add_round_rect(GraphicsPath& path, const RectF& r, float rad) {
    float d = std::min(rad * 2.0f, std::min(r.Width, r.Height));
    if (d <= 0.1f) { path.AddRectangle(r); return; }
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void draw_vaxee_emblem(Graphics& g, const RectF& box, bool dark) {
    float s = std::min(box.Width, box.Height);
    RectF tile(box.X + 0.5f, box.Y + 0.5f, s - 1.0f, s - 1.0f);
    GraphicsPath tp;
    add_round_rect(tp, tile, s * 0.26f);

    Color top_c = dark ? Color(32, 255, 255, 255) : Color(255, 29, 29, 31);
    Color bot_c = dark ? Color(14, 255, 255, 255) : Color(255, 11, 11, 13);
    Color bd_c  = dark ? Color(60, 255, 255, 255) : Color(42, 0, 0, 0);
    Color fg    = dark ? Color(255, 245, 245, 247) : Color(255, 255, 255, 255);

    LinearGradientBrush br(PointF(tile.X, tile.Y), PointF(tile.X, tile.Y + tile.Height), top_c, bot_c);
    g.FillPath(&br, &tp);
    Pen bp(bd_c, 1.0f);
    g.DrawPath(&bp, &tp);

    float cx = box.X + s * 0.5f;
    float cy = box.Y + s * 0.5f;
    float r = s * 0.128f;
    float stroke = s * 0.074f;
    float half_h = s * 0.246f;
    float x0 = cx - 2 * r, x1 = cx, x2 = cx + 2 * r;
    float y_top = cy - half_h, y_bot = cy + half_h;
    float y_bot_arc = y_bot - r, y_top_arc = y_top + r;

    GraphicsPath lp;
    lp.AddLine(x0, y_top + stroke * 0.15f, x0, y_bot_arc);
    lp.AddArc(x0, y_bot_arc - r, 2 * r, 2 * r, 180.0f, -180.0f);
    lp.AddLine(x1, y_bot_arc, x1, y_top_arc);
    lp.AddArc(x1, y_top_arc - r, 2 * r, 2 * r, 180.0f, 180.0f);
    lp.AddLine(x2, y_top_arc, x2, y_bot - stroke * 0.15f);

    Pen pen(fg, stroke);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    g.DrawPath(&pen, &lp);

    float dr = stroke * 0.62f;
    SolidBrush dbr(fg);
    g.FillEllipse(&dbr, cx - r - dr, cy - s * 0.042f - dr, dr * 2.0f, dr * 2.0f);
    g.FillEllipse(&dbr, cx + r - dr, cy + s * 0.042f - dr, dr * 2.0f, dr * 2.0f);
}

void draw_glass_card(Graphics& g, const RectF& r, float rad, const Palette& pal) {
    GraphicsPath path;
    add_round_rect(path, r, rad);

    LinearGradientBrush fill(PointF(r.X, r.Y), PointF(r.X, r.Y + r.Height), pal.card_top, pal.card_bot);
    g.FillPath(&fill, &path);

    LinearGradientBrush border_br(PointF(r.X, r.Y), PointF(r.X, r.Y + r.Height), pal.card_border_top, pal.card_border_bot);
    Pen border_pen(&border_br, 1.0f);
    g.DrawPath(&border_pen, &path);

    // Subtle Apple Liquid Glass inner top specular highlight
    float sx1 = r.X + rad * 0.75f;
    float sx2 = r.X + r.Width - rad * 0.75f;
    Color c0(0, pal.card_sheen.GetR(), pal.card_sheen.GetG(), pal.card_sheen.GetB());
    LinearGradientBrush sheen_br(PointF(sx1, r.Y + 1.2f), PointF(sx2, r.Y + 1.2f), c0, c0);
    Color cols[4] = {c0, pal.card_sheen, pal.card_sheen, c0};
    REAL pos[4] = {0.0f, 0.25f, 0.75f, 1.0f};
    sheen_br.SetInterpolationColors(cols, pos, 4);
    Pen sheen_pen(&sheen_br, 1.0f);
    g.DrawLine(&sheen_pen, sx1, r.Y + 1.2f, sx2, r.Y + 1.2f);
}

HICON create_tray_battery_icon(int percent, bool charging, bool online) {
    bool light_tb = reg_is_light_taskbar();
    int sz = 32;
    HDC screen = GetDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = sz;
    bi.bmiHeader.biHeight = -sz;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbm_color = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    BYTE mask_bits[32 * 4] = {};
    HBITMAP hbm_mask = CreateBitmap(sz, sz, 1, 1, mask_bits);
    ReleaseDC(nullptr, screen);
    if (!hbm_color || !bits) {
        if (hbm_color) DeleteObject(hbm_color);
        if (hbm_mask) DeleteObject(hbm_mask);
        return nullptr;
    }
    memset(bits, 0, sz * sz * 4);

    {
        Bitmap bmp(sz, sz, sz * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

        Color fg, bar;
        wchar_t text[8] = L"--";
        int pct = 0;
        if (!online || percent < 0) {
            fg = light_tb ? Color(255, 96, 96, 102) : Color(255, 152, 152, 158);
            bar = fg;
        } else {
            pct = std::max(0, std::min(100, percent));
            swprintf_s(text, L"%d", pct);
            if (charging) {
                fg = light_tb ? Color(255, 22, 163, 74) : Color(255, 74, 222, 128);
            } else if (pct <= 20) {
                fg = light_tb ? Color(255, 220, 38, 38) : Color(255, 248, 113, 113);
            } else {
                fg = light_tb ? Color(255, 17, 17, 19) : Color(255, 245, 245, 247);
            }
            bar = fg;
        }

        float fsz = (!online || percent < 0) ? 16.5f : ((wcslen(text) >= 3) ? 14.5f : 18.5f);
        FontFamily fam(L"Segoe UI");
        Font font(&fam, fsz, FontStyleBold, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        SolidBrush tbr(fg);
        g.DrawString(text, -1, &font, RectF(0, 0, (float)sz, (float)sz * 0.80f), &sf, &tbr);

        // Bottom hairline bar
        RectF track(3.0f, sz - 5.5f, sz - 6.0f, 3.8f);
        GraphicsPath tp;
        add_round_rect(tp, track, 1.9f);
        SolidBrush tr_br(light_tb ? Color(70, 0, 0, 0) : Color(70, 255, 255, 255));
        g.FillPath(&tr_br, &tp);

        if (pct > 0) {
            float fw = std::max(3.8f, track.Width * (pct / 100.0f));
            GraphicsPath fp;
            add_round_rect(fp, RectF(track.X, track.Y, fw, track.Height), 1.9f);
            SolidBrush fbr(bar);
            g.FillPath(&fbr, &fp);
        }
    }

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = hbm_color;
    ii.hbmMask = hbm_mask;
    HICON hicon = CreateIconIndirect(&ii);
    DeleteObject(hbm_color);
    DeleteObject(hbm_mask);
    return hicon;
}

// Background worker task queue
enum TaskKind { TASK_REFRESH, TASK_QUICK_POLL, TASK_SET_RATE, TASK_SET_TRACKING, TASK_SET_DPI, TASK_DIAG, TASK_STOP };
struct WorkerTask {
    TaskKind kind;
    vaxee::DeviceInfo dev;
    vaxee::MouseState cur;
    int int_arg = 0;
    bool b1 = false, b2 = false;
    bool is_bg = false;
};

struct ActionResult {
    bool ok = false;
    std::wstring msg;
};

struct App {
    HWND hwnd = nullptr;
    HINSTANCE hinst = nullptr;
    Layout L = build_layout();
    bool dark_mode = false;
    bool min_to_tray = true;
    bool autostart = false;
    bool busy = false;
    bool quitting = false;
    bool tray_notified = false;
    bool tracking_mouse = false;
    bool raw_input_armed = false;
    DWORD raw_cooldown_until = 0;
    int consec_fail = 0;
    DWORD last_full_sync_tick = 0;
    bool tray_icon_valid = false;
    int last_tray_pct = -999;
    bool last_tray_chg = false;
    bool last_tray_online = false;
    bool last_tray_light = false;
    UINT dpi = 96;

    // Offscreen 32bpp PARGB DIB buffer (freed when hidden to tray!)
    HBITMAP dib_bmp = nullptr;
    void* dib_bits = nullptr;
    int dib_w = 0, dib_h = 0;

    // Hardware state
    vaxee::MouseState state;
    std::wstring status_text = L"正在连接鼠标...";
    int status_tone = 0; // 0=muted, 1=ok, -1=err

    // Interactive UI state
    HitId hover_id = HIT_NONE;
    HitId pressed_id = HIT_NONE;
    bool dragging_slider = false;
    int ui_dpi = 800;
    bool editing_dpi = false;
    std::wstring dpi_edit_buf;

    // Smooth animations (active only when moving; 0% CPU when settled)
    float seg_anim_x = -1.0f;
    float seg_target_x = -1.0f;
    float comp_anim = 0.0f;
    float comp_target = 0.0f;
    float msync_anim = 0.0f;
    float msync_target = 0.0f;
    bool anim_running = false;

    // Tray icon
    NOTIFYICONDATAW nid{};
    HICON tray_hicon = nullptr;
    UINT wm_taskbar_created = 0;

    // Worker thread
    std::thread worker;
    std::mutex q_mtx;
    std::condition_variable q_cv;
    std::deque<WorkerTask> queue;

    const Palette& pal() const { return dark_mode ? DARK_PAL : LIGHT_PAL; }
    float scale() const { return (float)dpi / 96.0f; }

    void free_dib() {
        if (dib_bmp) {
            DeleteObject(dib_bmp);
            dib_bmp = nullptr;
            dib_bits = nullptr;
            dib_w = dib_h = 0;
        }
    }

    void ensure_dib(int w, int h) {
        if (dib_bmp && dib_w == w && dib_h == h) return;
        free_dib();
        HDC screen = GetDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        dib_bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &dib_bits, nullptr, 0);
        ReleaseDC(nullptr, screen);
        dib_w = w;
        dib_h = h;
    }

    void start_anim() {
        if (!anim_running) {
            anim_running = true;
            SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
        }
    }

    void step_anim() {
        bool moving = false;
        auto approach = [&](float& cur, float tgt, float speed) {
            float d = tgt - cur;
            if (std::fabs(d) < 0.015f) {
                cur = tgt;
            } else {
                cur += d * speed;
                moving = true;
            }
        };
        if (seg_target_x >= 0.0f) {
            if (seg_anim_x < 0.0f) seg_anim_x = seg_target_x;
            else approach(seg_anim_x, seg_target_x, 0.30f);
        }
        approach(comp_anim, comp_target, 0.34f);
        approach(msync_anim, msync_target, 0.34f);

        InvalidateRect(hwnd, nullptr, FALSE);
        if (!moving) {
            anim_running = false;
            KillTimer(hwnd, TIMER_ANIM);
        }
    }

    void push_task(WorkerTask t) {
        {
            std::lock_guard<std::mutex> lk(q_mtx);
            queue.push_back(std::move(t));
        }
        q_cv.notify_one();
    }

    void arm_raw_wake() {
        if (raw_input_armed || !hwnd) return;
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01; // HID_USAGE_PAGE_GENERIC
        rid.usUsage = 0x02;     // HID_USAGE_GENERIC_MOUSE
        rid.dwFlags = RIDEV_INPUTSINK;
        rid.hwndTarget = hwnd;
        if (RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
            raw_input_armed = true;
        }
    }

    void disarm_raw_wake() {
        if (!raw_input_armed) return;
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01;
        rid.usUsage = 0x02;
        rid.dwFlags = RIDEV_REMOVE;
        rid.hwndTarget = nullptr;
        RegisterRawInputDevices(&rid, 1, sizeof(rid));
        raw_input_armed = false;
    }

    void start_worker() {
        worker = std::thread([this]() {
            while (true) {
                WorkerTask t;
                {
                    std::unique_lock<std::mutex> lk(q_mtx);
                    q_cv.wait(lk, [&]() { return !queue.empty(); });
                    t = std::move(queue.front());
                    queue.pop_front();
                }
                if (t.kind == TASK_STOP) break;

                if (t.kind == TASK_REFRESH) {
                    do_refresh(t.is_bg);
                } else if (t.kind == TASK_QUICK_POLL) {
                    auto* st = new vaxee::MouseState();
                    if (vaxee::read_battery_quick(t.cur, *st)) {
                        WPARAM flags = (t.is_bg ? 1 : 0) | 2;
                        PostMessageW(hwnd, WM_APP_STATE, flags, (LPARAM)st);
                    } else {
                        delete st;
                        do_refresh(t.is_bg);
                    }
                } else if (t.kind == TASK_SET_RATE) {
                    auto* res = new ActionResult();
                    res->ok = vaxee::set_polling_rate(t.dev, t.int_arg, t.cur, res->msg);
                    PostMessageW(hwnd, WM_APP_ACTION, 0, (LPARAM)res);
                    do_refresh(false);
                } else if (t.kind == TASK_SET_TRACKING) {
                    auto* res = new ActionResult();
                    res->ok = vaxee::set_tracking_mode(t.dev, t.b1, t.b2, t.cur.tracking_len);
                    if (res->ok) {
                        res->msg = std::wstring(L"已更新 · 竞技模式 ") + (t.b1 ? L"开" : L"关") +
                                   L" · Motion Sync " + (t.b2 ? L"开" : L"关");
                    } else {
                        res->msg = L"更新模式失败，请确认鼠标已唤醒";
                    }
                    PostMessageW(hwnd, WM_APP_ACTION, 0, (LPARAM)res);
                    do_refresh(false);
                } else if (t.kind == TASK_SET_DPI) {
                    auto* res = new ActionResult();
                    res->ok = vaxee::set_current_dpi(t.dev, t.int_arg, t.cur, res->msg);
                    PostMessageW(hwnd, WM_APP_ACTION, 0, (LPARAM)res);
                    do_refresh(false);
                } else if (t.kind == TASK_DIAG) {
                    auto* txt = new std::wstring(vaxee::read_diagnostics_text(t.dev));
                    PostMessageW(hwnd, WM_APP_DIAG, 0, (LPARAM)txt);
                }
            }
        });
    }

    void do_refresh(bool is_bg = false) {
        auto devs = vaxee::enumerate_devices();
        auto* st = new vaxee::MouseState();
        if (!devs.empty()) {
            *st = vaxee::read_mouse_state(devs[0]);
        }
        PostMessageW(hwnd, WM_APP_STATE, is_bg ? 1 : 0, (LPARAM)st);
    }

    void trigger_refresh(bool is_bg = false, bool allow_quick = false) {
        if (busy) return;
        busy = true;
        bool visible = hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd);
        if (visible) {
            status_text = L"正在同步...";
            status_tone = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        WorkerTask t{};
        t.is_bg = is_bg;
        if (allow_quick && !visible && state.online && state.has_device &&
            !state.device.path.empty() && state.polling_hz > 0) {
            t.kind = TASK_QUICK_POLL;
            t.cur = state;
        } else {
            t.kind = TASK_REFRESH;
        }
        push_task(std::move(t));
    }

    void update_tray(bool force_icon = false) {
        bool light_tb = reg_is_light_taskbar();
        bool need_icon = force_icon || !tray_icon_valid ||
                         last_tray_pct != state.battery_percent ||
                         last_tray_chg != state.charging ||
                         last_tray_online != state.online ||
                         last_tray_light != light_tb;
        if (need_icon) {
            HICON next = create_tray_battery_icon(state.battery_percent, state.charging, state.online);
            if (next) {
                if (tray_hicon) DestroyIcon(tray_hicon);
                tray_hicon = next;
                nid.hIcon = tray_hicon;
                tray_icon_valid = true;
                last_tray_pct = state.battery_percent;
                last_tray_chg = state.charging;
                last_tray_online = state.online;
                last_tray_light = light_tb;
            }
        }
        if (!state.has_device) {
            wcscpy_s(nid.szTip, L"VAXEE Hub — 未检测到鼠标");
        } else if (!state.online) {
            swprintf_s(nid.szTip, L"%ls — 休眠/未响应", state.model_name.c_str());
        } else {
            swprintf_s(nid.szTip, L"%ls\n电量 %d%%%ls · %d Hz",
                       state.model_name.c_str(), state.battery_percent,
                       state.charging ? L" (充电中)" : L"", state.polling_hz);
        }
        nid.uFlags = need_icon ? (NIF_ICON | NIF_TIP) : NIF_TIP;
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }

    void add_tray() {
        ZeroMemory(&nid, sizeof(nid));
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd;
        nid.uID = 1;
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        nid.uCallbackMessage = WM_APP_TRAY;
        if (tray_hicon) { DestroyIcon(tray_hicon); tray_hicon = nullptr; }
        tray_icon_valid = false;
        tray_hicon = create_tray_battery_icon(-1, false, false);
        nid.hIcon = tray_hicon ? tray_hicon : LoadIconW(hinst, MAKEINTRESOURCEW(1));
        wcscpy_s(nid.szTip, L"VAXEE Hub — 正在连接...");
        Shell_NotifyIconW(NIM_ADD, &nid);
    }

    void show_tray_menu() {
        HMENU menu = CreatePopupMenu();
        wchar_t hdr[128];
        if (!state.has_device) wcscpy_s(hdr, L"VAXEE 未连接");
        else if (!state.online) swprintf_s(hdr, L"%ls (休眠)", state.model_name.c_str());
        else swprintf_s(hdr, L"%ls · %d%%%ls", state.model_name.c_str(), state.battery_percent,
                        state.charging ? L" ⚡" : L"");

        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, hdr);
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

        HMENU sub = CreatePopupMenu();
        int hw_max = state.has_device ? state.device.hardware_max_hz() : 0;
        for (int i = 0; i < 5; ++i) {
            int hz = vaxee::POLLING_RATES[i];
            wchar_t lbl[32];
            swprintf_s(lbl, L"%d Hz", hz);
            UINT flags = MF_STRING;
            if (!state.online || (hz > hw_max && state.polling_hz != hz)) flags |= MF_GRAYED;
            if (state.online && state.polling_hz == hz) flags |= MF_CHECKED;
            AppendMenuW(sub, flags, MENU_RATE_BASE + i, lbl);
        }
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)sub, L"回报率");

        UINT f_comp = MF_STRING | ((!state.online || !state.has_tracking) ? MF_GRAYED : 0) |
                      (state.competitive_mode ? MF_CHECKED : 0);
        UINT f_ms = MF_STRING | ((!state.online || !state.has_tracking) ? MF_GRAYED : 0) |
                    (state.motion_sync ? MF_CHECKED : 0);
        AppendMenuW(menu, f_comp, MENU_COMP, L"竞技模式");
        AppendMenuW(menu, f_ms, MENU_MSYNC, L"Motion Sync");

        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, MENU_REFRESH, L"立即刷新");
        AppendMenuW(menu, MF_STRING | (autostart ? MF_CHECKED : 0), MENU_AUTOSTART, L"开机自启动");
        AppendMenuW(menu, MF_STRING, MENU_SHOW, L"打开 VAXEE Hub");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, MENU_EXIT, L"退出");

        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd);
        UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                  pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(menu);

        if (cmd >= MENU_RATE_BASE && cmd < MENU_RATE_BASE + 5) {
            request_rate(vaxee::POLLING_RATES[cmd - MENU_RATE_BASE]);
        } else if (cmd == MENU_COMP) {
            request_tracking(!state.competitive_mode, state.motion_sync);
        } else if (cmd == MENU_MSYNC) {
            request_tracking(state.competitive_mode, !state.motion_sync);
        } else if (cmd == MENU_REFRESH) {
            trigger_refresh();
        } else if (cmd == MENU_AUTOSTART) {
            toggle_autostart();
        } else if (cmd == MENU_SHOW) {
            show_window();
        } else if (cmd == MENU_EXIT) {
            quit_app();
        }
    }

    void request_rate(int hz) {
        if (busy || !state.online || state.polling_hz == hz) return;
        if (hz > state.device.hardware_max_hz()) return;
        busy = true;
        wchar_t buf[64];
        swprintf_s(buf, L"正在切换回报率为 %d Hz...", hz);
        status_text = buf;
        status_tone = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        WorkerTask t{};
        t.kind = TASK_SET_RATE;
        t.dev = state.device;
        t.cur = state;
        t.int_arg = hz;
        push_task(std::move(t));
    }

    void request_tracking(bool comp, bool msync) {
        if (busy || !state.online || !state.has_tracking) return;
        busy = true;
        comp_target = comp ? 1.0f : 0.0f;
        msync_target = msync ? 1.0f : 0.0f;
        start_anim();
        status_text = L"正在更新传感器模式...";
        status_tone = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        WorkerTask t{};
        t.kind = TASK_SET_TRACKING;
        t.dev = state.device;
        t.cur = state;
        t.b1 = comp;
        t.b2 = msync;
        push_task(std::move(t));
    }

    void request_dpi(int dpi) {
        if (busy || !state.online) return;
        dpi = ((dpi + 25) / 50) * 50;
        dpi = std::max(100, std::min(26000, dpi));
        ui_dpi = dpi;
        editing_dpi = false;
        dpi_edit_buf.clear();
        busy = true;
        wchar_t buf[64];
        swprintf_s(buf, L"正在写入并激活 %d DPI...", dpi);
        status_text = buf;
        status_tone = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        WorkerTask t{};
        t.kind = TASK_SET_DPI;
        t.dev = state.device;
        t.cur = state;
        t.int_arg = dpi;
        push_task(std::move(t));
    }

    void toggle_autostart() {
        bool want = !autostart;
        if (set_autostart(want)) {
            autostart = want;
            status_text = want ? L"✓ 已开启开机自启动" : L"✓ 已取消开机自启动";
            status_tone = 1;
        } else {
            status_text = L"✕ 修改开机自启动失败";
            status_tone = -1;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void show_window() {
        ShowWindow(hwnd, SW_RESTORE);
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        if (!state.online || (GetTickCount() - last_full_sync_tick) > 30000) {
            trigger_refresh(false, false);
        }
    }

    void hide_to_tray() {
        if (anim_running) {
            anim_running = false;
            KillTimer(hwnd, TIMER_ANIM);
        }
        ShowWindow(hwnd, SW_HIDE);
        free_dib();
        trim_memory();
        if (!tray_notified) {
            tray_notified = true;
            nid.uFlags = NIF_INFO;
            wcscpy_s(nid.szInfoTitle, APP_TITLE);
            wcscpy_s(nid.szInfo, L"已最小化到系统托盘，右键图标可快速切换回报率。");
            nid.dwInfoFlags = NIIF_NONE;
            Shell_NotifyIconW(NIM_MODIFY, &nid);
        }
    }

    void quit_app() {
        quitting = true;
        disarm_raw_wake();
        Shell_NotifyIconW(NIM_DELETE, &nid);
        if (tray_hicon) { DestroyIcon(tray_hicon); tray_hicon = nullptr; }
        WorkerTask stop{};
        stop.kind = TASK_STOP;
        push_task(stop);
        if (worker.joinable()) worker.join();
        free_dib();
        DestroyWindow(hwnd);
        PostQuitMessage(0);
    }

    bool rate_enabled(int idx) const {
        if (busy || !state.online) return false;
        int hz = vaxee::POLLING_RATES[idx];
        return hz <= state.device.hardware_max_hz() || state.polling_hz == hz;
    }

    HitId hit_test(float x, float y) const {
        auto in = [&](const RectF& r) { return r.Contains(x, y); };
        if (in(L.btn_close)) return HIT_BTN_CLOSE;
        if (in(L.btn_min)) return HIT_BTN_MIN;
        if (in(L.btn_refresh)) return HIT_BTN_REFRESH;
        if (in(L.btn_theme)) return HIT_BTN_THEME;
        if (in(L.drag_area)) return HIT_DRAG;
        for (int i = 0; i < 5; ++i) {
            if (in(L.seg_item[i])) return (HitId)(HIT_RATE_0 + i);
        }
        if (in(L.sw_comp)) return HIT_SW_COMP;
        if (in(L.sw_msync)) return HIT_SW_MSYNC;
        if (in(L.slider)) return HIT_SLIDER;
        if (in(L.dpi_box)) return HIT_DPI_BOX;
        if (in(L.btn_apply)) return HIT_BTN_APPLY;
        if (in(L.chk_autostart)) return HIT_CHK_AUTOSTART;
        if (in(L.chk_mintray)) return HIT_CHK_MINTRAY;
        if (in(L.btn_diag)) return HIT_BTN_DIAG;
        return HIT_NONE;
    }

    void update_slider_from_x(float x) {
        float pad = 11.0f;
        float left = L.slider.X + pad;
        float right = L.slider.X + L.slider.Width - pad;
        float frac = (x - left) / std::max(1.0f, right - left);
        frac = std::max(0.0f, std::min(1.0f, frac));
        int step = 2 + (int)std::lround(frac * 126.0f); // 100..6400 in steps of 50
        ui_dpi = step * 50;
        editing_dpi = false;
        dpi_edit_buf.clear();
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void render(HDC hdc) {
        RECT cr{};
        GetClientRect(hwnd, &cr);
        int pw = cr.right - cr.left;
        int ph = cr.bottom - cr.top;
        if (pw <= 0 || ph <= 0) return;

        ensure_dib(pw, ph);
        if (!dib_bmp || !dib_bits) return;

        const Palette& P = pal();
        {
            Bitmap bmp(pw, ph, pw * 4, PixelFormat32bppPARGB, (BYTE*)dib_bits);
            Graphics g(&bmp);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

            // 1. Translucent Liquid Glass canvas tint over native Win11 Acrylic
            g.SetCompositingMode(CompositingModeSourceCopy);
            LinearGradientBrush bg_br(PointF(0, 0), PointF(0, (float)ph), P.canvas_top, P.canvas_bot);
            g.FillRectangle(&bg_br, 0, 0, pw, ph);

            g.SetCompositingMode(CompositingModeSourceOver);
            g.ScaleTransform(scale(), scale());

            // Subtle top specular rim
            Pen top_rim(P.card_border_top, 1.0f);
            g.DrawLine(&top_rim, 0.0f, 0.5f, LOGICAL_W, 0.5f);

            // Fonts
            FontFamily fam(L"Microsoft YaHei UI");
            FontFamily sym_fam(L"Segoe UI Symbol");
            Font f_hero(&fam, 16.0f, FontStyleBold, UnitPixel);
            Font f_sub(&fam, 11.5f, FontStyleRegular, UnitPixel);
            Font f_sec(&fam, 14.0f, FontStyleBold, UnitPixel);
            Font f_row(&fam, 13.5f, FontStyleBold, UnitPixel);
            Font f_cap(&fam, 11.5f, FontStyleRegular, UnitPixel);
            Font f_bat(&fam, 28.0f, FontStyleBold, UnitPixel);
            Font f_seg(&fam, 13.0f, FontStyleBold, UnitPixel);
            Font f_btn(&fam, 12.5f, FontStyleBold, UnitPixel);
            Font f_chk(&fam, 12.0f, FontStyleRegular, UnitPixel);
            Font f_stat(&fam, 11.5f, FontStyleRegular, UnitPixel);
            Font f_sym(&sym_fam, 13.5f, FontStyleRegular, UnitPixel);

            SolidBrush br_pri(P.text_primary);
            SolidBrush br_sec(P.text_secondary);
            SolidBrush br_ter(P.text_tertiary);

            StringFormat sf_left;
            sf_left.SetAlignment(StringAlignmentNear);
            sf_left.SetLineAlignment(StringAlignmentCenter);
            StringFormat sf_right;
            sf_right.SetAlignment(StringAlignmentFar);
            sf_right.SetLineAlignment(StringAlignmentCenter);
            StringFormat sf_center;
            sf_center.SetAlignment(StringAlignmentCenter);
            sf_center.SetLineAlignment(StringAlignmentCenter);

            // ── Header ───────────────────────────────────────────────
            draw_vaxee_emblem(g, L.emblem, dark_mode);
            std::wstring title = state.has_device ? state.model_name : L"未检测到 VAXEE 鼠标";
            std::wstring sub = L"插入鼠标或无线接收器后自动连接";
            if (state.has_device) {
                sub = state.device.connection_label();
                if (!state.firmware_version.empty()) sub += L" · " + state.firmware_version;
            }
            g.DrawString(title.c_str(), -1, &f_hero, RectF(L.emblem.X + 44, 16, 300, 22), &sf_left, &br_pri);
            g.DrawString(sub.c_str(), -1, &f_sub, RectF(L.emblem.X + 44, 38, 300, 16), &sf_left, &br_sec);

            auto draw_icon_btn = [&](const RectF& r, const wchar_t* sym, HitId id, bool danger, bool enabled) {
                bool hot = (hover_id == id) && enabled;
                bool down = (pressed_id == id) && enabled;
                Color bg = P.btn_bg;
                Color fg = P.text_primary;
                if (!enabled) {
                    fg = Color(90, fg.GetR(), fg.GetG(), fg.GetB());
                } else if (down || (hot && danger)) {
                    bg = P.accent_bg;
                    fg = P.accent_fg;
                } else if (hot) {
                    bg = P.btn_hover;
                }
                SolidBrush bbr(bg);
                Pen bpen(P.btn_border, 1.0f);
                g.FillEllipse(&bbr, r);
                g.DrawEllipse(&bpen, r);
                SolidBrush tbr(fg);
                g.DrawString(sym, -1, &f_sym, RectF(r.X, r.Y - 0.5f, r.Width, r.Height), &sf_center, &tbr);
            };
            draw_icon_btn(L.btn_theme, L"\u25D0", HIT_BTN_THEME, false, true);
            draw_icon_btn(L.btn_refresh, L"\u21BB", HIT_BTN_REFRESH, false, !busy);
            draw_icon_btn(L.btn_min, L"\u2212", HIT_BTN_MIN, false, true);
            draw_icon_btn(L.btn_close, L"\u00D7", HIT_BTN_CLOSE, true, true);

            // ── Card 1: Battery ──────────────────────────────────────
            draw_glass_card(g, L.card_bat, 20.0f, P);
            g.DrawString(L"电量", -1, &f_sec, RectF(L.card_bat.X + 20, L.card_bat.Y + 14, 160, 22), &sf_left, &br_pri);
            std::wstring bat_meta = L"等待设备连接";
            wchar_t bat_val[16] = L"--%";
            int pct = 0;
            if (state.has_device && !state.online) {
                bat_meta = L"休眠 / 未响应";
            } else if (state.online) {
                pct = std::max(0, state.battery_percent);
                swprintf_s(bat_val, L"%d%%", pct);
                if (state.charging) bat_meta = L"⚡ 充电中 · 5% 步进";
                else if (pct <= 20) bat_meta = L"低电量 · 5% 步进";
                else bat_meta = state.device.is_dongle() ? L"无线供电 · 5% 步进" : L"有线供电 · 5% 步进";
                if (state.voltage_mv > 0) {
                    wchar_t vb[32];
                    swprintf_s(vb, L" · %.2f V", state.voltage_mv / 1000.0);
                    bat_meta += vb;
                }
            }
            g.DrawString(bat_meta.c_str(), -1, &f_cap, RectF(L.card_bat.X + 20, L.card_bat.Y + 36, 300, 18), &sf_left, &br_sec);
            g.DrawString(bat_val, -1, &f_bat, RectF(L.card_bat.X + L.card_bat.Width - 130, L.card_bat.Y + 14, 110, 38), &sf_right, &br_pri);

            GraphicsPath bt_path;
            add_round_rect(bt_path, L.bat_bar, 3.5f);
            SolidBrush tr_br(P.track_bg);
            g.FillPath(&tr_br, &bt_path);
            if (pct > 0) {
                float fw = std::max(7.0f, L.bat_bar.Width * (pct / 100.0f));
                GraphicsPath bf_path;
                add_round_rect(bf_path, RectF(L.bat_bar.X, L.bat_bar.Y, fw, L.bat_bar.Height), 3.5f);
                SolidBrush acc_br(P.accent_bg);
                g.FillPath(&acc_br, &bf_path);
            }

            // ── Card 2: Polling Rate ─────────────────────────────────
            draw_glass_card(g, L.card_poll, 20.0f, P);
            g.DrawString(L"回报率", -1, &f_sec, RectF(L.card_poll.X + 20, L.card_poll.Y + 14, 120, 22), &sf_left, &br_pri);
            std::wstring poll_hint;
            if (state.online) {
                int hw_max = state.device.hardware_max_hz();
                if (!state.device.is_dongle()) poll_hint = L"有线最高 1000 Hz";
                else if (state.has_tracking && !state.competitive_mode) poll_hint = L"点选 2K+ 自动开启竞技模式";
                else {
                    wchar_t hb[48];
                    swprintf_s(hb, L"最高 %d Hz", hw_max);
                    poll_hint = hb;
                }
            }
            g.DrawString(poll_hint.c_str(), -1, &f_cap, RectF(L.card_poll.X + 140, L.card_poll.Y + 14, L.card_poll.Width - 160, 22), &sf_right, &br_sec);

            // Segmented control track
            GraphicsPath seg_tr;
            add_round_rect(seg_tr, L.seg_track, 14.0f);
            g.FillPath(&tr_br, &seg_tr);
            Pen tr_pen(P.track_border, 1.0f);
            g.DrawPath(&tr_pen, &seg_tr);

            // Hover pill
            for (int i = 0; i < 5; ++i) {
                bool is_sel = state.online && (state.polling_hz == vaxee::POLLING_RATES[i]);
                if (!is_sel && hover_id == (HitId)(HIT_RATE_0 + i) && rate_enabled(i)) {
                    RectF hr = L.seg_item[i];
                    hr.Inflate(-1.0f, -1.0f);
                    GraphicsPath hp;
                    add_round_rect(hp, hr, 10.5f);
                    SolidBrush hbr(P.hover_bg);
                    g.FillPath(&hbr, &hp);
                }
            }
            // Animated active capsule pill
            if (state.online && seg_anim_x >= 0.0f) {
                RectF pill(seg_anim_x, L.seg_item[0].Y, L.seg_item[0].Width, L.seg_item[0].Height);
                GraphicsPath pp;
                add_round_rect(pp, pill, 10.5f);
                SolidBrush pbr(P.accent_bg);
                g.FillPath(&pbr, &pp);
            }
            // Segment labels
            const wchar_t* rate_labels[5] = {L"500 Hz", L"1000 Hz", L"2K", L"4K", L"8K"};
            for (int i = 0; i < 5; ++i) {
                bool is_sel = state.online && (state.polling_hz == vaxee::POLLING_RATES[i]);
                bool en = rate_enabled(i);
                Color tc = is_sel ? P.accent_fg
                                  : (en ? P.text_primary
                                        : Color(100, P.text_tertiary.GetR(), P.text_tertiary.GetG(), P.text_tertiary.GetB()));
                SolidBrush tbr(tc);
                g.DrawString(rate_labels[i], -1, &f_seg, L.seg_item[i], &sf_center, &tbr);
            }

            // ── Card 3: Controls + DPI ───────────────────────────────
            draw_glass_card(g, L.card_ctrl, 20.0f, P);

            auto draw_switch = [&](const RectF& r, float t, bool enabled) {
                Color c_off = P.switch_off_bg;
                Color c_on = P.accent_bg;
                auto lerp = [](BYTE a, BYTE b, float k) -> BYTE { return (BYTE)(a + (b - a) * k); };
                Color bg(lerp(c_off.GetA(), c_on.GetA(), t),
                         lerp(c_off.GetR(), c_on.GetR(), t),
                         lerp(c_off.GetG(), c_on.GetG(), t),
                         lerp(c_off.GetB(), c_on.GetB(), t));
                if (!enabled) bg = Color((BYTE)(bg.GetA() * 0.45f), bg.GetR(), bg.GetG(), bg.GetB());

                GraphicsPath sp;
                add_round_rect(sp, r, r.Height * 0.5f);
                SolidBrush sbr(bg);
                g.FillPath(&sbr, &sp);
                g.DrawPath(&tr_pen, &sp);

                float m = 3.0f, d = r.Height - m * 2.0f;
                float kx = r.X + m + (r.Width - d - m * 2.0f) * t;
                if (enabled) {
                    SolidBrush sh(Color(dark_mode ? 65 : 32, 0, 0, 0));
                    g.FillEllipse(&sh, kx, r.Y + m + 1.0f, d, d);
                }
                Color th(enabled ? 255 : 140,
                         lerp(P.switch_thumb_off.GetR(), P.switch_thumb_on.GetR(), t),
                         lerp(P.switch_thumb_off.GetG(), P.switch_thumb_on.GetG(), t),
                         lerp(P.switch_thumb_off.GetB(), P.switch_thumb_on.GetB(), t));
                SolidBrush th_br(th);
                g.FillEllipse(&th_br, kx, r.Y + m, d, d);
            };

            bool trk_en = state.online && state.has_tracking && !busy;
            g.DrawString(L"竞技模式", -1, &f_row, RectF(L.card_ctrl.X + 20, L.card_ctrl.Y + 14, 240, 20), &sf_left, &br_pri);
            g.DrawString(L"锁定最高响应；无线 2K / 4K / 8K 需开启此项", -1, &f_cap, RectF(L.card_ctrl.X + 20, L.card_ctrl.Y + 36, 390, 18), &sf_left, &br_sec);
            draw_switch(L.sw_comp, comp_anim, trk_en);

            Pen div_pen(P.divider, 1.0f);
            g.DrawLine(&div_pen, L.card_ctrl.X + 20, L.card_ctrl.Y + 70, L.card_ctrl.X + L.card_ctrl.Width - 20, L.card_ctrl.Y + 70);

            g.DrawString(L"Motion Sync", -1, &f_row, RectF(L.card_ctrl.X + 20, L.card_ctrl.Y + 84, 240, 20), &sf_left, &br_pri);
            g.DrawString(L"同步传感器采样与 USB 轮询间隔", -1, &f_cap, RectF(L.card_ctrl.X + 20, L.card_ctrl.Y + 106, 390, 18), &sf_left, &br_sec);
            draw_switch(L.sw_msync, msync_anim, trk_en);

            g.DrawLine(&div_pen, L.card_ctrl.X + 20, L.card_ctrl.Y + 140, L.card_ctrl.X + L.card_ctrl.Width - 20, L.card_ctrl.Y + 140);

            // Row 3: Current DPI
            g.DrawString(L"当前灵敏度", -1, &f_row, RectF(L.card_ctrl.X + 20, L.card_ctrl.Y + 154, 160, 22), &sf_left, &br_pri);
            g.DrawString(L"100 – 26000 · 步进 50（可拖动 / 滚轮 / 点击输入）", -1, &f_cap,
                         RectF(L.card_ctrl.X + 160, L.card_ctrl.Y + 154, L.card_ctrl.Width - 180, 22), &sf_right, &br_sec);

            // Liquid Slider
            bool dpi_en = state.online && !busy;
            float pad = 11.0f;
            float sl_l = L.slider.X + pad;
            float sl_w = L.slider.Width - pad * 2.0f;
            float sl_cy = L.slider.Y + L.slider.Height * 0.5f;
            float frac = std::max(0.0f, std::min(1.0f, (float)(ui_dpi - 100) / (6400.0f - 100.0f)));
            float kx = sl_l + sl_w * frac;

            GraphicsPath sl_tr;
            add_round_rect(sl_tr, RectF(sl_l, sl_cy - 3.0f, sl_w, 6.0f), 3.0f);
            g.FillPath(&tr_br, &sl_tr);

            Color sf_col = dpi_en ? P.accent_bg : Color(85, P.accent_bg.GetR(), P.accent_bg.GetG(), P.accent_bg.GetB());
            GraphicsPath sl_fl;
            add_round_rect(sl_fl, RectF(sl_l, sl_cy - 3.0f, std::max(6.0f, kx - sl_l), 6.0f), 3.0f);
            SolidBrush sf_br(sf_col);
            g.FillPath(&sf_br, &sl_fl);

            float kr = 9.5f;
            if (dpi_en) {
                SolidBrush ksh(Color(dark_mode ? 90 : 38, 0, 0, 0));
                g.FillEllipse(&ksh, kx - kr, sl_cy - kr + 1.2f, kr * 2, kr * 2);
            }
            SolidBrush kbr(Color(255, 255, 255, 255));
            Pen kpen(dark_mode ? Color(190, 255, 255, 255) : Color(40, 0, 0, 0), 1.0f);
            g.FillEllipse(&kbr, kx - kr, sl_cy - kr, kr * 2, kr * 2);
            g.DrawEllipse(&kpen, kx - kr, sl_cy - kr, kr * 2, kr * 2);

            // DPI Numeric Glass Pill
            GraphicsPath db_p;
            add_round_rect(db_p, L.dpi_box, 17.0f);
            SolidBrush db_br(P.input_bg);
            g.FillPath(&db_br, &db_p);
            Pen db_pen(editing_dpi ? P.accent_bg : P.input_border, editing_dpi ? 1.6f : 1.0f);
            g.DrawPath(&db_pen, &db_p);

            wchar_t dpi_txt[32];
            if (editing_dpi) {
                swprintf_s(dpi_txt, L"%ls|", dpi_edit_buf.c_str());
            } else {
                swprintf_s(dpi_txt, L"%d DPI", ui_dpi);
            }
            g.DrawString(dpi_txt, -1, &f_seg, L.dpi_box, &sf_center, &br_pri);

            // Apply Pill Button
            GraphicsPath ap_p;
            add_round_rect(ap_p, L.btn_apply, 17.0f);
            Color ap_bg = dpi_en ? P.accent_bg : Color(36, P.accent_bg.GetR(), P.accent_bg.GetG(), P.accent_bg.GetB());
            if (dpi_en && (hover_id == HIT_BTN_APPLY || pressed_id == HIT_BTN_APPLY)) {
                ap_bg = dark_mode ? Color(255, 224, 224, 229) : Color(255, 44, 44, 48);
            }
            Color ap_fg = dpi_en ? P.accent_fg : Color(110, P.text_tertiary.GetR(), P.text_tertiary.GetG(), P.text_tertiary.GetB());
            SolidBrush ap_br(ap_bg);
            g.FillPath(&ap_br, &ap_p);
            SolidBrush ap_tbr(ap_fg);
            g.DrawString(L"应用", -1, &f_btn, L.btn_apply, &sf_center, &ap_tbr);

            // ── Footer Checkboxes & Diagnostics ──────────────────────
            auto draw_chk = [&](const RectF& r, const wchar_t* lbl, bool checked, HitId id) {
                float bs = 15.0f;
                RectF box(r.X, r.Y + (r.Height - bs) * 0.5f, bs, bs);
                GraphicsPath bp;
                add_round_rect(bp, box, 4.5f);
                if (checked) {
                    SolidBrush fbr(P.accent_bg);
                    g.FillPath(&fbr, &bp);
                    Pen ck_pen(P.accent_fg, 1.85f);
                    ck_pen.SetStartCap(LineCapRound);
                    ck_pen.SetEndCap(LineCapRound);
                    ck_pen.SetLineJoin(LineJoinRound);
                    PointF pts[3] = {
                        PointF(box.X + 3.6f, box.Y + 7.7f),
                        PointF(box.X + 6.4f, box.Y + 10.6f),
                        PointF(box.X + 11.6f, box.Y + 4.7f),
                    };
                    g.DrawLines(&ck_pen, pts, 3);
                } else {
                    SolidBrush ib(P.input_bg);
                    g.FillPath(&ib, &bp);
                    Pen bpen(P.btn_border, 1.2f);
                    g.DrawPath(&bpen, &bp);
                }
                SolidBrush lbr(hover_id == id ? P.text_primary : P.text_secondary);
                g.DrawString(lbl, -1, &f_chk, RectF(r.X + bs + 8, r.Y, r.Width - bs - 8, r.Height), &sf_left, &lbr);
            };
            draw_chk(L.chk_autostart, L"开机自启动", autostart, HIT_CHK_AUTOSTART);
            draw_chk(L.chk_mintray, L"关闭最小化到托盘", min_to_tray, HIT_CHK_MINTRAY);

            SolidBrush dbr(hover_id == HIT_BTN_DIAG ? P.text_primary : P.text_secondary);
            g.DrawString(L"诊断", -1, &f_chk, L.btn_diag, &sf_right, &dbr);

            Color st_c = (status_tone < 0) ? P.err_text : ((status_tone > 0) ? P.text_primary : P.text_tertiary);
            SolidBrush sbr(st_c);
            g.DrawString(status_text.c_str(), -1, &f_stat, L.status_bar, &sf_left, &sbr);
        }

        HDC mem = CreateCompatibleDC(hdc);
        HGDIOBJ old = SelectObject(mem, dib_bmp);
        BitBlt(hdc, 0, 0, pw, ph, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteDC(mem);
    }

    LRESULT handle_msg(UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == wm_taskbar_created && wm_taskbar_created != 0) {
            add_tray();
            update_tray(true);
            return 0;
        }
        switch (msg) {
            case WM_ERASEBKGND:
                return 1;

            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd, &ps);
                render(hdc);
                EndPaint(hwnd, &ps);
                return 0;
            }

            case WM_DPICHANGED: {
                dpi = HIWORD(wParam);
                const RECT* nr = (const RECT*)lParam;
                SetWindowPos(hwnd, nullptr, nr->left, nr->top,
                             (int)std::lround(LOGICAL_W * scale()),
                             (int)std::lround(LOGICAL_H * scale()),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            case WM_SETCURSOR: {
                if (LOWORD(lParam) == HTCLIENT) {
                    bool hand = (hover_id != HIT_NONE && hover_id != HIT_DRAG);
                    if (hover_id >= HIT_RATE_0 && hover_id <= HIT_RATE_4) {
                        hand = rate_enabled(hover_id - HIT_RATE_0);
                    }
                    SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
                    return TRUE;
                }
                break;
            }

            case WM_MOUSEMOVE: {
                if (!tracking_mouse) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                    tracking_mouse = true;
                }
                float x = (float)GET_X_LPARAM(lParam) / scale();
                float y = (float)GET_Y_LPARAM(lParam) / scale();
                if (dragging_slider && state.online && !busy) {
                    update_slider_from_x(x);
                    return 0;
                }
                HitId h = hit_test(x, y);
                if (h != hover_id) {
                    hover_id = h;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }

            case WM_MOUSELEAVE:
                tracking_mouse = false;
                if (hover_id != HIT_NONE) {
                    hover_id = HIT_NONE;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;

            case WM_LBUTTONDOWN: {
                float x = (float)GET_X_LPARAM(lParam) / scale();
                float y = (float)GET_Y_LPARAM(lParam) / scale();
                HitId h = hit_test(x, y);

                if (h != HIT_DPI_BOX && editing_dpi) {
                    if (!dpi_edit_buf.empty()) {
                        int v = _wtoi(dpi_edit_buf.c_str());
                        ui_dpi = std::max(100, std::min(26000, ((v + 25) / 50) * 50));
                    }
                    editing_dpi = false;
                    dpi_edit_buf.clear();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }

                if (h == HIT_DRAG) {
                    ReleaseCapture();
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    return 0;
                }
                if (h == HIT_SLIDER && state.online && !busy) {
                    dragging_slider = true;
                    SetCapture(hwnd);
                    update_slider_from_x(x);
                    return 0;
                }
                pressed_id = h;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            case WM_LBUTTONUP: {
                if (dragging_slider) {
                    dragging_slider = false;
                    ReleaseCapture();
                    return 0;
                }
                float x = (float)GET_X_LPARAM(lParam) / scale();
                float y = (float)GET_Y_LPARAM(lParam) / scale();
                HitId h = hit_test(x, y);
                HitId p = pressed_id;
                pressed_id = HIT_NONE;
                InvalidateRect(hwnd, nullptr, FALSE);
                if (h != p || h == HIT_NONE) return 0;

                if (h == HIT_BTN_THEME) {
                    dark_mode = !dark_mode;
                    reg_write_dword(L"DarkMode", dark_mode ? 1 : 0);
                    apply_dwm_glass(hwnd, dark_mode);
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (h == HIT_BTN_REFRESH) {
                    trigger_refresh();
                } else if (h == HIT_BTN_MIN) {
                    ShowWindow(hwnd, SW_MINIMIZE);
                } else if (h == HIT_BTN_CLOSE) {
                    if (min_to_tray) hide_to_tray();
                    else quit_app();
                } else if (h >= HIT_RATE_0 && h <= HIT_RATE_4) {
                    int idx = h - HIT_RATE_0;
                    if (rate_enabled(idx)) request_rate(vaxee::POLLING_RATES[idx]);
                } else if (h == HIT_SW_COMP) {
                    request_tracking(!state.competitive_mode, state.motion_sync);
                } else if (h == HIT_SW_MSYNC) {
                    request_tracking(state.competitive_mode, !state.motion_sync);
                } else if (h == HIT_DPI_BOX && state.online && !busy) {
                    editing_dpi = true;
                    dpi_edit_buf = std::to_wstring(ui_dpi);
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (h == HIT_BTN_APPLY) {
                    if (editing_dpi && !dpi_edit_buf.empty()) {
                        ui_dpi = _wtoi(dpi_edit_buf.c_str());
                    }
                    request_dpi(ui_dpi);
                } else if (h == HIT_CHK_AUTOSTART) {
                    toggle_autostart();
                } else if (h == HIT_CHK_MINTRAY) {
                    min_to_tray = !min_to_tray;
                    reg_write_dword(L"MinToTray", min_to_tray ? 1 : 0);
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (h == HIT_BTN_DIAG) {
                    if (!state.has_device) {
                        status_text = L"未检测到 VAXEE 设备";
                        status_tone = -1;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    } else {
                        WorkerTask t{};
                        t.kind = TASK_DIAG;
                        t.dev = state.device;
                        push_task(std::move(t));
                    }
                }
                return 0;
            }

            case WM_MOUSEWHEEL: {
                if (state.online && !busy && (hover_id == HIT_DPI_BOX || hover_id == HIT_SLIDER)) {
                    int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                    ui_dpi = std::max(100, std::min(26000, ui_dpi + (delta > 0 ? 50 : -50)));
                    editing_dpi = false;
                    dpi_edit_buf.clear();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                break;
            }

            case WM_CHAR: {
                if (!editing_dpi) break;
                wchar_t ch = (wchar_t)wParam;
                if (ch >= L'0' && ch <= L'9' && dpi_edit_buf.size() < 5) {
                    dpi_edit_buf.push_back(ch);
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (ch == L'\b' && !dpi_edit_buf.empty()) {
                    dpi_edit_buf.pop_back();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (ch == L'\r') {
                    if (!dpi_edit_buf.empty()) ui_dpi = _wtoi(dpi_edit_buf.c_str());
                    request_dpi(ui_dpi);
                } else if (ch == 27) { // ESC
                    editing_dpi = false;
                    dpi_edit_buf.clear();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }

            case WM_TIMER: {
                if (wParam == TIMER_POLL) {
                    trigger_refresh(true, true);
                } else if (wParam == TIMER_HOTPLUG) {
                    KillTimer(hwnd, TIMER_HOTPLUG);
                    trigger_refresh(false, false);
                } else if (wParam == TIMER_RETRY) {
                    KillTimer(hwnd, TIMER_RETRY);
                    trigger_refresh(true, false);
                } else if (wParam == TIMER_WAKE_REFRESH) {
                    KillTimer(hwnd, TIMER_WAKE_REFRESH);
                    trigger_refresh(false, false);
                } else if (wParam == TIMER_REARM_RAW) {
                    KillTimer(hwnd, TIMER_REARM_RAW);
                    if (state.has_device && !state.online) arm_raw_wake();
                } else if (wParam == TIMER_ANIM) {
                    step_anim();
                } else if (wParam == TIMER_TRIM) {
                    KillTimer(hwnd, TIMER_TRIM);
                    trim_memory();
                }
                return 0;
            }

            case WM_INPUT: {
                if (!raw_input_armed) return 0;
                RAWINPUTHEADER hdr{};
                UINT sz = sizeof(hdr);
                bool is_vaxee = false;
                if (GetRawInputData((HRAWINPUT)lParam, RID_HEADER, &hdr, &sz, sizeof(hdr)) == sizeof(hdr) &&
                    hdr.dwType == RIM_TYPEMOUSE && hdr.hDevice != nullptr) {
                    wchar_t dev_name[256] = {};
                    UINT nchars = 255;
                    if (GetRawInputDeviceInfoW(hdr.hDevice, RIDI_DEVICENAME, dev_name, &nchars) != (UINT)-1) {
                        for (wchar_t* p = dev_name; *p; ++p) {
                            if (*p >= L'A' && *p <= L'Z') *p = (wchar_t)(*p - L'A' + L'a');
                        }
                        if (wcsstr(dev_name, L"vid_3057") != nullptr) {
                            is_vaxee = true;
                        }
                    }
                }
                // Immediately disarm so we never receive high-Hz mouse message streams
                disarm_raw_wake();
                if (is_vaxee) {
                    raw_cooldown_until = GetTickCount() + 15000;
                    SetTimer(hwnd, TIMER_WAKE_REFRESH, 700, nullptr);
                } else {
                    raw_cooldown_until = GetTickCount() + 20000;
                    SetTimer(hwnd, TIMER_REARM_RAW, 20000, nullptr);
                }
                return 0;
            }

            case WM_POWERBROADCAST:
                if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                    SetTimer(hwnd, TIMER_HOTPLUG, 2000, nullptr);
                }
                return TRUE;

            case WM_SETTINGCHANGE:
                update_tray(false);
                return 0;

            case WM_DEVICECHANGE:
                if (wParam == DBT_DEVNODES_CHANGED_VAL) {
                    SetTimer(hwnd, TIMER_HOTPLUG, 1500, nullptr);
                }
                return 0;

            case WM_APP_TRAY:
                if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
                    if (IsWindowVisible(hwnd) && !IsIconic(hwnd)) hide_to_tray();
                    else show_window();
                } else if (lParam == WM_RBUTTONUP) {
                    show_tray_menu();
                }
                return 0;

            case WM_APP_WAKE:
                show_window();
                return 0;

            case WM_APP_STATE: {
                auto* st = (vaxee::MouseState*)lParam;
                bool is_bg = (wParam & 1) != 0;
                bool is_quick = (wParam & 2) != 0;
                busy = false;

                // Grace retry: do not immediately flip tray icon to "--" on a single transient RF miss
                if (st->has_device && !st->online && state.online && consec_fail == 0 && is_bg) {
                    delete st;
                    consec_fail = 1;
                    SetTimer(hwnd, TIMER_RETRY, 4000, nullptr);
                    SetTimer(hwnd, TIMER_TRIM, 1200, nullptr);
                    return 0;
                }

                state = *st;
                delete st;

                bool visible = IsWindowVisible(hwnd) && !IsIconic(hwnd);
                if (state.online) {
                    consec_fail = 0;
                    KillTimer(hwnd, TIMER_RETRY);
                    KillTimer(hwnd, TIMER_WAKE_REFRESH);
                    KillTimer(hwnd, TIMER_REARM_RAW);
                    disarm_raw_wake();
                    if (!is_quick) last_full_sync_tick = GetTickCount();

                    int r_idx = vaxee::rate_to_index(state.polling_hz) - 1;
                    if (r_idx >= 0 && r_idx < 5) {
                        seg_target_x = L.seg_item[r_idx].X;
                    } else {
                        seg_target_x = seg_anim_x = -1.0f;
                    }
                    comp_target = state.competitive_mode ? 1.0f : 0.0f;
                    msync_target = state.motion_sync ? 1.0f : 0.0f;
                    if (state.current_dpi > 0 && !editing_dpi && !dragging_slider) {
                        ui_dpi = state.current_dpi;
                    }
                    SYSTEMTIME lt{};
                    GetLocalTime(&lt);
                    wchar_t sb[128];
                    swprintf_s(sb, L"已同步 %02d:%02d:%02d · %d Hz · %d DPI · 电量 %d%%",
                               lt.wHour, lt.wMinute, lt.wSecond,
                               state.polling_hz, state.current_dpi, state.battery_percent);
                    status_text = sb;
                    status_tone = 0;
                    if (visible) {
                        start_anim();
                    } else {
                        seg_anim_x = seg_target_x;
                        comp_anim = comp_target;
                        msync_anim = msync_target;
                    }
                } else if (!state.has_device) {
                    consec_fail = 0;
                    KillTimer(hwnd, TIMER_RETRY);
                    KillTimer(hwnd, TIMER_WAKE_REFRESH);
                    KillTimer(hwnd, TIMER_REARM_RAW);
                    disarm_raw_wake();
                    seg_target_x = seg_anim_x = -1.0f;
                    status_text = L"未检测到 VAXEE 设备（VID 0x3057）";
                    status_tone = -1;
                } else {
                    consec_fail++;
                    KillTimer(hwnd, TIMER_RETRY);
                    seg_target_x = seg_anim_x = -1.0f;
                    status_text = state.error.empty() ? L"鼠标未响应" : state.error;
                    status_tone = -1;
                    DWORD now = GetTickCount();
                    if ((int)(now - raw_cooldown_until) >= 0) {
                        arm_raw_wake();
                    } else {
                        DWORD wait = raw_cooldown_until - now;
                        if (wait < 1000) wait = 1000;
                        SetTimer(hwnd, TIMER_REARM_RAW, wait, nullptr);
                    }
                }
                update_tray(false);
                if (visible) InvalidateRect(hwnd, nullptr, FALSE);
                SetTimer(hwnd, TIMER_TRIM, 1200, nullptr);
                return 0;
            }

            case WM_APP_ACTION: {
                auto* res = (ActionResult*)lParam;
                status_text = (res->ok ? L"✓ " : L"✕ ") + res->msg;
                status_tone = res->ok ? 1 : -1;
                delete res;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            case WM_APP_DIAG: {
                auto* txt = (std::wstring*)lParam;
                MessageBoxW(hwnd, txt->c_str(), L"VAXEE 寄存器诊断（只读）", MB_OK | MB_ICONINFORMATION);
                delete txt;
                return 0;
            }

            case WM_CLOSE:
                if (!quitting && min_to_tray) {
                    hide_to_tray();
                    return 0;
                }
                quit_app();
                return 0;

            case WM_DESTROY:
                if (!quitting) PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

App* g_app = nullptr;

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_app && g_app->hwnd == hwnd) return g_app->handle_msg(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int) {
    set_app_user_model_id();

    // PerMonitorV2 DPI awareness
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        using FnDpi = BOOL(WINAPI*)(HANDLE);
        auto fn = (FnDpi)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (fn) fn((HANDLE)-4);
    }

    // Single-instance check
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(WND_CLASS, APP_TITLE);
        if (existing) PostMessageW(existing, WM_APP_WAKE, 0, 0);
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    GdiplusStartupInput gdi_in{};
    ULONG_PTR gdi_token = 0;
    GdiplusStartup(&gdi_token, &gdi_in, nullptr);

    App app;
    g_app = &app;
    app.hinst = hInstance;
    app.wm_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

    DWORD saved_dark = 0;
    if (reg_read_dword(L"DarkMode", 0, saved_dark)) {
        app.dark_mode = (saved_dark != 0);
    } else {
        app.dark_mode = !reg_is_light_taskbar();
    }
    DWORD saved_min = 1;
    reg_read_dword(L"MinToTray", 1, saved_min);
    app.min_to_tray = (saved_min != 0);
    app.autostart = is_autostart_enabled();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInstance;
    wc.lpszClassName = WND_CLASS;
    wc.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    // Compute initial centered position at monitor DPI
    HDC sc = GetDC(nullptr);
    app.dpi = (UINT)GetDeviceCaps(sc, LOGPIXELSX);
    ReleaseDC(nullptr, sc);
    int pw = (int)std::lround(LOGICAL_W * app.scale());
    int ph = (int)std::lround(LOGICAL_H * app.scale());
    int sx = (GetSystemMetrics(SM_CXSCREEN) - pw) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - ph) / 2;

    app.hwnd = CreateWindowExW(
        0, WND_CLASS, APP_TITLE,
        WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
        sx, sy, pw, ph, nullptr, nullptr, hInstance, nullptr);

    if (!app.hwnd) {
        GdiplusShutdown(gdi_token);
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    // Update exact window DPI
    if (u32) {
        using FnWinDpi = UINT(WINAPI*)(HWND);
        auto fn = (FnWinDpi)GetProcAddress(u32, "GetDpiForWindow");
        if (fn) {
            UINT wd = fn(app.hwnd);
            if (wd >= 96) {
                app.dpi = wd;
                pw = (int)std::lround(LOGICAL_W * app.scale());
                ph = (int)std::lround(LOGICAL_H * app.scale());
                sx = (GetSystemMetrics(SM_CXSCREEN) - pw) / 2;
                sy = (GetSystemMetrics(SM_CYSCREEN) - ph) / 2;
                SetWindowPos(app.hwnd, nullptr, sx, sy, pw, ph, SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
    }

    apply_dwm_glass(app.hwnd, app.dark_mode);
    app.add_tray();
    app.start_worker();
    SetTimer(app.hwnd, TIMER_POLL, 120000, nullptr);
    app.trigger_refresh();

    bool start_min = (lpCmdLine && wcsstr(lpCmdLine, L"--minimized") != nullptr);
    if (!start_min) {
        ShowWindow(app.hwnd, SW_SHOW);
        UpdateWindow(app.hwnd);
    } else {
        trim_memory();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(gdi_token);
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
