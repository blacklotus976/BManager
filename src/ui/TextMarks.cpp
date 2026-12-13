// See TextMarks.h.
#include "TextMarks.h"
#include "imgui_internal.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

static int g_lastGreek = -1;     // where the system cannot be asked: the language of the last letter typed

bool TextMarksCaps() {
#ifdef _WIN32
    const bool caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
#else
    const bool caps = false;
#endif
    return caps != ImGui::GetIO().KeyShift;
}
int TextMarksGreek() {
#ifdef _WIN32
    return PRIMARYLANGID(LOWORD((UINT_PTR)GetKeyboardLayout(0))) == LANG_GREEK ? 1 : 0;
#else
    return g_lastGreek;
#endif
}

static void Marks(const char* label, ImGuiInputTextFlags flags, bool multiline) {
    if (flags & (ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_ReadOnly)) return;
    ImRect bb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    {   // the item includes its label on the right («Σημειώσεις»): the marks go at the end of the box, not over the label
        const ImVec2 lab = ImGui::CalcTextSize(label, nullptr, true);
        if (lab.x > 0.0f) bb.Max.x -= lab.x + ImGui::GetStyle().ItemInnerSpacing.x;
    }
    const bool active = ImGui::IsItemActive();
#ifndef _WIN32
    if (active) for (int i = 0; i < ImGui::GetIO().InputQueueCharacters.Size; i++) {
        const ImWchar c = ImGui::GetIO().InputQueueCharacters[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) g_lastGreek = 0; else if (c >= 0x370 && c <= 0x3FF) g_lastGreek = 1; }
#endif
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * 0.72f, pad = 3.0f;
    const int greek = TextMarksGreek();
    const char* lang = greek == 1 ? "ΕΛ" : greek == 0 ? "EN" : nullptr;
    const ImVec2 aaSz = font->CalcTextSizeA(fs, FLT_MAX, 0, "Aa"), lgSz = font->CalcTextSizeA(fs, FLT_MAX, 0, "ΕΛ");
    const float w = aaSz.x + (lang ? lgSz.x + pad * 3 : pad) + pad * 2;
    if (bb.GetWidth() < w * 2.5f && !active) return;             // a narrow cell: the marks only while typing in it
    const float y = multiline ? bb.Min.y + pad : bb.Min.y + (bb.GetHeight() - aaSz.y) * 0.5f;
    const ImVec2 p0(bb.Max.x - w - (multiline ? ImGui::GetStyle().ScrollbarSize : 0.0f), y - 1);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 bg = ImGui::GetColorU32(ImGuiCol_FrameBg, 1.0f);
    dl->AddRectFilled(p0, ImVec2(p0.x + w, y + aaSz.y + 1), ImGui::GetColorU32(ImGuiCol_WindowBg), 3.0f);
    dl->AddRectFilled(p0, ImVec2(p0.x + w, y + aaSz.y + 1), bg, 3.0f);
    const float alpha = active ? 1.0f : 0.55f;
    const ImU32 off = ImGui::GetColorU32(ImGuiCol_TextDisabled, alpha * 0.8f);
    const ImU32 caps = ImGui::GetColorU32(ImVec4(1.0f, 0.75f, 0.25f, alpha));
    const ImU32 enC = ImGui::GetColorU32(ImVec4(0.45f, 0.75f, 1.0f, alpha)), grC = ImGui::GetColorU32(ImVec4(0.45f, 0.9f, 0.55f, alpha));
    float x = p0.x + pad;
    dl->AddText(font, fs, ImVec2(x, y), TextMarksCaps() ? caps : off, "Aa");
    x += aaSz.x + pad * 2;
    if (lang) dl->AddText(font, fs, ImVec2(x, y), greek ? grC : enC, lang);
    if (ImGui::IsMouseHoveringRect(p0, ImVec2(p0.x + w, y + aaSz.y + 1)))
        ImGui::SetTooltip("Aa: %s\n%s", TextMarksCaps() ? "κεφαλαία (Caps Lock ή Shift)" : "πεζά",
                          lang ? (greek ? "ΕΛ: ελληνικό πληκτρολόγιο (Alt+Shift για αλλαγή)" : "EN: αγγλικό πληκτρολόγιο (Alt+Shift για αλλαγή)") : "");
}

bool UiInputText(const char* l, char* b, size_t n, ImGuiInputTextFlags f, ImGuiInputTextCallback cb, void* u) {
    const bool r = ImGui::InputText(l, b, n, f, cb, u); Marks(l, f, false); return r; }
bool UiInputTextWithHint(const char* l, const char* h, char* b, size_t n, ImGuiInputTextFlags f, ImGuiInputTextCallback cb, void* u) {
    const bool r = ImGui::InputTextWithHint(l, h, b, n, f, cb, u); Marks(l, f, false); return r; }
bool UiInputTextMultiline(const char* l, char* b, size_t n, const ImVec2& sz, ImGuiInputTextFlags f, ImGuiInputTextCallback cb, void* u) {
    const bool r = ImGui::InputTextMultiline(l, b, n, sz, f, cb, u); Marks(l, f, true); return r; }
bool UiInputNumber(const char* l, char* b, size_t n, ImGuiInputTextFlags f, ImGuiInputTextCallback cb, void* u) { return ImGui::InputText(l, b, n, f, cb, u); }
bool UiInputNumberWithHint(const char* l, const char* h, char* b, size_t n, ImGuiInputTextFlags f, ImGuiInputTextCallback cb, void* u) { return ImGui::InputTextWithHint(l, h, b, n, f, cb, u); }
