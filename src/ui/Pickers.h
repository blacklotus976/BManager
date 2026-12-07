// Search pickers (client / service / package / partner / building), the date range, the dashboard filter pickers.
#pragma once
#include "AppCore.h"

// =====================================================================================================
// SEARCH PICKERS -- a button showing the current choice; clicking opens a popup with a search box and pages of
// results queried from the database (never a dropdown of every client/service). Same look everywhere.
// =====================================================================================================
struct PickerState { char q[128] = ""; int offset = 0; };

static const int kPickPage = 10;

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
        ImGui::Separator();
        int pages = std::max(1, (total + kPickPage - 1) / kPickPage), page = ps.offset / kPickPage + 1;
        ImGui::BeginDisabled(ps.offset == 0);
        if (ImGui::SmallButton("◄ Προηγ.")) ps.offset = std::max(0, ps.offset - kPickPage);
        ImGui::EndDisabled();
        ImGui::SameLine(); ImGui::TextDisabled("Σελίδα %d / %d  ·  %d αποτελέσματα", page, pages, total);
        ImGui::SameLine();
        ImGui::BeginDisabled(ps.offset + kPickPage >= total);
        if (ImGui::SmallButton("Επόμ. ►")) ps.offset += kPickPage;
        ImGui::EndDisabled();
        if (picked) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return picked;
}

// ---- Pickers.cpp ---------------------------------------------------------------------------------------------
bool PickPartner(const char* id, int& partnerId, float width = 300.0f, bool* noCost = nullptr);
bool PickClient(const char* id, int& userId, float width = 320.0f);
bool PickService(const char* id, int& serviceId, float width = 320.0f);
bool PickPackage(const char* id, int& pkgId, float width = 320.0f, const char* allLabel = nullptr);
bool PickBuilding(const char* id, int& buildingId, float width = 320.0f, const char* allLabel = nullptr);
bool DrawDateRange(const char* id, std::string& from, std::string& to, bool emptyMeansAll = false);
void DrawUserFilterPicker(const char* label, int& selectedUserId, float width);
void DrawServiceFilterPicker(const char* label, int& selectedServiceId, float width);
