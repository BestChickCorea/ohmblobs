/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs in a DAW: its window. The pet's screen (as the firmware draws it), the FM-1's buttons with their lights, its
 * seven knobs (drag up or down, or scroll) and its 27 keys (click, or the computer's keys). SEL sticks: click it,
 * then the next button or knob gets SEL with it (Shift holds it too), as two fingers would on the FM-1. */
#include "DistrhoUI.hpp"
#include "obcore.h"
#include <cmath>
#include <cstring>

START_NAMESPACE_DISTRHO

bool ohmblobsOwnsPet(void* plugin);

static const float W0 = DISTRHO_UI_DEFAULT_WIDTH, H0 = DISTRHO_UI_DEFAULT_HEIGHT;
static const char* const BUTTON[OB_BUTTONS] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"};
static const int GRID[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, -1, -1};   /* the buttons, 4 to a row */
static const char* const KNOB[OB_KNOBS] = {"SELECT", "ALGORITHM", "PRESETS", "K1", "K2", "K3", "K4"};
enum { B_SEL = 1, B_PLAY = 10, B_OCTDN = 12, B_OCTUP = 13 };
static const bool BLACK[12] = {false, true, false, true, false, true, false, false, true, false, true, false};   /* from F */

/* the computer's keys: a row of white keys from F3, the row above for the black ones */
static int keyFor(uint key)
{
    switch (key) {
    case 'a': return 0;  case 'w': return 1;  case 's': return 2;  case 'e': return 3;  case 'd': return 4;
    case 'r': return 5;  case 'f': return 6;  case 'g': return 7;  case 'y': return 8;  case 'h': return 9;
    case 'u': return 10; case 'j': return 11; case 'k': return 12; case 'o': return 13; case 'l': return 14;
    case 'p': return 15; case ';': return 16; case '\'': return 18;
    default: return -1;
    }
}

class OhmblobsUI : public UI
{
public:
    OhmblobsUI() : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        loadSharedResources();
        fOwns = ohmblobsOwnsPet(getPluginInstancePointer());
        const double s = getScaleFactor();
        if (s != 1.0) setSize(W0 * s, H0 * s);
        setGeometryConstraints(W0 * 0.6 * s, H0 * 0.6 * s, true);
        std::memset(fRGBA, 0, sizeof fRGBA);
    }

protected:
    void parameterChanged(uint32_t, float) override {}

    /* ---- where things are, at the default size ---- */
    static Rectangle<float> screenRect() { return Rectangle<float>(28, 62, 360, 360); }
    static Rectangle<float> buttonRect(int slot) { return Rectangle<float>(420 + (slot % 4) * 86, 196 + (slot / 4) * 52, 78, 42); }
    static void knobAt(int k, float& x, float& y, float& r)
    {
        if (k < 3) { x = 470 + k * 120; y = 112; r = 30; }
        else { x = 73 + (k - 3) * 90; y = 470; r = 25; }
    }
    static Rectangle<float> keyboardRect() { return Rectangle<float>(24, 518, 732, 90); }
    static void keyRect(int k, float& x, float& y, float& w, float& h)   /* key k (0 = F3) */
    {
        const Rectangle<float> kb = keyboardRect();
        const float ww = kb.getWidth() / 16.0f;
        int whites = 0;
        for (int i = 0; i < k; ++i) if (!BLACK[i % 12]) ++whites;
        if (!BLACK[k % 12]) { x = kb.getX() + whites * ww; y = kb.getY(); w = ww; h = kb.getHeight(); }
        else { x = kb.getX() + whites * ww - ww * 0.32f; y = kb.getY(); w = ww * 0.64f; h = kb.getHeight() * 0.6f; }
    }
    float uiScale() const { return getWidth() / W0; }

    void onNanoDisplay() override
    {
        const float s = uiScale();
        save();
        scale(s, s);
        /* the body: a soft plum device on lilac */
        beginPath(); rect(0, 0, W0, H0); fillColor(244, 240, 251); fill();
        beginPath(); roundedRect(8, 8, W0 - 16, H0 - 16, 26); fillColor(42, 33, 69); fill();
        fontSize(24); fillColor(244, 240, 251); textAlign(ALIGN_LEFT | ALIGN_MIDDLE); text(30, 36, "Ohmblobs", nullptr);
        fontSize(13); fillColor(183, 155, 255); text(140, 37, "a musical pet, in your DAW", nullptr);
        textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fillColor(fSel ? Color(79, 227, 207) : Color(140, 130, 170));
        text(W0 - 30, 37, fSel ? "SEL held: now a button or a knob" : "click SEL, then a button: SEL + it", nullptr);
        /* the screen */
        const Rectangle<float> sc = screenRect();
        beginPath(); roundedRect(sc.getX() - 10, sc.getY() - 10, sc.getWidth() + 20, sc.getHeight() + 20, 16); fillColor(20, 15, 36); fill();
        if (fFresh) {
            fFresh = false;
            fImage = createImageFromRGBA(OB_W, OB_H, fRGBA, 1 << 5);   /* (NVG_IMAGE_NEAREST: crisp pixels; DPF's wrapper has no name for it) */
        }
        if (fImage.isValid()) {
            beginPath(); rect(sc.getX(), sc.getY(), sc.getWidth(), sc.getHeight());
            fillPaint(imagePattern(sc.getX(), sc.getY(), sc.getWidth(), sc.getHeight(), 0, fImage, 1.0f)); fill();
            const float dim = 1.0f - std::fmin(1.0f, ob_backlight() / 16.0f);
            if (dim > 0.01f) { beginPath(); rect(sc.getX(), sc.getY(), sc.getWidth(), sc.getHeight()); fillColor(0.f, 0.f, 0.f, dim * 0.85f); fill(); }
        }
        if (!fOwns) {
            beginPath(); rect(sc.getX(), sc.getY(), sc.getWidth(), sc.getHeight()); fillColor(42, 33, 69, 230); fill();
            fontSize(16); fillColor(244, 240, 251); textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            textBox(sc.getX() + 30, sc.getY() + 150, sc.getWidth() - 60, "Another Ohmblobs in this session has the pet: one blob per DAW, for now. This one stays quiet.", nullptr);
        }
        /* the knobs */
        for (int k = 0; k < OB_KNOBS; ++k) {
            float x, y, r;
            knobAt(k, x, y, r);
            beginPath(); circle(x, y, r); fillColor(64, 52, 102); fill();
            strokeColor(fDrag == 100 + k ? Color(79, 227, 207) : Color(110, 96, 150)); strokeWidth(2.5f); stroke();
            const float a = fTurn[k] * 0.35f - 1.5708f;
            beginPath(); moveTo(x + std::cos(a) * r * 0.3f, y + std::sin(a) * r * 0.3f); lineTo(x + std::cos(a) * r * 0.85f, y + std::sin(a) * r * 0.85f);
            strokeColor(244, 240, 251); strokeWidth(3.5f); lineCap(ROUND); stroke();
            fontSize(11); fillColor(183, 170, 220); textAlign(ALIGN_CENTER | ALIGN_TOP); text(x, y + r + 6, KNOB[k], nullptr);
        }
        /* the buttons, with their lights */
        uint32_t bl = 0, kl = 0, bd = 0, kd = 0;
        if (fOwns) ob_lights(&bl, &kl, &bd, &kd);
        for (int slot = 0; slot < 16; ++slot) {
            const int b = GRID[slot];
            if (b < 0) continue;
            const Rectangle<float> r = buttonRect(slot);
            const bool held = (fHeld >> b & 1u) || (b == B_SEL && fSel), lit = bl >> b & 1u, dimmed = bd >> b & 1u;
            beginPath(); roundedRect(r.getX(), r.getY() + (held ? 2 : 0), r.getWidth(), r.getHeight(), 12);
            fillColor(lit ? Color(183, 155, 255) : dimmed ? Color(96, 80, 140) : Color(70, 58, 108)); fill();
            if (held) { strokeColor(79, 227, 207); strokeWidth(3); stroke(); }
            fontSize(14); fillColor(lit ? Color(42, 33, 69) : Color(244, 240, 251)); textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            text(r.getX() + r.getWidth() / 2, r.getY() + r.getHeight() / 2 + (held ? 2 : 0), BUTTON[b], nullptr);
        }
        fontSize(12); fillColor(160, 150, 195); textAlign(ALIGN_LEFT | ALIGN_TOP);
        textBox(420, 412, 330, "Keys: A S D F G H J K L ; ' white, W E R Y U O P black. Z X: octave. Space: PLAY. Shift holds SEL. Your DAW's notes play its keys too.", nullptr);
        /* the keys: white, then black on top, lit where the pet lights them */
        for (int pass = 0; pass < 2; ++pass)
            for (int k = 0; k < OB_KEYS; ++k) {
                if (BLACK[k % 12] != (pass == 1)) continue;
                float x, y, w, h;
                keyRect(k, x, y, w, h);
                const bool down = (fKeys >> k & 1u), lit = kl >> k & 1u, dim = kd >> k & 1u;
                beginPath(); roundedRect(x + 1, y, w - 2, h, 5);
                if (pass == 0) fillColor(down ? Color(183, 155, 255) : lit ? Color(255, 200, 225) : dim ? Color(240, 232, 252) : Color(252, 250, 255));
                else fillColor(down ? Color(140, 110, 220) : lit ? Color(255, 134, 182) : dim ? Color(80, 66, 110) : Color(42, 33, 69));
                fill();
                if (lit) { beginPath(); circle(x + w / 2, y + h - 12, 4); fillColor(255, 134, 182); fill(); }
            }
        restore();
    }

    void uiIdle() override
    {
        if (!fOwns) return;
        static uint16_t px[OB_W * OB_H];
        const uint32_t seq = ob_screen(nullptr);
        uint32_t bl, kl, bd, kd;
        ob_lights(&bl, &kl, &bd, &kd);
        const uint32_t lights = bl * 31u ^ kl * 17u ^ bd * 7u ^ kd ^ ob_backlight();
        if (seq != fSeq) {
            fSeq = seq;
            ob_screen(px);
            for (int i = 0; i < OB_W * OB_H; ++i) {       /* RGB565 to RGBA */
                const uint16_t c = (uint16_t)(px[i] >> 8 | px[i] << 8);   /* (the panel's byte order) */
                fRGBA[i * 4 + 0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
                fRGBA[i * 4 + 1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
                fRGBA[i * 4 + 2] = (uint8_t)((c & 31) * 255 / 31);
                fRGBA[i * 4 + 3] = 255;
            }
            fFresh = true;                                  /* (the image is made where GL is ready: onNanoDisplay) */
            repaint();
        } else if (lights != fLights) { fLights = lights; repaint(); }
    }

    /* ---- hands ---- */
    void pressButton(int b, bool down)
    {
        if (b == B_SEL) {                                   /* SEL sticks */
            if (down) { fSel = !fSel; ob_button(B_SEL, fSel); repaint(); }
            return;
        }
        fHeld = down ? fHeld | 1u << b : fHeld & ~(1u << b);
        ob_button(b, down);
        if (!down) letGoOfSel();
        repaint();
    }
    void letGoOfSel() { if (fSel && !fShift) { fSel = false; ob_button(B_SEL, 0); } }
    void playKey(int k, bool down, int vel = 100)
    {
        if (k < 0 || k >= OB_KEYS) return;
        fKeys = down ? fKeys | 1u << k : fKeys & ~(1u << k);
        ob_key(k, down ? vel : 0);
        repaint();
    }
    int keyAt(float x, float y, int& vel) const
    {
        for (int pass = 1; pass >= 0; --pass)               /* black keys first: they sit on top */
            for (int k = 0; k < OB_KEYS; ++k) {
                if (BLACK[k % 12] != (pass == 1)) continue;
                float kx, ky, kw, kh;
                keyRect(k, kx, ky, kw, kh);
                if (x >= kx && x < kx + kw && y >= ky && y < ky + kh) { vel = 50 + (int)(77 * (y - ky) / kh); return k; }
            }
        return -1;
    }
    int knobAtPoint(float x, float y) const
    {
        for (int k = 0; k < OB_KNOBS; ++k) { float kx, ky, r; knobAt(k, kx, ky, r); if ((x - kx) * (x - kx) + (y - ky) * (y - ky) <= r * r * 1.4f) return k; }
        return -1;
    }
    int buttonAtPoint(float x, float y) const
    {
        for (int slot = 0; slot < 16; ++slot) if (GRID[slot] >= 0 && buttonRect(slot).contains(x, y)) return GRID[slot];
        return -1;
    }
    void turn(int k, int clicks)
    {
        ob_enc(k, clicks);
        fTurn[k] += clicks;
        repaint();
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (!fOwns || ev.button != 1) return false;
        const float x = ev.pos.getX() / uiScale(), y = ev.pos.getY() / uiScale();
        if (ev.press) {
            int vel, k;
            if ((k = buttonAtPoint(x, y)) >= 0) { fDrag = 200 + k; pressButton(k, true); return true; }
            if ((k = knobAtPoint(x, y)) >= 0) { fDrag = 100 + k; fDragY = y; fDragAcc = 0; repaint(); return true; }
            if ((k = keyAt(x, y, vel)) >= 0) { fDrag = k; playKey(k, true, vel); return true; }
            return false;
        }
        if (fDrag >= 200) pressButton(fDrag - 200, false);
        else if (fDrag >= 100) { if (fTurned) letGoOfSel(); fTurned = false; repaint(); }
        else if (fDrag >= 0) playKey(fDrag, false);
        fDrag = -1;
        return true;
    }
    bool onMotion(const MotionEvent& ev) override
    {
        if (fDrag < 0) return false;
        const float x = ev.pos.getX() / uiScale(), y = ev.pos.getY() / uiScale();
        if (fDrag >= 100 && fDrag < 200) {                  /* a knob: 10 px a click, up is clockwise */
            fDragAcc += fDragY - y; fDragY = y;
            const int clicks = (int)(fDragAcc / 10.0f);
            if (clicks) { fDragAcc -= clicks * 10.0f; turn(fDrag - 100, clicks); fTurned = true; }
            return true;
        }
        if (fDrag < 100) {                                  /* a key: slide to the next */
            int vel, k = keyAt(x, y, vel);
            if (k >= 0 && k != fDrag) { playKey(fDrag, false); fDrag = k; playKey(k, true, vel); }
            return true;
        }
        return false;
    }
    bool onScroll(const ScrollEvent& ev) override
    {
        if (!fOwns) return false;
        const int k = knobAtPoint(ev.pos.getX() / uiScale(), ev.pos.getY() / uiScale());
        if (k < 0) return false;
        const int clicks = ev.delta.getY() > 0 ? 1 : ev.delta.getY() < 0 ? -1 : 0;
        if (clicks) { turn(k, clicks); letGoOfSel(); }
        return true;
    }
    bool onKeyboard(const KeyboardEvent& ev) override
    {
        if (!fOwns) return false;
        if (ev.key == kKeyShiftL || ev.key == kKeyShiftR) {
            fShift = ev.press;
            if (fShift != fSel) { fSel = fShift; ob_button(B_SEL, fSel); repaint(); }
            return true;
        }
        if (ev.mod & (kModifierControl | kModifierSuper)) return false;   /* (the DAW's shortcuts) */
        const uint key = ev.key >= 'A' && ev.key <= 'Z' ? ev.key + 32 : ev.key;
        if (key == ' ') { pressButton(B_PLAY, ev.press); return true; }
        if (key == 'z' || key == 'x') { pressButton(key == 'z' ? B_OCTDN : B_OCTUP, ev.press); return true; }
        const int k = keyFor(key);
        if (k < 0) return false;
        if (ev.press != (bool)(fKeys >> k & 1u)) playKey(k, ev.press);   /* (a key held repeats: once) */
        return true;
    }

private:
    bool fOwns = false, fSel = false, fShift = false, fTurned = false, fFresh = false;
    uint32_t fSeq = 0xFFFFFFFFu, fLights = 0, fHeld = 0, fKeys = 0;
    int fDrag = -1, fTurn[OB_KNOBS] = {};
    float fDragY = 0, fDragAcc = 0;
    uint8_t fRGBA[OB_W * OB_H * 4];
    NanoImage fImage;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OhmblobsUI)
};

UI* createUI() { return new OhmblobsUI(); }

END_NAMESPACE_DISTRHO
