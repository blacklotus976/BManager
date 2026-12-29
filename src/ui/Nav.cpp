// The navigation bar: pages, icons, page names.
#include "Ui.h"
static int g_page = PAGE_HOME;
int CurrentPage() { return g_page; }
void GoToPage(int page) { g_page = page; }
// a jump into Χρεώσεις from elsewhere (the home page): 1 = what clients owe us, to collect; 2 = what we owe our partners, to pay.
// Kept for a couple of frames (a tab chosen by code shows on the next frame); the list's filters are set to show just that.
static int g_ledgerJump = 0, g_ledgerJumpFrames = 0;
int LedgerJump() { return g_ledgerJump; }
void LedgerJumpFrame() { if (g_ledgerJumpFrames > 0 && --g_ledgerJumpFrames == 0) g_ledgerJump = 0; }
void JumpToLedger(int what) { g_page = PAGE_LEDGER; g_ledgerJump = what; g_ledgerJumpFrames = 3; }
enum NavIcon { IC_HOME, IC_PERSON, IC_BUILDING, IC_DOOR, IC_TAG, IC_PIE, IC_BOX, IC_COINS, IC_RECEIPT, IC_PERCENT,
               IC_SEARCH, IC_NOTE, IC_CHART, IC_GEAR, IC_PEOPLE, IC_CONTRACT, IC_CUBE, IC_BOLT, IC_STORY };

static void DrawNavIcon(ImDrawList* dl, ImVec2 c, float s, int icon, ImU32 col) {
    const float t = std::max(1.6f, s * 0.08f);          // stroke
    const float h = s * 0.5f;
    auto P = [&](float x, float y) { return ImVec2(c.x + x * h, c.y + y * h); };
    switch (icon) {
    case IC_HOME:
        dl->AddTriangle(P(-0.95f, -0.05f), P(0, -0.9f), P(0.95f, -0.05f), col, t);
        dl->AddRect(P(-0.7f, -0.05f), P(0.7f, 0.85f), col, 1.0f, 0, t);
        dl->AddRectFilled(P(-0.18f, 0.3f), P(0.18f, 0.85f), col);
        break;
    case IC_PERSON:
        dl->AddCircle(P(0, -0.45f), h * 0.38f, col, 20, t);
        dl->PathArcTo(P(0, 0.95f), h * 0.8f, 3.14159f * 1.05f, 3.14159f * 1.95f, 20); dl->PathStroke(col, 0, t);
        break;
    case IC_BUILDING:
        dl->AddRect(P(-0.6f, -0.9f), P(0.6f, 0.9f), col, 1.0f, 0, t);
        for (int r = 0; r < 3; r++) for (int k = 0; k < 2; k++) {
            float x = -0.32f + k * 0.42f, y = -0.6f + r * 0.42f;
            dl->AddRectFilled(P(x, y), P(x + 0.22f, y + 0.22f), col);
        }
        dl->AddRectFilled(P(-0.12f, 0.55f), P(0.12f, 0.9f), col);
        break;
    case IC_DOOR:
        dl->AddRect(P(-0.5f, -0.9f), P(0.5f, 0.9f), col, 1.0f, 0, t);
        dl->AddCircleFilled(P(0.25f, 0.05f), h * 0.1f, col);
        dl->AddLine(P(-0.85f, 0.9f), P(0.85f, 0.9f), col, t);
        break;
    case IC_TAG:
        dl->PathLineTo(P(-0.9f, -0.15f)); dl->PathLineTo(P(-0.15f, -0.9f)); dl->PathLineTo(P(0.85f, -0.9f));
        dl->PathLineTo(P(0.85f, 0.1f)); dl->PathLineTo(P(0.1f, 0.85f)); dl->PathStroke(col, ImDrawFlags_Closed, t);
        dl->AddCircle(P(0.45f, -0.5f), h * 0.13f, col, 12, t);
        break;
    case IC_PIE:
        dl->AddCircle(c, h * 0.85f, col, 28, t);
        dl->AddLine(c, P(0, -0.85f), col, t); dl->AddLine(c, P(0.74f, 0.42f), col, t); dl->AddLine(c, P(-0.74f, 0.42f), col, t);
        break;
    case IC_BOX:
        dl->AddRect(P(-0.8f, -0.35f), P(0.8f, 0.85f), col, 1.0f, 0, t);
        dl->AddQuad(P(-0.8f, -0.35f), P(-0.45f, -0.85f), P(0.45f, -0.85f), P(0.8f, -0.35f), col, t);
        dl->AddLine(P(-0.2f, -0.35f), P(-0.2f, 0.2f), col, t); dl->AddLine(P(0.2f, -0.35f), P(0.2f, 0.2f), col, t);
        break;
    case IC_COINS:
        dl->AddRect(P(-0.95f, -0.55f), P(0.95f, 0.55f), col, 2.0f, 0, t);
        dl->AddCircle(c, h * 0.3f, col, 18, t);
        dl->AddCircleFilled(P(-0.65f, 0), h * 0.08f, col); dl->AddCircleFilled(P(0.65f, 0), h * 0.08f, col);
        break;
    case IC_RECEIPT: {
        dl->PathLineTo(P(-0.65f, 0.9f)); dl->PathLineTo(P(-0.65f, -0.9f)); dl->PathLineTo(P(0.65f, -0.9f)); dl->PathLineTo(P(0.65f, 0.9f));
        dl->PathLineTo(P(0.43f, 0.7f)); dl->PathLineTo(P(0.22f, 0.9f)); dl->PathLineTo(P(0.0f, 0.7f)); dl->PathLineTo(P(-0.22f, 0.9f));
        dl->PathLineTo(P(-0.43f, 0.7f)); dl->PathStroke(col, ImDrawFlags_Closed, t);
        for (int i = 0; i < 3; i++) dl->AddLine(P(-0.38f, -0.55f + i * 0.38f), P(0.38f, -0.55f + i * 0.38f), col, t);
        break; }
    case IC_PERCENT:
        dl->AddLine(P(0.7f, -0.8f), P(-0.7f, 0.8f), col, t * 1.2f);
        dl->AddCircle(P(-0.5f, -0.5f), h * 0.25f, col, 16, t); dl->AddCircle(P(0.5f, 0.5f), h * 0.25f, col, 16, t);
        break;
    case IC_SEARCH:
        dl->AddCircle(P(-0.2f, -0.2f), h * 0.55f, col, 24, t * 1.1f);
        dl->AddLine(P(0.22f, 0.22f), P(0.85f, 0.85f), col, t * 1.6f);
        break;
    case IC_NOTE:
        dl->PathLineTo(P(-0.7f, -0.85f)); dl->PathLineTo(P(0.35f, -0.85f)); dl->PathLineTo(P(0.7f, -0.5f)); dl->PathLineTo(P(0.7f, 0.85f));
        dl->PathLineTo(P(-0.7f, 0.85f)); dl->PathStroke(col, ImDrawFlags_Closed, t);
        for (int i = 0; i < 3; i++) dl->AddLine(P(-0.4f, -0.3f + i * 0.35f), P(0.4f, -0.3f + i * 0.35f), col, t);
        break;
    case IC_CHART:
        dl->AddLine(P(-0.9f, 0.85f), P(0.9f, 0.85f), col, t);
        dl->AddRectFilled(P(-0.7f, 0.1f), P(-0.3f, 0.85f), col); dl->AddRectFilled(P(-0.2f, -0.6f), P(0.2f, 0.85f), col);
        dl->AddRectFilled(P(0.3f, -0.2f), P(0.7f, 0.85f), col);
        break;
    case IC_PEOPLE:
        dl->AddCircle(P(-0.35f, -0.45f), h * 0.3f, col, 18, t);
        dl->PathArcTo(P(-0.35f, 0.95f), h * 0.62f, 3.14159f * 1.05f, 3.14159f * 1.95f, 18); dl->PathStroke(col, 0, t);
        dl->AddCircle(P(0.5f, -0.25f), h * 0.24f, col, 16, t);
        dl->PathArcTo(P(0.5f, 0.95f), h * 0.5f, 3.14159f * 1.1f, 3.14159f * 1.9f, 16); dl->PathStroke(col, 0, t);
        break;
    case IC_GEAR: {
        for (int i = 0; i < 8; i++) {
            float a = i * 3.14159f / 4.0f;
            dl->AddLine(P(std::cos(a) * 0.55f, std::sin(a) * 0.55f), P(std::cos(a) * 0.92f, std::sin(a) * 0.92f), col, t * 2.0f);
        }
        dl->AddCircle(c, h * 0.6f, col, 24, t * 1.4f);
        dl->AddCircle(c, h * 0.22f, col, 16, t);
        break; }
    case IC_CUBE: {                                      // a cube in perspective
        const ImVec2 f0 = P(-0.75f, -0.35f), f1 = P(0.35f, -0.35f), f2 = P(0.35f, 0.8f), f3 = P(-0.75f, 0.8f);
        const ImVec2 b0 = P(-0.35f, -0.8f), b1 = P(0.75f, -0.8f), b2 = P(0.75f, 0.35f);
        dl->AddQuad(f0, f1, f2, f3, col, t);
        dl->AddLine(f0, b0, col, t); dl->AddLine(f1, b1, col, t); dl->AddLine(f2, b2, col, t);
        dl->AddLine(b0, b1, col, t); dl->AddLine(b1, b2, col, t);
        dl->AddCircleFilled(P(-0.2f, 0.22f), h * 0.12f, col);
        break; }
    case IC_BOLT: {                                      // a charge: a lightning bolt, in the same line style as the other icons
        const ImVec2 b[6] = { P(0.25f, -0.95f), P(-0.55f, 0.12f), P(-0.02f, 0.12f), P(-0.25f, 0.95f), P(0.58f, -0.15f), P(0.05f, -0.15f) };
        dl->AddPolyline(b, 6, col, ImDrawFlags_Closed, t);
        break; }
    case IC_STORY: {                                     // a clock with an arrow turning back: what happened, in order
        dl->AddCircle(c, h * 0.78f, col, 28, t);
        dl->AddLine(c, P(0, -0.5f), col, t); dl->AddLine(c, P(0.38f, 0.18f), col, t);
        dl->PathArcTo(c, h * 1.0f, 3.14159f * 0.80f, 3.14159f * 1.25f, 10); dl->PathStroke(col, 0, t);
        dl->AddTriangleFilled(P(-0.98f, -0.30f), P(-0.62f, -0.88f), P(-0.40f, -0.40f), col);
        break; }
    case IC_CONTRACT: {                                  // a signed page with a seal
        const float w = s * 0.34f, hh = s * 0.46f;
        dl->AddRect(ImVec2(c.x - w, c.y - hh), ImVec2(c.x + w, c.y + hh), col, 2.0f, 0, t);
        dl->AddLine(ImVec2(c.x - w * 0.55f, c.y - hh * 0.5f), ImVec2(c.x + w * 0.55f, c.y - hh * 0.5f), col, t);
        dl->AddLine(ImVec2(c.x - w * 0.55f, c.y - hh * 0.1f), ImVec2(c.x + w * 0.55f, c.y - hh * 0.1f), col, t);
        dl->AddCircleFilled(ImVec2(c.x + w * 0.3f, c.y + hh * 0.5f), s * 0.11f, col);
        break; }
    }
}

// each page: its icon, its full name (the button's id and its tooltip) and the short word written under the icon
struct NavItem { int page; int icon; const char* label; const char* caption; };
static const char* PageLabel(int page);
static const NavItem kNavItems[] = {
    { PAGE_HOME, IC_HOME, "Αρχική", "Αρχική" },                  { PAGE_CLIENTS, IC_PERSON, "Πελάτες", "Πελάτες" },
    { PAGE_JOINT, IC_PIE, "Διαχείριση", "Διαχείριση" },          { PAGE_SERVICES, IC_TAG, "Υπηρεσίες", "Υπηρεσίες" },
    /* (packages live in Συμβάσεις → «Πακέτα» now)  { PAGE_PACKAGES, IC_BOX, "Πακέτα Υπηρεσιών", "Πακέτα" }, */     { PAGE_CONTRACTS, IC_CONTRACT, "Συμβάσεις", "Συμβάσεις" },
    { PAGE_LEDGER, IC_RECEIPT, kReceipts ? "Χρεώσεις Πληρωμές Αποδείξεις" : "Χρεώσεις Πληρωμές", "Χρεώσεις" },
    { PAGE_SCORING, IC_CHART, "Αξιολόγηση", "Αξιολόγηση" },      { PAGE_PARTNERS, IC_PEOPLE, "Συνεργάτες", "Συνεργάτες" },
    /* (offers: out of the menu for now)  { PAGE_OFFERS, IC_PERCENT, "Προσφορές", "Προσφορές" }, */  { PAGE_SEARCH, IC_SEARCH, "Αναζήτηση", "Αναζήτηση" },
    /* (the notes are on the home page now)  { PAGE_NOTES, IC_NOTE, "Σημειώσεις", "Σημειώσεις" }, */  { PAGE_STORAGE, IC_BOX, "Αποθήκη", "Αποθήκη" },
    { PAGE_STORY, IC_STORY, "Ιστορικό ενεργειών", "Ιστορικό" },
};
// The size of the letters, for the whole app (1 = normal; kept in ui_prefs.ini). The «Αα» button of the bar sets it, and
// Ctrl + / Ctrl - / Ctrl 0 anywhere. Every text, list, button and the bar itself follow it.
static float g_textScale = 1.0f;
float TextScale() { return g_textScale; }
void PresetTextScale(float s) { g_textScale = s; }      // (read from ui_prefs.ini before the window exists)
static const float kTextScaleMin = 0.85f, kTextScaleMax = 1.5f;
// the letters and every padding / spacing grow together (as with the screen's own scaling), from the style as it was set up
void SetTextScale(float s) {
    static ImGuiStyle base; static bool haveBase = false;
    if (!haveBase) { base = ImGui::GetStyle(); haveBase = true; }
    g_textScale = std::clamp(std::round(s * 20.0f) / 20.0f, kTextScaleMin, kTextScaleMax);
    ImGuiStyle& st = ImGui::GetStyle();
    st = base; st.ScaleAllSizes(g_textScale); 
#if IMGUI_VERSION_NUM >= 19200
    st.FontScaleMain = g_textScale;
#else
    ImGui::GetIO().FontGlobalScale = g_textScale;   // ImGui 1.91: no style font scale
#endif
}
void TextScaleKeys() {
    const ImGuiIO& io = ImGui::GetIO();
    if (!io.KeyCtrl || io.WantTextInput) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Equal, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd, false)) SetTextScale(g_textScale + 0.1f);
    if (ImGui::IsKeyPressed(ImGuiKey_Minus, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false)) SetTextScale(g_textScale - 0.1f);
    if (ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false)) SetTextScale(1.0f);
}
// the bar's height follows the size of the letters
// The menu: icons with their names under them (full), or just the icons on a thinner bar (compact; the names in the tooltips).
// The «Μενού» button switches it; kept in ui_prefs.ini.
static bool g_navCompact = false;
bool NavCompact() { return g_navCompact; }
void SetNavCompact(bool on) { g_navCompact = on; }
// ---- winter decorations (on by default; Settings switches them off) ----
static bool g_winter = false;   // off until turned on in the settings (then remembered)
bool WinterDecor() { return g_winter; }
void SetWinterDecor(bool on) { g_winter = on; }
// A Santa hat worn on an icon: its fur brim sits across the top at c (s: the hat's width), tilted, the red body curving up and
// over to the right with a white pompom hanging off the tip. Drawn with a little shading so it reads as cloth, not a flat triangle.
static void DrawSantaHat(ImDrawList* dl, ImVec2 c, float s) {
    const float a = -0.32f, ca = std::cos(a), sa = std::sin(a);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * ca - y * sa, c.y + x * sa + y * ca); };
    const ImU32 red = IM_COL32(214, 34, 44, 255), redDark = IM_COL32(150, 16, 26, 255), redLight = IM_COL32(240, 80, 80, 255);
    const ImU32 fur = IM_COL32(250, 250, 252, 255), furShade = IM_COL32(205, 210, 222, 255);
    const float w = s, h = s * 0.95f;
    // the body: a curved cone (left edge bows out, the tip bends over to the right and droops)
    ImVec2 body[12]; int n = 0;
    body[n++] = P(-w * 0.46f, 0);
    body[n++] = P(-w * 0.44f, -h * 0.35f); body[n++] = P(-w * 0.30f, -h * 0.70f); body[n++] = P(-w * 0.05f, -h * 0.95f);
    body[n++] = P(w * 0.25f, -h * 1.02f); body[n++] = P(w * 0.50f, -h * 0.90f); body[n++] = P(w * 0.62f, -h * 0.62f);   // the tip, bent over
    body[n++] = P(w * 0.48f, -h * 0.66f); body[n++] = P(w * 0.30f, -h * 0.70f);
    body[n++] = P(w * 0.30f, -h * 0.40f); body[n++] = P(w * 0.46f, 0);
    dl->AddConcavePolyFilled(body, n, red);
    // shading: the fold under the bent tip and the right side; a highlight on the left
    const ImVec2 fold[4] = { P(w * 0.08f, -h * 0.78f), P(w * 0.30f, -h * 0.70f), P(w * 0.30f, -h * 0.40f), P(w * 0.16f, -h * 0.45f) };
    dl->AddConvexPolyFilled(fold, 4, redDark);
    dl->AddBezierQuadratic(P(-w * 0.34f, -h * 0.10f), P(-w * 0.32f, -h * 0.55f), P(-w * 0.08f, -h * 0.85f), redLight, std::max(1.5f, s * 0.07f));
    // the fur brim: a thick rounded band, a soft shadow under it
    const float bh = s * 0.24f;
    for (int i = 0; i <= 8; i++) { const float t = (float)i / 8.0f; const ImVec2 q = P(-w * 0.56f + w * 1.12f * t, -bh * 0.15f);
        dl->AddCircleFilled(ImVec2(q.x, q.y + 1.2f), bh * 0.62f, furShade); }
    for (int i = 0; i <= 8; i++) { const float t = (float)i / 8.0f; dl->AddCircleFilled(P(-w * 0.56f + w * 1.12f * t, -bh * 0.25f), bh * 0.58f, fur); }
    // the pompom, hanging off the tip
    const ImVec2 pp = P(w * 0.64f, -h * 0.52f);
    dl->AddCircleFilled(ImVec2(pp.x + 0.8f, pp.y + 1.0f), s * 0.17f, furShade);
    dl->AddCircleFilled(pp, s * 0.16f, fur);
    dl->AddCircleFilled(ImVec2(pp.x - s * 0.05f, pp.y - s * 0.05f), s * 0.05f, IM_COL32(255, 255, 255, 255));
}
// Snow under the lights: flakes drift down a little way from the bar, swaying, and fade out softly. Each flake is a pure
// function of the time (no state): it loops on its own period, so nothing builds up and nothing jumps.
static void DrawBarSnow(float x0, float x1, float y0) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const double t = ImGui::GetTime();
    const float fall = std::max(90.0f, ImGui::GetFontSize() * 7.0f);       // how far a flake falls before it is gone
    const int n = std::clamp((int)((x1 - x0) / 22.0f), 20, 140);
    for (int i = 0; i < n; i++) {
        const unsigned h = (unsigned)i * 2654435761u;
        const float r1 = (h & 0xFFFF) / 65535.0f, r2 = ((h >> 16) & 0xFFFF) / 65535.0f, r3 = ((h * 40503u) >> 16 & 0xFFFF) / 65535.0f;
        const float period = 5.0f + r2 * 5.0f;                           // seconds to fall all the way
        const float ph = (float)std::fmod(t / period + r3, 1.0);         // 0 at the lights, 1 gone
        const float x = x0 + r1 * (x1 - x0) + std::sin((float)t * (0.6f + r2) + i) * (6.0f + 8.0f * r3);
        const float y = y0 + ph * fall;
        float a = ph < 0.12f ? ph / 0.12f : 1.0f - (ph - 0.12f) / 0.88f;    // fade in under the bulbs, then out slowly
        a = a * a * (3 - 2 * a) * 0.85f;
        dl->AddCircleFilled(ImVec2(x, y), 1.2f + r2 * 1.8f, ImGui::GetColorU32(ImVec4(0.93f, 0.96f, 1.0f, a)));
    }
}

// A string of warm lights along the bottom of the bar: a dark green wire sagging between hooks, bulbs that breathe on and off
// smoothly, each at its own pace, with a soft warm glow (three layers) when lit.
static void DrawBarLights(ImDrawList* dl, ImVec2 mn, ImVec2 mx) {
    const float t = (float)ImGui::GetTime(), y0 = mx.y - 6.0f, gap = 36.0f, sag = 5.0f;
    static const ImU32 kCols[] = { IM_COL32(255, 196, 92, 255), IM_COL32(255, 92, 62, 255), IM_COL32(255, 228, 160, 255), IM_COL32(255, 150, 60, 255),
                                   IM_COL32(120, 210, 120, 255), IM_COL32(255, 120, 150, 255) };      // amber, warm red, warm white, orange, soft green, rose
    auto wireY = [&](float x) { const float k = std::fmod(x - mn.x, gap * 2) / (gap * 2); return y0 - sag + sag * 4.0f * k * (1.0f - k); };
    for (float x = mn.x; x < mx.x; x += 3.0f) dl->AddLine(ImVec2(x, wireY(x)), ImVec2(x + 3.0f, wireY(x + 3.0f)), IM_COL32(34, 70, 40, 255), 1.6f);
    int i = 0;
    for (float x = mn.x + gap * 0.5f; x < mx.x; x += gap, i++) {
        const float yw = wireY(x), ph = (float)(i * 37 % 100) * 0.0628f, sp = 0.55f + (float)(i * 13 % 7) * 0.08f;
        const float sn = 0.5f + 0.5f * std::sin(t * sp + ph), on = sn * sn * (3.0f - 2.0f * sn);       // smoothstep: lingers lit and dark, glides between
        const ImU32 c = kCols[i % 6];
        const int r = (c >> IM_COL32_R_SHIFT) & 255, g = (c >> IM_COL32_G_SHIFT) & 255, b = (c >> IM_COL32_B_SHIFT) & 255;
        const float k = 0.30f + 0.70f * on;
        const ImVec2 bc(x, yw + 5.0f);
        dl->AddCircleFilled(bc, 14.0f, IM_COL32(r, g, b, (int)(22 * on)));          // the glow: wide and faint, then closer and brighter
        dl->AddCircleFilled(bc, 9.0f, IM_COL32(r, g, b, (int)(45 * on)));
        dl->AddCircleFilled(bc, 6.0f, IM_COL32(r, g, b, (int)(80 * on)));
        dl->AddRectFilled(ImVec2(x - 2.0f, yw - 0.5f), ImVec2(x + 2.0f, yw + 2.4f), IM_COL32(50, 62, 50, 255), 1.0f);   // the socket
        dl->AddEllipseFilled(bc, ImVec2(3.4f, 4.8f), IM_COL32((int)(r * k), (int)(g * k), (int)(b * k), 255), 0.35f * ((i & 1) ? 1 : -1));
        dl->AddCircleFilled(ImVec2(bc.x - 1.0f, bc.y - 1.6f), 1.1f, IM_COL32(255, 250, 235, (int)(200 * on)));
    }
}
float NavBarH() { return std::floor(g_navCompact ? std::max(50.0f, ImGui::GetFontSize() * 2.8f) : std::max(58.0f, ImGui::GetFontSize() * 3.5f)); }

static const char* PageLabel(int page) {
    for (auto& it : kNavItems) if (it.page == page) return it.label;
    return page == PAGE_HISTORY ? "Ιστορικό & Ανάλυση" : page == PAGE_QUICKCHARGE ? "Χρέωση" : page == PAGE_SETTINGS ? "Ρυθμίσεις" : page == PAGE_DASHBOARD ? "Αναλυτικά σύνολα" : "BManager";
}
std::string ExportTitle() {
    ImGuiContext& g = *GImGui;
    std::string t;
    if (ImGuiWindow* w = ImGui::GetCurrentWindow()) {
        const std::string root = w->RootWindow ? w->RootWindow->Name : "";
        if (root.rfind("PropertyManagerMain", 0) == 0) t = PageLabel(g_page);
        else { t = root.substr(0, root.find("##")); if (t.empty()) t = PageLabel(g_page); }
    }
    std::vector<std::string> parts = { t };
    for (int i = 0; i < g.CurrentTabBarStack.Size; i++) {
        const ImGuiPtrOrIndex& ref = g.CurrentTabBarStack[i];
        ImGuiTabBar* tb = ref.Ptr ? (ImGuiTabBar*)ref.Ptr : g.TabBars.GetByIndex(ref.Index);
        if (!tb) continue;
        if (tb->Window && ImGui::GetCurrentWindow() && tb->Window->RootWindow != ImGui::GetCurrentWindow()->RootWindow) continue;     // a tab of the page behind this window
        ImGuiTabItem* tab = ImGui::TabBarFindTabByID(tb, tb->VisibleTabId);
        const char* n = tab ? ImGui::TabBarGetTabName(tb, tab) : nullptr;
        if (!n || !*n) continue;
        std::string nm = n; nm = nm.substr(0, nm.find("##"));
        if (nm.empty() || std::find(parts.begin(), parts.end(), nm) != parts.end()) continue;
        if (parts.size() == 1 && parts[0].find(nm) != std::string::npos) parts[0] = nm;      // «Χρεώσεις Πληρωμές Αποδείξεις» + «Αποδείξεις» -> «Αποδείξεις»
        else parts.push_back(nm);
    }
    std::string out; for (auto& x : parts) { if (!out.empty()) out += " - "; out += x; }
    return out;
}
void DrawNavBar() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float barH = NavBarH();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, barH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f, 0.12f, 0.16f, 0.98f));
    ImGui::Begin("##nav", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float capFs = std::max(13.0f, ImGui::GetFontSize() * 0.82f);           // the word under each icon
    const float iconS = std::max(20.0f, ImGui::GetFontSize() * 1.22f);
    const float minW = std::max(52.0f, ImGui::GetFontSize() * 3.0f);
    // an icon with its word under it (the full name in the tooltip); the page shown is lit, with a line under it
    auto item = [&](int page, int icon, const char* label, const char* caption) {
        ImGui::PushID(page);
        const ImVec2 cs = font->CalcTextSizeA(capFs, FLT_MAX, 0.0f, caption);
        const float w = g_navCompact ? minW : std::max(minW, cs.x + 16.0f);
        ImVec2 p = ImGui::GetCursorScreenPos();
        const bool sel = g_page == page;
        if (ImGui::InvisibleButton(label, ImVec2(w, barH))) g_page = page;
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetTooltip("%s", label);
        if (sel) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + barH), ImGui::GetColorU32(ImVec4(0.20f, 0.42f, 0.62f, 0.55f)));
        else if (hov) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + barH), ImGui::GetColorU32(ImVec4(1, 1, 1, 0.07f)));
        if (sel) dl->AddRectFilled(ImVec2(p.x, p.y + barH - 3), ImVec2(p.x + w, p.y + barH), ImGui::GetColorU32(kColLink));
        const ImU32 col = ImGui::GetColorU32(sel ? ImVec4(0.95f, 0.98f, 1.0f, 1) : hov ? ImVec4(0.88f, 0.92f, 0.98f, 1) : ImVec4(0.74f, 0.79f, 0.86f, 1));
        DrawNavIcon(dl, ImVec2(p.x + w * 0.5f, p.y + barH * (g_navCompact ? 0.5f : 0.37f)), iconS, icon, col);
        if (!g_navCompact) dl->AddText(font, capFs, ImVec2(p.x + (w - cs.x) * 0.5f, p.y + barH * 0.72f - cs.y * 0.5f), col, caption);
        if (g_winter && page == PAGE_HOME) { const float cy = p.y + barH * (g_navCompact ? 0.5f : 0.37f); { const float hs = iconS * 1.05f; float by = cy - iconS * 0.30f; by = std::max(by, p.y + hs * 1.02f + 1.0f); DrawSantaHat(dl, ImVec2(p.x + w * 0.5f + iconS * 0.04f, by), hs); } }
        ImGui::PopID();
    };
    // A group that opens while the mouse is on it: its trigger, and the items it holds beside it (to the left of the trigger).
    // A click on the trigger keeps it open until one of its items is picked or the mouse clicks elsewhere.
    struct Group { bool open = false, pinned = false; float leaveT = 0; ImVec2 mn{}, mx{}; };
    auto groupUpdate = [&](Group& gr, bool popupOpen) {
        const ImVec2 m = ImGui::GetIO().MousePos;
        const bool inside = m.x >= gr.mn.x && m.x < gr.mx.x && m.y >= gr.mn.y && m.y < gr.mx.y;
        if (gr.pinned && ImGui::IsMouseClicked(0) && !inside && !popupOpen) gr.pinned = false;
        if (inside || gr.pinned || popupOpen) { gr.open = true; gr.leaveT = 0; }
        else if (gr.open && (gr.leaveT += ImGui::GetIO().DeltaTime) > 0.15f) { gr.open = false; gr.leaveT = 0; }
    };
    // the trigger: three dots (more) or a gear (settings), with its word
    auto trigger = [&](const char* id, int icon, const char* caption, Group& gr, const char* tip) {
        const ImVec2 cs = font->CalcTextSizeA(capFs, FLT_MAX, 0.0f, caption);
        const float w = g_navCompact ? minW : std::max(minW, cs.x + 16.0f);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton(id, ImVec2(w, barH))) gr.pinned = true;
        const bool hov = ImGui::IsItemHovered(); (void)tip;       // no tooltip: the group opens at once and shows the names itself
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + barH), ImGui::GetColorU32(gr.open ? ImVec4(0.20f, 0.30f, 0.44f, 0.55f) : hov ? ImVec4(1, 1, 1, 0.07f) : ImVec4(0, 0, 0, 0)));
        const ImU32 col = ImGui::GetColorU32(gr.open || hov ? ImVec4(0.88f, 0.92f, 0.98f, 1) : ImVec4(0.74f, 0.79f, 0.86f, 1));
        const ImVec2 c(p.x + w * 0.5f, p.y + barH * (g_navCompact ? 0.5f : 0.37f));
        if (icon < 0) for (int i = -1; i <= 1; i++) dl->AddCircleFilled(ImVec2(c.x + i * iconS * 0.30f, c.y), std::max(2.0f, iconS * 0.09f), col);
        else DrawNavIcon(dl, c, iconS, icon, col);
        if (!g_navCompact) dl->AddText(font, capFs, ImVec2(p.x + (w - cs.x) * 0.5f, p.y + barH * 0.72f - cs.y * 0.5f), col, caption);
        return w;
    };
    // the main row: every page, all shown (no «Περισσότερα» group any more; only «Επιλογές» on the right keeps one)
    for (auto& it : kNavItems) { item(it.page, it.icon, it.label, it.caption); ImGui::SameLine(); }
    item(PAGE_QUICKCHARGE, IC_BOLT, "Χρέωση", "Χρέωση"); ImGui::SameLine();
    item(PAGE_HISTORY, IC_CUBE, "Ιστορικό & Ανάλυση", "Ανάλυση"); ImGui::SameLine();
    // on the right: «Ρυθμίσεις» opens to its left the menu's look, the size of the letters and the settings page
    {   static Group sets; const bool popupOpen = ImGui::IsPopupOpen("##textsize"); groupUpdate(sets, popupOpen);
        const ImVec2 cs = font->CalcTextSizeA(capFs, FLT_MAX, 0.0f, "Ρυθμίσεις");
        const float trW = g_navCompact ? minW : std::max(minW, cs.x + 16.0f);
        const float tw = g_navCompact ? minW : std::max(minW, font->CalcTextSizeA(capFs, FLT_MAX, 0.0f, "Γράμματα").x + 16.0f);
        const float mw = g_navCompact ? minW : std::max(minW, font->CalcTextSizeA(capFs, FLT_MAX, 0.0f, "Μενού").x + 16.0f);
        const float sw = trW;
        const float groupW = sets.open ? mw + tw + sw + trW + 6.0f : trW;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - groupW - 6.0f));
        const ImVec2 g0 = ImGui::GetCursorScreenPos();
        const int before = g_page;
        if (sets.open) {
            {   const char* cap = g_navCompact ? "" : "Μενού";
                const ImVec2 mcs = font->CalcTextSizeA(capFs, FLT_MAX, 0.0f, cap);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("Εμφάνιση μενού", ImVec2(mw, barH))) g_navCompact = !g_navCompact;
                const bool hov = ImGui::IsItemHovered();
                if (hov) ImGui::SetTooltip(g_navCompact ? "Μενού με ονόματα: κάτω από κάθε εικονίδιο γράφεται τι είναι" : "Μικρό μενού: μόνο τα εικονίδια (το όνομα φαίνεται όταν το ποντίκι μένει πάνω τους)");
                if (hov) dl->AddRectFilled(p, ImVec2(p.x + mw, p.y + barH), ImGui::GetColorU32(ImVec4(1, 1, 1, 0.07f)));
                const ImU32 col = ImGui::GetColorU32(hov ? ImVec4(0.88f, 0.92f, 0.98f, 1) : ImVec4(0.74f, 0.79f, 0.86f, 1));
                const float cx = p.x + mw * 0.5f, cy = p.y + barH * (g_navCompact ? 0.5f : 0.37f), hs = iconS * 0.42f, th = std::max(1.6f, iconS * 0.08f);
                for (int i = -1; i <= 1; i++) {
                    dl->AddCircleFilled(ImVec2(cx - hs, cy + i * hs * 0.62f), th * 0.9f, col);
                    dl->AddLine(ImVec2(cx - hs * 0.55f, cy + i * hs * 0.62f), ImVec2(cx + hs, cy + i * hs * 0.62f), col, g_navCompact && i != 0 ? th * 0.6f : th);
                }
                if (!g_navCompact) dl->AddText(font, capFs, ImVec2(p.x + (mw - mcs.x) * 0.5f, p.y + barH * 0.72f - mcs.y * 0.5f), col, cap);
                ImGui::SameLine();
            }
            {   const char* cap = g_navCompact ? "" : "Γράμματα";
                const ImVec2 tcs = font->CalcTextSizeA(capFs, FLT_MAX, 0.0f, cap);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("Μέγεθος γραμμάτων", ImVec2(tw, barH))) ImGui::OpenPopup("##textsize");
                const bool hov = ImGui::IsItemHovered();
                if (hov) ImGui::SetTooltip("Μέγεθος γραμμάτων: μεγαλύτερα ή μικρότερα γράμματα σε όλο το πρόγραμμα\n(και με Ctrl + / Ctrl − / Ctrl 0)");
                if (hov) dl->AddRectFilled(p, ImVec2(p.x + tw, p.y + barH), ImGui::GetColorU32(ImVec4(1, 1, 1, 0.07f)));
                const ImU32 col = ImGui::GetColorU32(hov ? ImVec4(0.88f, 0.92f, 0.98f, 1) : ImVec4(0.74f, 0.79f, 0.86f, 1));
                const float bigFs = iconS * 1.05f, smallFs = iconS * 0.75f;
                const ImVec2 bs = font->CalcTextSizeA(bigFs, FLT_MAX, 0.0f, "Α"), ss = font->CalcTextSizeA(smallFs, FLT_MAX, 0.0f, "α");
                const float gx = p.x + (tw - bs.x - ss.x - 2.0f) * 0.5f, gy = p.y + barH * (g_navCompact ? 0.5f : 0.37f);
                dl->AddText(font, bigFs, ImVec2(gx, gy - bs.y * 0.5f), col, "Α");
                dl->AddText(font, smallFs, ImVec2(gx + bs.x + 2.0f, gy + bs.y * 0.5f - ss.y), col, "α");
                if (!g_navCompact) dl->AddText(font, capFs, ImVec2(p.x + (tw - tcs.x) * 0.5f, p.y + barH * 0.72f - tcs.y * 0.5f), col, cap);
                ImGui::SameLine();
            }
            item(PAGE_SETTINGS, IC_GEAR, "Ρυθμίσεις", "Ρυθμίσεις"); ImGui::SameLine();
        }
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        const float tw1 = trigger("##settingsgrp", IC_GEAR, g_navCompact ? "" : "Επιλογές", sets, "Μενού, μέγεθος γραμμάτων, ρυθμίσεις");
        if (g_page == PAGE_SETTINGS && !sets.open) dl->AddRectFilled(ImVec2(tp.x, tp.y + barH - 3), ImVec2(tp.x + tw1, tp.y + barH), ImGui::GetColorU32(kColLink));
        sets.mn = g0; sets.mx = ImVec2(tp.x + tw1, g0.y + barH);
        if (g_page != before) { sets.pinned = false; sets.open = false; }
        // the letters' popup: under the bar, at the right
        ImGui::SetNextWindowPos(ImVec2(tp.x + tw1, tp.y + barH), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        if (ImGui::BeginPopup("##textsize")) {
            ImGui::TextUnformatted("Μέγεθος γραμμάτων");
            ImGui::Separator();
            if (ImGui::Button("  Α−  ")) SetTextScale(g_textScale - 0.1f);
            ImGui::SameLine();
            float pct = g_textScale * 100.0f;
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            if (ImGui::SliderFloat("##textscale", &pct, kTextScaleMin * 100.0f, kTextScaleMax * 100.0f, "%.0f%%")) SetTextScale(pct / 100.0f);
            ImGui::SameLine();
            if (ImGui::Button("  Α+  ")) SetTextScale(g_textScale + 0.1f);
            if (ImGui::Button("Κανονικό μέγεθος")) SetTextScale(1.0f);
            ImGui::SameLine(); ImGui::TextDisabled("Ctrl + / Ctrl − / Ctrl 0");
            ImGui::EndPopup();
        }
    }
    if (g_winter) { const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize(); DrawBarLights(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y));
                    DrawBarSnow(wp.x, wp.x + ws.x, wp.y + ws.y); }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}
