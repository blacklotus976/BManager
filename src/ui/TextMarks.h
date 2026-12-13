// Text fields with two small marks at their right end: «Aa» (lit while letters come out as capitals: Caps Lock, or
// Shift held) and «EN» / «ΕΛ» (the keyboard's language now), so a wrong case or language is seen before typing.
// The same signatures as ImGui's; use these for every field where text is typed. Numbers-only fields get no marks.
#pragma once
#include "imgui.h"
#include <cstddef>

bool UiInputText(const char* label, char* buf, size_t size, ImGuiInputTextFlags flags = 0, ImGuiInputTextCallback cb = nullptr, void* user = nullptr);
bool UiInputTextWithHint(const char* label, const char* hint, char* buf, size_t size, ImGuiInputTextFlags flags = 0, ImGuiInputTextCallback cb = nullptr, void* user = nullptr);
bool UiInputTextMultiline(const char* label, char* buf, size_t size, const ImVec2& sz = ImVec2(0, 0), ImGuiInputTextFlags flags = 0, ImGuiInputTextCallback cb = nullptr, void* user = nullptr);
// a field for a number (amount, price, %, quantity): the same field without the marks, since case and language do not matter there
bool UiInputNumber(const char* label, char* buf, size_t size, ImGuiInputTextFlags flags = 0, ImGuiInputTextCallback cb = nullptr, void* user = nullptr);
bool UiInputNumberWithHint(const char* label, const char* hint, char* buf, size_t size, ImGuiInputTextFlags flags = 0, ImGuiInputTextCallback cb = nullptr, void* user = nullptr);
// what the marks show: capitals now? Greek layout now? (-1: not known on this system)
bool TextMarksCaps();
int  TextMarksGreek();
