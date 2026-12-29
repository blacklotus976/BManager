// Search pickers (client / service / package / partner / building), the date range, the dashboard filter pickers.
#pragma once
#include "AppCore.h"

// =====================================================================================================
// SEARCH PICKERS -- a button showing the current choice; clicking opens a popup with a search box and pages of
// results queried from the database (never a dropdown of every client/service). Same look everywhere.
// =====================================================================================================
struct PickerState { char q[128] = ""; int offset = 0; };

// rows of one page: what fits comfortably on the screen, 15 at most
inline int PickRows() { return std::clamp((int)((ImGui::GetIO().DisplaySize.y * 0.65f - 90.0f) / ImGui::GetTextLineHeightWithSpacing()), 5, 15); }
// ◄ Σελίδα x / y ► under the rows of a picker; everything on one page = nothing at all
inline void PageArrows(int& page, int pages, int total = -1) {
    if (pages <= 1) { page = 0; return; }
    page = std::clamp(page, 0, pages - 1); ImGui::PushID("##pages"); ImGui::Separator();
    ImGui::BeginDisabled(page <= 0); const bool prev = ImGui::SmallButton("◄ Προηγ."); ImGui::EndDisabled();
    ImGui::SameLine(); if (total >= 0) ImGui::TextDisabled("Σελίδα %d / %d  ·  %d αποτελέσματα", page + 1, pages, total); else ImGui::TextDisabled("Σελίδα %d / %d", page + 1, pages);
    ImGui::SameLine(); ImGui::BeginDisabled(page + 1 >= pages); const bool next = ImGui::SmallButton("Επόμ. ►"); ImGui::EndDisabled();
    page += next ? 1 : prev ? -1 : 0; ImGui::PopID();
}

// The popup frame shared by the pickers. body(query, offset) draws the rows and returns the total count.
template <class Body>
bool PickerPopup(const char* popupId, PickerState& ps, const char* hint, Body&& body) {
    bool picked = false;
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopup(popupId)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##q", hint, ps.q, sizeof(ps.q))) ps.offset = 0;
        ImGui::Separator();
        int total = body(std::string(ps.q), ps.offset, picked);
        const int per = PickRows(); int page = ps.offset / per;
        PageArrows(page, (total + per - 1) / per, total); ps.offset = page * per;
        if (picked) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return picked;
}

// ---- Pickers.cpp ---------------------------------------------------------------------------------------------
bool PickPartner(const char* id, int& partnerId, float width = 300.0f, bool* noCost = nullptr);
bool PickClient(const char* id, int& userId, float width = 320.0f);
bool PickService(const char* id, int& serviceId, float width = 320.0f, const std::set<int>* taken = nullptr);     // taken: already in the list, shown grey
bool PickPackage(const char* id, int& pkgId, float width = 320.0f, const char* allLabel = nullptr);
bool PickBuilding(const char* id, int& buildingId, float width = 320.0f, const char* allLabel = nullptr);
bool DrawDateRange(const char* id, std::string& from, std::string& to, bool emptyMeansAll = false);
void DrawUserFilterPicker(const char* label, int& selectedUserId, float width);
void DrawServiceFilterPicker(const char* label, int& selectedServiceId, float width);
