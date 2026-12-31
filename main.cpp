// Silvester 67: Countdown bis 2027, dann riesige 67. Nur Win32, Direct2D, DirectWrite.
#define UNICODE
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef NEW_YEAR // zum Testen: -DNEW_YEAR="{2026,12,0,31,21,30,0,0}" (Jahr,Monat,0,Tag,Std,Min,Sek,ms)
#define NEW_YEAR {2027, 1, 0, 1, 0, 0, 0, 0}
#endif

using std::max;
using std::min;
using D2D1::ColorF;
using D2D1::Matrix3x2F;
using D2D1::Point2F;

const float PI = 3.14159265f, BEAT = .48f, ROLL_TIME = 1.3f, PREVIEW_TIME = 20;
const int LEADS[] = {10, 30, 60, 120, 300, 600, 900, 1800, 3600}; // wählbare Vorlaufzeiten in Sekunden
const UINT WM_TRAY = WM_APP, WM_OPEN = WM_APP + 1;
const UINT32 INK = 0x14110F, PAPER = 0xFFF4DC, RED = 0xFF4D2E, PINK = 0xFF5FA2;

enum State { COUNT, ROLL, PARTY } state = COUNT;
HWND hwnd;
int W = 1, H = 1;
bool fullscreen = false, preview = false, wasHidden = false;
LONGLONG target, newYear; // Ortszeit in ms
int lastSec = -1;
int lead = 2; // Index in LEADS: so lange vorher erscheint der Countdown
double phaseStart, lastFrame, nextBurst;
float swing = BEAT;
bool editing = false, badTime = false; // Eingabe der Test-Uhrzeit
char typed[7] = "";                    // HHMMSS
wchar_t testHint[64];
WINDOWPLACEMENT windowed = {sizeof windowed};
NOTIFYICONDATAW tray = {sizeof tray};

ID2D1Factory *d2d;
IDWriteFactory *dwrite;
ID2D1HwndRenderTarget *rt;
ID2D1SolidColorBrush *brush;
ID2D1Bitmap *sprites[6]; // 6 und 7 in drei Farben
ID2D1PathGeometry *glyphs[11]; // 0-9 und ':', Schriftgröße 1000
D2D1_POINT_2F centers[11];

double seconds() {
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / freq.QuadPart;
}

LONGLONG toMs(const SYSTEMTIME &st) {
    FILETIME ft;
    SystemTimeToFileTime(&st, &ft);
    return (((LONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000;
}

LONGLONG localNow() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return toMs(st);
}

float rnd() { return rand() / (float)RAND_MAX; }

// ---------- Ton: beim Start berechnete WAVs im Speicher ----------
const int RATE = 44100;
struct Wav { BYTE *data; int samples; } tickWav, rollWav, loopWav;

Wav makeWav(float dur) {
    int n = (int)(dur * RATE);
    DWORD bytes = n * 2, v;
    BYTE *b = (BYTE *)calloc(1, 44 + bytes);
    if (!b) return {nullptr, 0};
    memcpy(b, "RIFF", 4); v = 36 + bytes; memcpy(b + 4, &v, 4);
    memcpy(b + 8, "WAVEfmt ", 8); v = 16; memcpy(b + 16, &v, 4);
    WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0};
    memcpy(b + 20, &f, 16);
    memcpy(b + 36, "data", 4); memcpy(b + 40, &bytes, 4);
    return {b, n};
}

void tone(Wav w, float at, float dur, float f0, float f1, bool square, float vol) {
    if (!w.data) return;
    short *out = (short *)(w.data + 44);
    float phase = 0;
    int first = (int)(at * RATE), n = (int)(dur * RATE);
    for (int i = 0; i < n && first + i < w.samples; i++) {
        float t = (float)i / n;
        phase += f0 * powf(f1 / f0, t) / RATE;
        float s = sinf(phase * 2 * PI);
        if (square) s = s > 0 ? 1 : -1;
        float mixed = out[first + i] + s * vol * powf(.001f, t) * 32767;
        out[first + i] = (short)fmaxf(-32767, fminf(32767, mixed));
    }
}

void makeSounds() {
    tickWav = makeWav(.15f);
    tone(tickWav, 0, .15f, 440, 440, true, .2f);
    rollWav = makeWav(ROLL_TIME);
    tone(rollWav, 0, ROLL_TIME, 200, 1600, true, .2f);
    loopWav = makeWav(BEAT * 4);
    const float melody[] = {392, 523, 392, 659};
    for (int i = 0; i < 4; i++) {
        tone(loopWav, i * BEAT, .3f, 150, 40, false, .75f);
        tone(loopWav, i * BEAT, .25f, melody[i], melody[i], true, .15f);
    }
}

void play(Wav w, DWORD flags = 0) {
    if (w.data) PlaySoundW((LPCWSTR)w.data, nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT | flags);
}

// ---------- Feuerwerk ----------
struct Particle { float x, y, vx, vy, rot, spin, size, life; int sprite; } parts[1024];
int nextPart = 0;

void burst() {
    float x = rnd() * W, y = rnd() * H * .65f, unit = (float)min(W, H);
    for (int i = 0; i < 67; i++) {
        float a = rnd() * 2 * PI, v = unit * (.2f + rnd() * .9f);
        parts[nextPart++ % 1024] = {x, y, cosf(a) * v, sinf(a) * v, rnd() * 360, rnd() * 570 - 285,
                                    unit * (.03f + rnd() * .05f), 2.2f, i % 6};
    }
}

// ---------- Zeichnen ----------
template <class T> void release(T *&p) { if (p) p->Release(); p = nullptr; }

bool loadGlyphs() {
    IDWriteFontCollection *fonts;
    if (FAILED(dwrite->GetSystemFontCollection(&fonts))) return false;
    UINT32 index = 0;
    BOOL found = FALSE;
    fonts->FindFamilyName(L"Impact", &index, &found);
    if (!found) fonts->FindFamilyName(L"Arial", &index, &found);
    IDWriteFontFamily *family;
    IDWriteFont *font;
    IDWriteFontFace *face;
    if (!found || FAILED(fonts->GetFontFamily(index, &family)) ||
        FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)) ||
        FAILED(font->CreateFontFace(&face))) return false;
    for (UINT32 i = 0; i < 11; i++) {
        UINT32 code = '0' + i; // ':' folgt in ASCII direkt auf '9'
        UINT16 id;
        ID2D1GeometrySink *sink;
        D2D1_RECT_F r;
        if (FAILED(face->GetGlyphIndices(&code, 1, &id)) || FAILED(d2d->CreatePathGeometry(&glyphs[i])) ||
            FAILED(glyphs[i]->Open(&sink))) return false;
        face->GetGlyphRunOutline(1000, &id, nullptr, nullptr, 1, FALSE, FALSE, sink);
        sink->Close();
        sink->Release();
        glyphs[i]->GetBounds(nullptr, &r);
        centers[i] = Point2F((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    }
    return true; // Schriftobjekte leben bis zum Prozessende
}

Matrix3x2F place(int g, float size, float x, float y, float rot = 0) {
    return Matrix3x2F::Translation(-centers[g].x, -centers[g].y) *
           Matrix3x2F::Scale(size / 1000, size / 1000) *
           Matrix3x2F::Rotation(rot) * Matrix3x2F::Translation(x, y);
}

void glyph(ID2D1RenderTarget *t, int g, float size, float x, float y, UINT32 color) {
    brush->SetColor(ColorF(color));
    t->SetTransform(place(g, size, x, y));
    t->FillGeometry(glyphs[g], brush);
    t->SetTransform(Matrix3x2F::Identity());
}

void number(const char *s, float size, float cx, float cy, UINT32 color) {
    float x = cx - (strlen(s) - 1) * size * .29f;
    for (; *s; s++, x += size * .58f) glyph(rt, *s - '0', size, x, cy, color);
}

void text(const wchar_t *s, const wchar_t *font, float size, float cy, UINT32 color) {
    IDWriteTextFormat *f;
    if (FAILED(dwrite->CreateTextFormat(font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, size, L"de", &f))) return;
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    brush->SetColor(ColorF(color));
    rt->DrawText(s, wcslen(s), f, D2D1::RectF(0, cy - size, (float)W, cy + size), brush);
    f->Release();
}

void dropTarget() {
    for (auto &s : sprites) release(s);
    release(brush);
    release(rt);
}

bool ensureTarget() {
    if (rt) return true;
    // 96 DPI: Koordinaten sind immer echte Pixel
    if (FAILED(d2d->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), 96, 96),
            D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(W, H)), &rt)) ||
        FAILED(rt->CreateSolidColorBrush(ColorF(PAPER), &brush))) { dropTarget(); return false; }
    const UINT32 colors[] = {PAPER, INK, PINK};
    for (int i = 0; i < 6; i++) {
        ID2D1BitmapRenderTarget *b;
        if (FAILED(rt->CreateCompatibleRenderTarget(D2D1::SizeF(160, 160), &b))) { dropTarget(); return false; }
        b->BeginDraw();
        b->Clear(ColorF(0, 0));
        glyph(b, 6 + i % 2, 190, 80, 80, colors[i % 3]);
        HRESULT hr = b->EndDraw();
        if (SUCCEEDED(hr)) hr = b->GetBitmap(&sprites[i]);
        b->Release();
        if (FAILED(hr)) { dropTarget(); return false; }
    }
    return true;
}

const wchar_t *leadText() {
    static wchar_t s[16];
    int sec = LEADS[lead];
    swprintf(s, 16, sec < 60 ? L"%d Sek." : L"%d Min.", sec < 60 ? sec : sec / 60);
    return s;
}

void drawCount() {
    rt->Clear(ColorF(INK));
    char s[32];
    if (state == COUNT && lastSec <= 10) {
        sprintf(s, "%d", lastSec);
        number(s, min(W * .85f, H * 1.05f), W * .5f, H * .5f, RED);
        return;
    }
    float size = min(W * .4f, H * .66f), step = size * .56f, cy = H * (state == ROLL ? .5f : .38f);
    float x = W * .5f - step * 1.5f;
    glyph(rt, 2, size, x, cy, PAPER);
    glyph(rt, 0, size, x + step, cy, PAPER);
    glyph(rt, 2, size, x + step * 2, cy, PAPER);
    x += step * 3;
    if (state == ROLL) {
        float t = min(1.f, (float)(seconds() - phaseStart) / .9f), u = t - 1;
        float e = 1 + 2.7f * u * u * u + 1.7f * u * u; // schwingt leicht über
        rt->PushAxisAlignedClip(D2D1::RectF(x - step, cy - size * .5f, x + step, cy + size * .5f), D2D1_ANTIALIAS_MODE_ALIASED);
        glyph(rt, 6, size, x, cy - size * e, RED);
        glyph(rt, 7, size, x, cy + size * (1 - e), RED);
        rt->PopAxisAlignedClip();
        return;
    }
    glyph(rt, 6, size, x, cy, RED);
    if (editing) {
        float em = min(W * .13f, H * .19f), sx = W * .5f - 3.5f * .58f * em;
        for (int i = 0, slot = 0; i < 8; i++) {
            bool colon = i % 3 == 2;
            bool filled = !colon && slot < (int)strlen(typed);
            glyph(rt, colon ? 10 : filled ? typed[slot] - '0' : 0, em, sx + i * .58f * em, H * .76f, filled ? RED : 0x5A524A);
            slot += !colon;
        }
        text(badTime ? L"Ungültig oder heute schon vorbei. Andere Uhrzeit eintippen."
                     : L"Test-Uhrzeit eintippen (HHMM oder HHMMSS)     Enter: Start     Esc: Abbrechen",
             L"Segoe UI", max(13.f, H * .026f), H * .93f, badTime ? RED : PAPER);
        return;
    }
    sprintf(s, "%02d:%02d:%02d", lastSec / 3600, lastSec / 60 % 60, lastSec % 60);
    number(s, min(W * .13f, H * .19f), W * .5f, H * .76f, PAPER);
    if (fullscreen) return;
    wchar_t hint[128];
    swprintf(hint, 128, L"\u2191\u2193: Erscheint %ls vorher     Leertaste: Vorschau     T: Test-Uhrzeit     Esc: Hintergrund", leadText());
    text(preview ? testHint : hint, L"Segoe UI", max(13.f, H * .026f), H * .93f, PAPER);
}

void drawParty(float dt) {
    float t = (float)(seconds() - phaseStart);
    const ColorF bg[] = {ColorF(RED), ColorF(0xFFC21A), ColorF(0x19B88A), ColorF(0x4C8DFF)};
    float p = t / (BEAT * 4), k = p - floorf(p);
    ColorF a = bg[(int)p % 4], b = bg[((int)p + 1) % 4];
    rt->Clear(ColorF(a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k));

    float size = min(W * .74f, H * .82f), s = cosf(PI * t / swing);
    float u = min(1.f, t / .45f) - 1, slam = 1 + 2.7f * u * u * u + 1.7f * u * u; // 0 bis 1
    Matrix3x2F enter = Matrix3x2F::Scale(6 - 5 * slam, 6 - 5 * slam, Point2F(W * .5f, H * .44f)) *
                       Matrix3x2F::Rotation(-25 * (1 - slam), Point2F(W * .5f, H * .44f));
    for (int i = 0; i < 2; i++) {
        float dir = i ? -s : s, em = size * (.99f + .06f * dir);
        float x = W * .5f + (i ? .3f : -.3f) * size, y = H * .44f - .08f * dir * size;
        brush->SetColor(ColorF(INK));
        for (int d = 14; d >= 0; d--) {
            float off = size * .06f * d / 14;
            rt->SetTransform(place(6 + i, em, x + off, y + off, -7 * dir) * enter);
            rt->FillGeometry(glyphs[6 + i], brush);
            if (d % 14 == 0) rt->DrawGeometry(glyphs[6 + i], brush, 20);
        }
        brush->SetColor(ColorF(PAPER));
        rt->FillGeometry(glyphs[6 + i], brush);
    }
    rt->SetTransform(Matrix3x2F::Identity());
    text(L"FROHES NEUES 2027", L"Impact", min(W * .07f, H * .09f), H * .93f, INK);

    for (auto &q : parts) {
        if (q.life <= 0) continue;
        q.life -= dt;
        q.vy += H * .7f * dt;
        q.x += q.vx * dt;
        q.y += q.vy * dt;
        q.rot += q.spin * dt;
        rt->SetTransform(Matrix3x2F::Rotation(q.rot) * Matrix3x2F::Translation(q.x, q.y));
        float h = q.size * .42f;
        rt->DrawBitmap(sprites[q.sprite], D2D1::RectF(-h, -h, h, h), max(0.f, min(1.f, q.life)));
    }
    rt->SetTransform(Matrix3x2F::Identity());
}

void render() {
    if (!ensureTarget()) { Sleep(50); return; }
    double now = seconds();
    float dt = min(.05f, (float)(now - lastFrame));
    lastFrame = now;
    rt->BeginDraw();
    if (state == PARTY) drawParty(dt); else drawCount();
    if (rt->EndDraw() == D2DERR_RECREATE_TARGET) dropTarget();
    else if (rt->CheckWindowState() & D2D1_WINDOW_STATE_OCCLUDED) Sleep(50); // sonst ohne VSync volle CPU-Last
}

// ---------- Ablauf ----------
void setFullscreen(bool on) {
    if (on == fullscreen) return;
    fullscreen = on;
    if (on) {
        wasHidden = !IsWindowVisible(hwnd);
        GetWindowPlacement(hwnd, &windowed);
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        MONITORINFO mi = {sizeof mi};
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        RECT r = mi.rcMonitor;
        SetWindowLongPtrW(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
    } else {
        if (wasHidden) {
            ShowWindow(hwnd, SW_HIDE);
            windowed.showCmd = SW_HIDE;
        }
        SetWindowLongPtrW(hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | (wasHidden ? 0 : WS_VISIBLE));
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
        SetWindowPlacement(hwnd, &windowed);
    }
}

void tick() {
    if (state != COUNT) return;
    LONGLONG left = target - localNow();
    int sec = left <= 0 ? 0 : (int)((left + 999) / 1000);
    if (sec == lastSec) return;
    lastSec = sec;
    if (sec <= LEADS[lead]) { editing = false; setFullscreen(true); }
    else setFullscreen(false);
    if (sec == 0) {
        state = ROLL;
        phaseStart = seconds();
        play(rollWav);
    } else {
        if (sec <= 10) play(tickWav);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void endPreview() {
    PlaySoundW(nullptr, nullptr, 0);
    memset(parts, 0, sizeof parts);
    preview = false;
    state = COUNT;
    target = newYear;
    lastSec = -1;
    setFullscreen(false);
    tick();
}

void changeLead(int step) {
    int next = lead + step;
    if (next < 0 || next >= (int)ARRAYSIZE(LEADS)) return;
    if (step > 0 && LEADS[next] >= lastSec) return; // würde sofort ins Vollbild springen
    lead = next;
    DWORD sec = LEADS[lead];
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Silvester67", L"Vorlauf", REG_DWORD, &sec, sizeof sec);
    wasHidden = false; // falls das Vollbild dadurch endet: Fenster zeigen
    lastSec = -1;
    tick();
}

void loadLead() {
    DWORD sec, size = sizeof sec;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Silvester67", L"Vorlauf", RRF_RT_REG_DWORD, nullptr, &sec, &size)) return;
    for (int i = 0; i < (int)ARRAYSIZE(LEADS); i++) if (LEADS[i] == (int)sec) lead = i;
}

// Übernimmt die getippte Uhrzeit, wenn sie heute noch kommt
bool startTest() {
    int n = strlen(typed), v[3] = {};
    if (n != 4 && n != 6) return false;
    for (int i = 0; i < n; i++) v[i / 2] = v[i / 2] * 10 + typed[i] - '0';
    if (v[0] > 23 || v[1] > 59 || v[2] > 59) return false;
    SYSTEMTIME st;
    GetLocalTime(&st);
    st.wHour = v[0]; st.wMinute = v[1]; st.wSecond = v[2]; st.wMilliseconds = 0;
    if (toMs(st) <= localNow()) return false;
    target = toMs(st);
    preview = true;
    swprintf(testHint, 64, L"Test: löst um %02d:%02d:%02d aus     T: Ändern     Esc: Abbrechen", v[0], v[1], v[2]);
    lastSec = -1;
    return true;
}

void animate() {
    double now = seconds();
    if (state == ROLL && now - phaseStart >= ROLL_TIME) {
        state = PARTY;
        phaseStart = nextBurst = now;
        play(loopWav, SND_LOOP);
        for (int i = 0; i < 4; i++) burst();
    }
    if (state == PARTY) {
        if (now >= nextBurst) { burst(); nextBurst = now + BEAT * 2; }
        if (preview && now - phaseStart >= PREVIEW_TIME) { endPreview(); return; }
    }
    render();
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_TIMER: tick(); return 0;
    case WM_PAINT: ValidateRect(h, nullptr); render(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) return 0;
        W = max(1, (int)LOWORD(l));
        H = max(1, (int)HIWORD(l));
        if (rt && FAILED(rt->Resize(D2D1::SizeU(W, H)))) dropTarget();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_SETCURSOR:
        if (fullscreen) { SetCursor(nullptr); return TRUE; }
        break;
    case WM_CHAR:
        if (editing && w >= '0' && w <= '9' && strlen(typed) < 6) {
            typed[strlen(typed)] = (char)w; // Rest ist immer 0
            badTime = false;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        if (editing) {
            if (w == VK_ESCAPE) editing = false;
            if (w == VK_BACK && *typed) { typed[strlen(typed) - 1] = 0; badTime = false; }
            if (w == VK_RETURN) {
                editing = !startTest();
                badTime = editing;
                if (editing) memset(typed, 0, sizeof typed);
                else tick();
            }
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        if (w == 'T' && state == COUNT && lastSec > LEADS[lead]) {
            memset(typed, 0, sizeof typed);
            badTime = false;
            editing = true;
            InvalidateRect(h, nullptr, FALSE);
        }
        if (w == VK_ESCAPE) {
            if (preview) endPreview();
            else if (fullscreen) DestroyWindow(h);
            else ShowWindow(h, SW_HIDE);
        }
        if (state == COUNT && !(preview && fullscreen) && (w == VK_UP || w == VK_DOWN)) changeLead(w == VK_UP ? 1 : -1);
        if (w == VK_SPACE && state == COUNT && !preview && lastSec > LEADS[lead]) {
            preview = true;
            target = localNow() + 5000;
            tick();
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_MINIMIZE) { ShowWindow(h, SW_HIDE); return 0; }
        break;
    case WM_CLOSE:
        if (fullscreen) SendMessageW(h, WM_KEYDOWN, VK_ESCAPE, 0);
        else ShowWindow(h, SW_HIDE); // läuft im Hintergrund weiter
        return 0;
    case WM_OPEN:
        ShowWindow(h, SW_SHOW);
        SetForegroundWindow(h);
        return 0;
    case WM_TRAY:
        if (l == WM_LBUTTONUP) PostMessageW(h, WM_OPEN, 0, 0);
        if (l == WM_RBUTTONUP) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 1, L"Öffnen");
            AppendMenuW(menu, MF_STRING, 2, L"Beenden");
            POINT p;
            GetCursorPos(&p);
            SetForegroundWindow(h); // sonst schließt das Menü nicht beim Klick daneben
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, h, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) PostMessageW(h, WM_OPEN, 0, 0);
            if (cmd == 2) DestroyWindow(h);
        }
        return 0;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &tray);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
    CreateMutexW(nullptr, FALSE, L"Silvester67"); // bleibt bis Prozessende bestehen
    if (GetLastError() == ERROR_ALREADY_EXISTS) { // läuft schon: vorhandenes Fenster öffnen
        AllowSetForegroundWindow(ASFW_ANY);
        PostMessageW(FindWindowW(L"Silvester67", nullptr), WM_OPEN, 0, 0);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    srand(GetTickCount());
    newYear = target = toMs(SYSTEMTIME NEW_YEAR);
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    if (!animations) swing = 1.6f; // Windows-Einstellung "weniger Bewegung"

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown **)&dwrite)) ||
        !loadGlyphs()) {
        MessageBoxW(nullptr, L"Direct2D oder die Schriftart konnte nicht geladen werden.", L"Silvester 67", MB_ICONERROR);
        return 1;
    }
    makeSounds();
    loadLead();

    WNDCLASSW wc = {};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"Silvester67";
    RegisterClassW(&wc);
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    hwnd = CreateWindowW(wc.lpszClassName, L"Silvester 67", WS_OVERLAPPEDWINDOW, sw / 4, sh / 4, sw / 2, sh / 2,
                         nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED); // PC und Bildschirm wach halten
    tray.hWnd = hwnd;
    tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_INFO;
    tray.uCallbackMessage = WM_TRAY;
    tray.hIcon = wc.hIcon;
    wcscpy(tray.szTip, L"Silvester 67");
    wcscpy(tray.szInfoTitle, L"Silvester 67 läuft im Hintergrund");
    swprintf(tray.szInfo, ARRAYSIZE(tray.szInfo), L"Erscheint %ls vor Mitternacht. Klick auf das Symbol öffnet das Fenster.", leadText());
    Shell_NotifyIconW(NIM_ADD, &tray);
    tick();
    SetTimer(hwnd, 1, 50, nullptr);

    MSG m;
    for (;;) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return 0;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (state == COUNT) WaitMessage(); else animate();
    }
}
