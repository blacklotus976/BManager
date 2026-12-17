// Ρυθμίσεις: database, backups, SQL console, audit and error logs, the archive, the node graph.
#include "Ui.h"
#include "ServerLink.h"
#include <chrono>
#include <future>
// ---------------------------------------------------------------------------
// SETTINGS SCREEN: DB info, CSV backup, quick-add shortcuts, collapsed audit
// log ("Χρονολόγιο"), Raw SQL console, floating node-graph raw DB view.
// ---------------------------------------------------------------------------
static char g_sqlInput[2048] = "SELECT * FROM users LIMIT 20;";
static std::vector<std::string> g_sqlCols;
static std::vector<std::vector<std::string>> g_sqlRows;
static std::string g_sqlError;
static bool g_sqlRan = false;

struct GraphNode { std::string table; ImVec2 pos; ImVec2 vel; std::vector<std::string> cols; std::vector<std::vector<std::string>> rows; int offset = 0; int total = 0; };
static std::vector<GraphNode> g_graphNodes;
static bool g_showNodeGraph = false;
static const int kPageSize = 20;
static const ImVec2 kNodeSize(360, 320);

static void InitGraphNodes() {
    g_graphNodes.clear();
    // 3-2 grid so 5 tables don't overlap: three across the top row, two below.
    std::vector<std::pair<std::string, ImVec2>> layout = {
        {"users", {40, 40}}, {"services", {440, 40}}, {"payments", {840, 40}},
        {"service_users", {240, 400}}, {"notes", {640, 400}}
    };
    for (auto& [name, pos] : layout) {
        GraphNode n; n.table = name; n.pos = pos; n.vel = ImVec2(0, 0); n.offset = 0;
        n.total = g_app.conn->getRowCount(name);
        n.cols = g_app.conn->getTableColumns(name);
        n.rows = g_app.conn->getPaginatedData(name, 0, kPageSize);
        g_graphNodes.push_back(n);
    }
}

// Distinct, tasteful color per table (fill, title-bar accent).
static void TableColors(const std::string& table, ImU32& fill, ImU32& titleBar) {
    if (table == "users")          { fill = IM_COL32(46, 60, 92, 235);  titleBar = IM_COL32(70, 110, 200, 255); }
    else if (table == "services")  { fill = IM_COL32(40, 74, 66, 235);  titleBar = IM_COL32(60, 160, 130, 255); }
    else if (table == "service_users") { fill = IM_COL32(78, 62, 40, 235); titleBar = IM_COL32(200, 140, 60, 255); }
    else if (table == "payments")  { fill = IM_COL32(70, 45, 78, 235);  titleBar = IM_COL32(190, 90, 190, 255); }
    else if (table == "notes")     { fill = IM_COL32(80, 74, 40, 235);  titleBar = IM_COL32(210, 190, 70, 255); }
    else if (table == "audit_log") { fill = IM_COL32(70, 45, 45, 235);  titleBar = IM_COL32(200, 80, 80, 255); }
    else                            { fill = IM_COL32(55, 55, 60, 235);  titleBar = IM_COL32(140, 140, 150, 255); }
}

// Gentle always-on force-directed settle: spring along FK edges toward a rest
// distance, mild pairwise repulsion so nodes don't overlap, heavy damping so
// it calms down instead of oscillating. The node actively being dragged is
// pinned to the mouse and excluded from the simulation for that frame.
static void StepGraphPhysics(const std::vector<std::pair<int, int>>& edgeIdx, int draggedIdx, float dt) {
    if (dt <= 0.0f) return;
    dt = std::min(dt, 1.0f / 30.0f);
    const float restLen = 300.0f;
    const float springK = 0.0f;       // rest-length spring disabled: don't fight manual placement
    const float repelK = 250000.0f;   // pairwise repulsion strength (reduced range/strength)
    const float damping = 0.95f;      // velocity retained per step (settles almost immediately)
    int n = (int)g_graphNodes.size();
    std::vector<ImVec2> force(n, ImVec2(0, 0));

    if (springK > 0.0f) {
        for (auto& e : edgeIdx) {
            GraphNode& a = g_graphNodes[e.first];
            GraphNode& b = g_graphNodes[e.second];
            ImVec2 d(b.pos.x - a.pos.x, b.pos.y - a.pos.y);
            float dist = sqrtf(d.x * d.x + d.y * d.y);
            if (dist < 1.0f) dist = 1.0f;
            float stretch = dist - restLen;
            float f = springK * stretch;
            ImVec2 dir(d.x / dist, d.y / dist);
            force[e.first].x += dir.x * f; force[e.first].y += dir.y * f;
            force[e.second].x -= dir.x * f; force[e.second].y -= dir.y * f;
        }
    }
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            ImVec2 d(g_graphNodes[j].pos.x - g_graphNodes[i].pos.x, g_graphNodes[j].pos.y - g_graphNodes[i].pos.y);
            float dist2 = d.x * d.x + d.y * d.y;
            float dist = sqrtf(std::max(dist2, 1.0f));
            if (dist > 260.0f) continue; // repulsion only matters at close range (reduced from 500)
            float f = repelK / (dist * dist);
            ImVec2 dir(d.x / dist, d.y / dist);
            force[i].x -= dir.x * f; force[i].y -= dir.y * f;
            force[j].x += dir.x * f; force[j].y += dir.y * f;
        }
    }
    for (int i = 0; i < n; i++) {
        if (i == draggedIdx) { g_graphNodes[i].vel = ImVec2(0, 0); continue; }
        GraphNode& node = g_graphNodes[i];
        node.vel.x = (node.vel.x + force[i].x * dt) * damping;
        node.vel.y = (node.vel.y + force[i].y * dt) * damping;
        node.pos.x += node.vel.x * dt;
        node.pos.y += node.vel.y * dt;
        if (node.pos.x < 0) { node.pos.x = 0; node.vel.x = 0; }
        if (node.pos.y < 0) { node.pos.y = 0; node.vel.y = 0; }
    }
}

static int g_draggedNodeIdx = -1;
static ImVec2 g_canvasPan = ImVec2(0, 0); // screen-space pan offset, applied to render/hit-test only
static bool g_canvasPanning = false;

// --- Row-level FK connectors ------------------------------------------------
// Replaces the old "generic line between two tables" connectors with a
// per-ROW reveal: hover a specific payments/service_users row and a thin,
// low-opacity line is drawn from that exact row to the exact matching row in
// the target table (only if that target row happens to be in the currently
// loaded page), so it reads as a "magical" reveal on hover rather than a
// permanent tangle of lines. Screen rects for every rendered row (any table)
// are recorded fresh each frame so a hovered payments/service_users row can
// look up where its matching users/services row currently is on screen.
struct RowScreenRect { std::string table; std::string key; ImVec2 center; };
static std::vector<RowScreenRect> g_rowScreenRects; // rebuilt every frame
struct HoveredRowLinks { bool active = false; std::string table; std::string originKey; std::vector<std::string> targetKeys; };
static HoveredRowLinks g_hoveredRowLinks; // set while iterating rows, consumed right after

static ImVec2* FindRowCenter(const std::string& table, const std::string& key) {
    for (auto& r : g_rowScreenRects) if (r.table == table && r.key == key) return &r.center;
    return nullptr;
}

void DrawNodeGraphOverlay() {
    if (!g_showNodeGraph) return;
    g_rowScreenRects.clear();
    g_hoveredRowLinks = HoveredRowLinks{};
    ImGui::SetNextWindowSize(ImVec2(1000, 700), ImGuiCond_Appearing);
    ImGui::Begin("Χάρτης Βάσης Δεδομένων (Raw DB)", &g_showNodeGraph);
    ImGui::TextDisabled("Σύρετε τους κόμβους - επανατοποθετούνται μόνοι τους γύρω από τη θέση σας. Σύρετε το κενό φόντο για μετακίνηση (pan) του καμβά.");
    // No ImGuiWindowFlags_HorizontalScrollbar / NoScrollWithMouse here: panning is
    // handled manually below via an InvisibleButton drag, which gives smoother,
    // more "node canvas"-like click-and-drag behavior than ImGui's own scrollbars
    // in both axes at once.
    ImGui::BeginChild("canvas", ImVec2(0, 0), true, ImGuiWindowFlags_NoScrollbar);
    // Captured AFTER entering the child (not before) so it reflects the child's
    // own content origin in screen space, including its border/padding -- using
    // the pre-child position here was the bug: it made every node's drawn card
    // land at a different screen position than its actual clickable hit-box
    // (SetCursorPos is window-local), so drags and buttons silently missed.
    ImVec2 canvasOrigin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Subtle background grid, drawn in pan-translated space so it reads as part
    // of the "world" the nodes live in (moves with the pan, giving visual feedback).
    {
        ImVec2 childMin = ImGui::GetWindowPos();
        ImVec2 childMax = ImVec2(childMin.x + ImGui::GetWindowSize().x, childMin.y + ImGui::GetWindowSize().y);
        const float grid = 40.0f;
        float offX = fmodf(g_canvasPan.x, grid);
        float offY = fmodf(g_canvasPan.y, grid);
        ImU32 gridCol = IM_COL32(255, 255, 255, 12);
        for (float x = childMin.x + offX; x < childMax.x; x += grid)
            dl->AddLine(ImVec2(x, childMin.y), ImVec2(x, childMax.y), gridCol, 1.0f);
        for (float y = childMin.y + offY; y < childMax.y; y += grid)
            dl->AddLine(ImVec2(childMin.x, y), ImVec2(childMax.x, y), gridCol, 1.0f);
    }

    // Invisible full-area button drawn BEFORE the nodes, so nodes (drawn/placed
    // after, and thus on top in z/hit-test order) still receive clicks
    // preferentially. Dragging on this background pans the whole canvas.
    ImGui::SetCursorScreenPos(canvasOrigin);
    ImGui::InvisibleButton("canvasbg", ImGui::GetContentRegionAvail(), ImGuiButtonFlags_MouseButtonLeft);
    if (ImGui::IsItemActivated() && g_draggedNodeIdx < 0) g_canvasPanning = true;
    if (g_canvasPanning) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            g_canvasPan.x += ImGui::GetIO().MouseDelta.x;
            g_canvasPan.y += ImGui::GetIO().MouseDelta.y;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) g_canvasPanning = false;
    }
    // Secondary nice-to-have: mouse wheel pans vertically (and horizontally with
    // Shift) while hovering the canvas, on top of click-drag panning.
    if (ImGui::IsItemHovered()) {
        ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel != 0.0f) {
            if (io.KeyShift) g_canvasPan.x += io.MouseWheel * 60.0f;
            else g_canvasPan.y += io.MouseWheel * 60.0f;
        }
    }
    // canvasOrigin used for node placement below is translated by the pan offset;
    // node.pos (logical/untranslated) is left untouched so the physics simulation
    // keeps operating in stable logical space.
    canvasOrigin.x += g_canvasPan.x;
    canvasOrigin.y += g_canvasPan.y;

    // FK relationships, used only to feed StepGraphPhysics's (currently disabled,
    // springK=0) rest-length spring -- the actual visual connectors are now drawn
    // per-row, hover-only, further below (see g_hoveredRowLinks).
    auto findIdx = [](const std::string& t) -> int {
        for (int i = 0; i < (int)g_graphNodes.size(); i++) if (g_graphNodes[i].table == t) return i;
        return -1;
    };
    struct Edge { const char* a; const char* b; };
    static const Edge edgeDefs[] = {
        {"services", "service_users"}, {"users", "service_users"},
        {"services", "payments"}, {"users", "payments"},
    };
    std::vector<std::pair<int, int>> edgeIdx;
    for (auto& e : edgeDefs) {
        int ia = findIdx(e.a), ib = findIdx(e.b);
        if (ia >= 0 && ib >= 0) edgeIdx.push_back({ia, ib});
    }

    // Run the settle simulation every frame (ImGui re-renders continuously) --
    // EXCEPT while any node is actively being dragged.
    //
    // ROOT CAUSE of "dragging one node visibly drags others together": the dragged
    // node WAS excluded from receiving forces/moving via physics (see the
    // `i == draggedIdx` skip inside StepGraphPhysics's integration loop below), but
    // it was NOT excluded as a SOURCE of force. The pairwise-repulsion loop iterates
    // every pair (i, j) including pairs where one of them is the dragged node, using
    // its live, just-moved `pos` for that frame. So as soon as a drag brought the
    // dragged node within `dist > 260.0f` (the repulsion falloff radius) of any other
    // node, that other node felt a real repulsion force computed from the dragged
    // node's current mouse-following position and visibly slid away from it, every
    // single frame, for as long as the drag continued -- reading exactly like "the
    // other nodes are being dragged along too". This was traced concretely by
    // reading the actual force-accumulation loop above (the `for i, for j` pairwise
    // repulsion) against the integration loop below: the exclusion of `draggedIdx`
    // only happens in the SECOND loop (whether a node's own velocity/position gets
    // updated), never in the FIRST (whether a node's `pos` this frame is used to
    // push force onto some other node `j`). No interactive/GUI mouse-drag session
    // was run to reproduce it visually (no such harness is available in this
    // environment) -- this is a static trace of the data flow, not a live
    // repro+fix-confirmed cycle, and should be spot-checked by dragging a node in
    // the running app.
    //
    // Fix (client's preferred option): pause the WHOLE simulation while ANY node is
    // being dragged, so a drag is a pure, predictable "this node follows the mouse,
    // nothing else moves" operation. Physics resumes the instant the drag ends.
    if (g_draggedNodeIdx < 0) {
        StepGraphPhysics(edgeIdx, g_draggedNodeIdx, ImGui::GetIO().DeltaTime);
    }

    // REMOVED: the old static per-table-relationship connector curves (one
    // permanent bezier per FK column between whole table cards, always drawn,
    // regardless of whether any actual row data matched). Per the client, this
    // read as a fixed tangle of lines rather than something that reveals real
    // relationships. Replaced below with row-level, hover-only connectors: a
    // thin line from one specific payments/service_users ROW to the specific
    // users/services ROW its foreign key actually points at, shown only while
    // hovering that source row (see g_hoveredRowLinks, populated while drawing
    // each node's row list below, and drawn once after all nodes are laid out
    // so target positions -- possibly on a node drawn later in this same loop
    // -- are already known). g_rowScreenRects/g_hoveredRowLinks are cleared at
    // the top of this function, before "canvas" is even entered (see the
    // very top of DrawNodeGraphOverlay).

    for (int i = 0; i < (int)g_graphNodes.size(); i++) {
        GraphNode& n = g_graphNodes[i];
        ImGui::PushID(n.table.c_str());

        ImVec2 screenPos(canvasOrigin.x + n.pos.x, canvasOrigin.y + n.pos.y);
        ImU32 fillCol, titleCol;
        TableColors(n.table, fillCol, titleCol);
        const float rounding = 8.0f;
        const float titleH = 28.0f;

        // Drop shadow.
        dl->AddRectFilled(ImVec2(screenPos.x + 5, screenPos.y + 6), ImVec2(screenPos.x + kNodeSize.x + 5, screenPos.y + kNodeSize.y + 6),
                           IM_COL32(0, 0, 0, 90), rounding);
        // Card body.
        dl->AddRectFilled(screenPos, ImVec2(screenPos.x + kNodeSize.x, screenPos.y + kNodeSize.y), fillCol, rounding);
        // Title bar (only the top rounded).
        dl->AddRectFilled(screenPos, ImVec2(screenPos.x + kNodeSize.x, screenPos.y + titleH), titleCol, rounding, ImDrawFlags_RoundCornersTop);
        dl->AddRect(screenPos, ImVec2(screenPos.x + kNodeSize.x, screenPos.y + kNodeSize.y), IM_COL32(255, 255, 255, 40), rounding);
        dl->AddText(ImVec2(screenPos.x + 10, screenPos.y + 6), IM_COL32(255, 255, 255, 255), n.table.c_str());

        ImGui::SetCursorScreenPos(screenPos);
        ImGui::InvisibleButton("draghandle", ImVec2(kNodeSize.x, titleH));
        if (ImGui::IsItemActivated()) g_draggedNodeIdx = i;
        if (g_draggedNodeIdx == i) {
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                n.pos.x += ImGui::GetIO().MouseDelta.x;
                n.pos.y += ImGui::GetIO().MouseDelta.y;
            }
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) g_draggedNodeIdx = -1;
        }

        ImGui::SetCursorScreenPos(ImVec2(screenPos.x + 10, screenPos.y + titleH + 4));
        ImGui::BeginChild("body", ImVec2(kNodeSize.x - 20, kNodeSize.y - titleH - 10), false, ImGuiWindowFlags_NoScrollbar);
        // Smaller text inside the card body only -- scoped to this child window,
        // so it never leaks onto the title bar or the connector labels drawn
        // outside it. Lets more column/row content fit before truncation kicks in.
        ImGui::SetWindowFontScale(0.8f);
        // Truncate any cell too long to fit the card's width at this font scale,
        // rather than letting it overflow/wrap messily -- ids/dates stay intact,
        // long free-text columns (addresses, notes) get a trailing "...".
        auto truncateToWidth = [&](const std::string& s, float maxW) -> std::string {
            if (ImGui::CalcTextSize(s.c_str()).x <= maxW) return s;
            std::string cur = s;
            while (!cur.empty() && ImGui::CalcTextSize((cur + "...").c_str()).x > maxW) cur.pop_back();
            return cur + "...";
        };
        float cellMaxW = kNodeSize.x - 40.0f;
        CellText((std::string("Στήλες: ") + std::to_string(n.cols.size()) + "   Σειρές: " + std::to_string(n.total)).c_str());
        {
            std::string header;
            for (size_t c = 0; c < n.cols.size(); c++) header += (c ? " | " : "") + n.cols[c];
            ImGui::TextColored(ImVec4(0.7f, 0.85f, 1.0f, 1), "%s", truncateToWidth(header, cellMaxW).c_str());
        }
        ImGui::Separator();
        ImGui::BeginChild("rows", ImVec2(0, 180), false);
        // Nested child windows don't inherit the parent's FontWindowScale -- set it
        // again here so row text stays small too, and reset before EndChild.
        ImGui::SetWindowFontScale(0.8f);
        // Column layout of `SELECT * FROM <table>`, used only to pull out the FK
        // values (service_id/user_id) and a row's own key for the hover-connector
        // lookup below. Matches CREATE TABLE order in SqliteConn.cpp.
        //   users/services:  id=0
        //   service_users:   service_id=0, user_id=1  (composite PK, no id column)
        //   payments:        id=0, service_id=1, ..., user_id=10, ...
        for (size_t ri = 0; ri < n.rows.size(); ri++) {
            auto& row = n.rows[ri];
            std::string line;
            for (size_t c = 0; c < row.size(); c++) line += (c ? " | " : "") + row[c];
            ImGui::PushID((int)ri);
            ImGui::Selectable(truncateToWidth(line, cellMaxW).c_str(), false);
            bool rowHovered = ImGui::IsItemHovered();
            ImVec2 rmin = ImGui::GetItemRectMin(), rmax = ImGui::GetItemRectMax();
            ImVec2 center((rmin.x + rmax.x) * 0.5f, (rmin.y + rmax.y) * 0.5f);

            std::string ownKey;
            std::vector<std::string> targetKeys; // (table implicit from n.table's FK columns)
            if (n.table == "users" || n.table == "services") {
                if (!row.empty()) ownKey = row[0];
            } else if (n.table == "service_users" && row.size() >= 2) {
                ownKey = row[0] + ":" + row[1];
                targetKeys.push_back(row[0]); // -> services.id
                targetKeys.push_back(row[1]); // -> users.id
            } else if (n.table == "payments" && row.size() > 10) {
                ownKey = row[0];
                targetKeys.push_back(row[1]);  // -> services.id
                targetKeys.push_back(row[10]); // -> users.id
            }
            if (!ownKey.empty()) g_rowScreenRects.push_back({n.table, ownKey, center});
            if (rowHovered && !targetKeys.empty()) {
                g_hoveredRowLinks.active = true;
                g_hoveredRowLinks.table = n.table;
                g_hoveredRowLinks.originKey = ownKey;
                g_hoveredRowLinks.targetKeys = targetKeys;
            }
            ImGui::PopID();
        }
        ImGui::SetWindowFontScale(1.0f);
        ImGui::EndChild();
        if (ImGui::SmallButton("Περισσότερα")) {
            n.offset += kPageSize;
            if (n.offset >= n.total) n.offset = 0;
            n.rows = g_app.conn->getPaginatedData(n.table, n.offset, kPageSize);
        }
        ImGui::SetWindowFontScale(1.0f);
        ImGui::EndChild();
        ImGui::PopID();
    }

    // Draw the hovered row's per-row connector line(s), on top of everything
    // (drawn after all node cards, so it always reads above their bodies).
    // Only drawn for the specific row under the mouse, and only to whichever
    // target rows are actually in the currently-loaded page of the target
    // table -- if the matching row isn't loaded (paged elsewhere), nothing is
    // drawn for that link, per spec.
    if (g_hoveredRowLinks.active) {
        ImVec2* origin = FindRowCenter(g_hoveredRowLinks.table, g_hoveredRowLinks.originKey);
        if (origin) {
            // service_users carries two FK targets (services, users); payments too
            // (services, users). Both target tables are tried for every key since
            // the key alone doesn't say which table it belongs to -- FindRowCenter
            // simply won't find a match in the wrong table.
            static const char* targetTables[] = { "services", "users" };
            for (auto& key : g_hoveredRowLinks.targetKeys) {
                for (auto* tbl : targetTables) {
                    ImVec2* dst = FindRowCenter(tbl, key);
                    if (dst) {
                        dl->AddLine(*origin, *dst, IM_COL32(255, 220, 120, 130), 2.0f);
                        dl->AddCircleFilled(*dst, 4.0f, IM_COL32(255, 220, 120, 200));
                        break; // this key matched one table, don't also try the other
                    }
                }
            }
            dl->AddCircleFilled(*origin, 4.0f, IM_COL32(255, 220, 120, 200));
        }
    }

    ImGui::EndChild();
    ImGui::End();
}

// --- Χρονολόγιο (Audit Log) as its own filterable window --------------------
// Three independent toggles, not mutually exclusive:
//   Επιχείρηση (Business) - real company-data CRUD (users/services/payments/service_users)
//   Βάση (DB)              - literally everything, unfiltered (the superset, incl. raw SQL console writes)
//   Ειδοποιήσεις (App)     - same rows as Business, rendered as friendly human-readable notices
// NOTE: the client's own wording for the third category was ambiguous ("the actions
// that cause api calls") -- this is our best-effort mapping to their earlier "App
// actions = Business + notices" spec. Flag to the client for confirmation/correction.
static bool g_showAuditWindow = false;
static bool g_auditShowBusiness = true;
static bool g_auditShowDb = false;
static bool g_auditShowApp = false;

void DrawAuditLogWindow() {
    if (!g_showAuditWindow) return;
    ImGui::SetNextWindowSize(ImVec2(800, 600), ImGuiCond_Appearing);
    ImGui::Begin("Χρονολόγιο Ενεργειών", &g_showAuditWindow);
    ImGui::Checkbox("Επιχείρηση (Business)", &g_auditShowBusiness);
    ImGui::SameLine();
    ImGui::Checkbox("Βάση - τα πάντα (DB)", &g_auditShowDb);
    ImGui::SameLine();
    ImGui::Checkbox("Ειδοποιήσεις (App)", &g_auditShowApp);
    ImGui::Separator();

    ImGui::BeginChild("auditScroll", ImVec2(0, 0), true);
    if (g_auditShowDb) {
        ImGui::TextDisabled("-- Βάση: όλες οι ενέργειες, χωρίς φίλτρο --");
        for (auto& a : g_app.conn->getTimelineActions("", 0, 300, "", false)) CellText(a.c_str());
        ImGui::Spacing();
    }
    if (g_auditShowBusiness) {
        ImGui::TextDisabled("-- Επιχείρηση: αλλαγές σε χρήστες/υπηρεσίες/πληρωμές --");
        for (auto& a : g_app.conn->getTimelineActions("", 0, 300, "business", false)) CellText(a.c_str());
        ImGui::Spacing();
    }
    if (g_auditShowApp) {
        ImGui::TextDisabled("-- Ειδοποιήσεις: ίδιες ενέργειες, σε απλή γλώσσα --");
        for (auto& a : g_app.conn->getTimelineActions("", 0, 300, "business", true)) CellText(a.c_str());
    }
    if (!g_auditShowDb && !g_auditShowBusiness && !g_auditShowApp) {
        ImGui::TextDisabled("Επιλέξτε τουλάχιστον μία κατηγορία παραπάνω.");
    }
    ImGui::EndChild();
    ImGui::End();
}

static char g_dbPathEdit[512] = "";
static bool g_dbPathEditInit = false;
static bool g_dbPathSaved = false;

// Settings -> "Αρχείο σφαλμάτων": logs/errors.csv (every error the app showed, plus graphics/crash errors).
static bool g_showErrorLog = false;
static long long g_errorLogStamp = -1;
void DrawErrorLogWindow() {
    if (!g_showErrorLog) return;
    static std::vector<errlog::Row> rows;
    static char filter[128] = "";
    namespace fs = std::filesystem;
    std::error_code ec;
    long long stamp = (long long)fs::file_size(fs::u8path(errlog::Path()), ec);
    if (ec) stamp = 0;
    if (stamp != g_errorLogStamp) { rows = errlog::ReadAll(); g_errorLogStamp = stamp; }
    ImGui::SetNextWindowSize(ImVec2(900, 500), ImGuiCond_Appearing);
    if (ImGui::Begin("Αρχείο σφαλμάτων", &g_showErrorLog)) {
        if (ImGui::SmallButton("Άνοιγμα αρχείου (Excel)")) OpenWithSystem(errlog::Path());
        ImGui::SameLine();
        if (ImGui::SmallButton("Φάκελος")) RevealInFolder(errlog::Path());
        ImGui::SameLine();
        ImGui::TextDisabled("%s", errlog::Path().c_str());
        ImGui::SetNextItemWidth(300);
        UiInputTextWithHint("##errf", "Φίλτρο...", filter, sizeof(filter));
        ImGui::SameLine(); ImGui::TextDisabled("%d εγγραφές (νεότερες πρώτα)", (int)rows.size());
        if (rows.empty()) ImGui::TextDisabled("Κανένα σφάλμα δεν έχει καταγραφεί.");
        else {
            static ListView eg;
            static std::vector<std::remove_reference_t<decltype(rows[0])>> shown; shown.clear();
            for (auto& r : rows) if (!filter[0] || SubstrCI(r.message, filter) || SubstrCI(r.source, filter) || SubstrCI(r.time, filter)) shown.push_back(r);
            static const ListColDef cols[] = { LC("Ώρα"), LC("Πηγή"), LC("Μήνυμα") };
            auto text = [](const auto& r, int c) -> std::string { return c == 0 ? r.time : c == 1 ? r.source : r.message; };
            DrawMiniList("errlog", eg, cols, 3, shown, text, [&](const auto& r, int c) { CellText(text(r, c).c_str()); }, [](const auto&) {});
        }
    }
    ImGui::End();
}

// The archive of everything deleted: hidden rows (services, partners, notes, clients) and snapshots of removed ones
// (charges, buildings, apartments). Nothing is ever erased, so past information stays searchable (taxes...).
static bool g_showArchive = false;
static void DrawArchiveWindow() {
    if (!g_showArchive) return;
    enum { AR_DATE, AR_KIND, AR_TITLE, AR_STATUS, AR_ACT, AR_COUNT };
    static const ListColDef cols[AR_COUNT] = {
        { "Διαγράφηκε", ImGuiTableColumnFlags_WidthFixed, 150.0f, true }, { "Είδος", ImGuiTableColumnFlags_WidthFixed, 120.0f, true },
        { "Τίτλος", ImGuiTableColumnFlags_WidthFixed, 380.0f, true },     { "Κατάσταση", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 110.0f, false } };
    static ListModel<DataConn::DeletionRow> m; static char q[128] = ""; static std::string msg;
    m.Init(AR_COUNT, { { AR_DATE, false } }, 20);
    ImGui::SetNextWindowSize(ImVec2(920, 560), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Αρχείο διαγραφών", &g_showArchive)) { ImGui::End(); return; }
    ImGui::TextWrapped("Ό,τι διαγράφεται δεν σβήνεται από τη βάση: οι υπηρεσίες, οι συνεργάτες, οι σημειώσεις και οι πελάτες απλώς κρύβονται· οι χρεώσεις, τα κτίρια και τα διαμερίσματα κρατούν πλήρες αντίγραφο εδώ. Τα κρυμμένα μπορούν να επανέλθουν.");
    ImGui::SetNextItemWidth(320);
    if (UiInputTextWithHint("##arq", "Αναζήτηση σε τίτλο, είδος ή περιεχόμενο...", q, sizeof(q))) m.g.pager.Reset();
    if (!msg.empty()) { ImGui::SameLine(); ImGui::TextColored(kColIn, "%s", msg.c_str()); }
    m.g.DrawClearFilters();
    const auto& pg = m.LoadT(q, [&](const SortSpec& s, int off, int lim) { return g_app.conn->pageDeletions(q, MapSort(s, { { AR_DATE, 0 }, { AR_KIND, 1 }, { AR_TITLE, 2 }, { AR_STATUS, 3 } }), off, lim); },
                               [&] { return g_app.conn->countDeletions(q); },
        [](const DataConn::DeletionRow& r, int c) -> std::string { switch (c) { case AR_DATE: return r.deleted_at; case AR_KIND: return r.entity; case AR_TITLE: return r.label; case AR_STATUS: return !r.restored_at.empty() ? "επαναφέρθηκε" : r.hidden ? "κρυμμένο" : "αρχειοθετημένο"; default: return ""; } }, AR_COUNT);
    if (m.g.Begin("archive", "archive", cols, AR_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0, std::max(120.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.2f)))) {
        auto P = [&](int c) { return m.g.Pos(c); };
        for (auto& r : pg.rows) {
            ImGui::PushID(r.id); m.g.Row();
            const char* kind = r.entity == "service" ? "Υπηρεσία" : r.entity == "partner" ? "Συνεργάτης" : r.entity == "note" ? "Σημείωση" :
                               r.entity == "charge" ? "Χρέωση" : r.entity == "building" ? "Πολυκατοικία" : r.entity == "apartment" ? "Διαμέρισμα" :
                               r.entity == "payment" ? "Πληρωμή" : r.entity == "user" ? "Πελάτης" : r.entity.c_str();
            ImGui::TableSetColumnIndex(P(AR_DATE)); CellText(r.deleted_at.c_str());
            ImGui::TableSetColumnIndex(P(AR_KIND)); CellText(kind);
            ImGui::TableSetColumnIndex(P(AR_TITLE)); CellText(r.label.c_str());
            if (ImGui::IsItemHovered() && !r.snapshot.empty()) {
                ImGui::BeginTooltip(); ImGui::PushTextWrapPos(560);
                CellText(r.snapshot.size() > 1500 ? (r.snapshot.substr(0, 1500) + "…").c_str() : r.snapshot.c_str());
                ImGui::PopTextWrapPos(); ImGui::EndTooltip();
            }
            ImGui::TableSetColumnIndex(P(AR_STATUS));
            if (!r.restored_at.empty()) ImGui::TextColored(kColIn, "επαναφέρθηκε");
            else if (r.hidden) ImGui::TextColored(kColOwed, "κρυμμένο");
            else ImGui::TextDisabled("αρχειοθετημένο");
            ImGui::TableSetColumnIndex(P(AR_ACT));
            if (r.hidden && r.restored_at.empty() && ImGui::SmallButton("Επαναφορά")) {
                if (g_app.conn->restoreDeletion(r.id)) {
                    msg = "Επαναφέρθηκε: " + r.label;
                    g_app.reloadAll();
                }
            }
            ImGui::PopID();
        }
        m.g.End();
    }
    DrawPager(m.g.pager, "archivepg");
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Σύνδεση δεδομένων: straight to the database file, or through the .NET server with a login (and a demo role switch).
// Roles do not change what the screens show yet; the server already checks them (e.g. only an admin makes accounts).
// ---------------------------------------------------------------------------
// The switch. The file (g_app.file) stays open the whole time; the server is put in front of it or taken away.
static std::unique_ptr<HttpConn> g_serverConn;                       // owns what g_app.server points at
static std::future<std::unique_ptr<HttpConn>> g_starting;            // the server being started (a worker thread)
static std::string g_startWhy;

static bool Starting() { return g_starting.valid(); }

bool ServerLoginNeeded() { return Starting() || (g_app.server && !g_app.server->loggedIn()); }

void BeginServerSwitch() {
    if (Starting() || g_app.server) return;
    WriteConfigSettings({ {"data_mode", "server"} });
    g_app.serverNote.clear();
    g_startWhy.clear();
    const serverlink::Settings s = serverlink::Load();
    const std::string db = g_app.dbPath;
    g_starting = std::async(std::launch::async, [s, db]() { return serverlink::Connect(s, db, g_startWhy); });
}

void PollServerSwitch() {
    if (!Starting() || g_starting.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    auto conn = g_starting.get();                  // the future is empty again
    if (!conn) {                                   // no server: stay on the file and say why
        g_app.serverNote = g_startWhy + " Η εφαρμογή δουλεύει απευθείας στη βάση.";
        errlog::Write("server", g_app.serverNote);
        WriteConfigSettings({ {"data_mode", "direct"} });
        g_app.reloadAll();
        GoToPage(PAGE_SETTINGS);
        return;
    }
    conn->setFallback(g_app.file);                 // what the server does not do yet still goes to the file
    g_serverConn = std::move(conn);
    g_app.server = g_serverConn.get();
    g_app.conn = g_serverConn.get();               // the login window comes next (ServerLoginNeeded)
}

void SwitchToDirect() {
    if (Starting()) { g_starting.wait(); g_starting.get(); }
    g_app.conn = g_app.file;
    g_app.server = nullptr;
    g_serverConn.reset();
    serverlink::Stop();                            // the server this app started goes away
    g_app.file->setAuditActor("");                 // "who" is this PC's user again
    g_app.file->setAuditReason("");
    g_app.serverNote.clear();
    WriteConfigSettings({ {"data_mode", "direct"} });
    g_app.file->takeLastError();
    g_app.reloadAll();
}

static void AfterLogin() {
    g_app.server->setAuditActor(g_app.server->username() + "@app");     // what the direct-file calls record as "who"
    WriteConfigSettings({ {"server_user", g_app.server->username()} });
    g_app.server->takeLastError();                                      // the refusals from before the login
    g_app.reloadAll();
}

static const char* RoleGreek(const std::string& r) {
    return r == "admin" ? "διαχειριστής (admin)" : r == "worker" ? "υπάλληλος (worker)" : r == "client" ? "πελάτης (client)" : r.c_str();
}

void DrawServerLogin() {
    static char user[64] = "", pass[128] = "", pass2[128] = "";
    static std::string msg;
    static int setup = -1;                       // -1 not asked yet, 0 log in, 1 first start: make the admin
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos); ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##serverlogin", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
    const float w = 420.0f;
    ImGui::SetCursorPos(ImVec2((ImGui::GetWindowWidth() - w) * 0.5f, ImGui::GetWindowHeight() * 0.25f));
    ImGui::BeginChild("box", ImVec2(w, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders);
    if (Starting()) {
        setup = -1;
        ImGui::TextColored(kColIn, "Ο server ξεκινά...");
        ImGui::TextDisabled("Μόλις απαντήσει, ζητείται σύνδεση. Τα δεδομένα δεν φαίνονται πριν από αυτή.");
    } else {
        if (setup < 0) {
            setup = g_app.server->setupNeeded() ? 1 : 0;
            std::snprintf(user, sizeof(user), "%s", setup ? "admin" : ReadConfigSetting("server_user").c_str());
            msg.clear();
        }
        ImGui::TextColored(kColIn, "%s", setup ? "Πρώτη εκκίνηση του server" : "Σύνδεση");
        ImGui::TextDisabled("Τα δεδομένα έρχονται από τον server (Ρυθμίσεις -> Σύνδεση δεδομένων).");
        if (setup) ImGui::TextWrapped("Δεν υπάρχει κανένας λογαριασμός ακόμα. Ορίστε τον διαχειριστή (admin): ο κωδικός αποθηκεύεται μόνο κρυπτογραφημένος (hash) και δεν ανακτάται.");
        ImGui::Spacing();
        ImGui::SetNextItemWidth(-1); UiInputTextWithHint("##user", "Όνομα χρήστη", user, sizeof(user));
        ImGui::SetNextItemWidth(-1);
        bool enter = UiInputTextWithHint("##pass", setup ? "Κωδικός (τουλάχιστον 10 χαρακτήρες)" : "Κωδικός", pass, sizeof(pass), ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
        if (setup) { ImGui::SetNextItemWidth(-1); enter = UiInputTextWithHint("##pass2", "Ξανά ο κωδικός", pass2, sizeof(pass2), ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue); }
        if (ImGui::Button(setup ? "Δημιουργία και σύνδεση" : "Σύνδεση", ImVec2(-1, 0)) || enter) {
            bool ok = false;
            if (setup && std::strcmp(pass, pass2) != 0) msg = "Οι δύο κωδικοί διαφέρουν.";
            else {
                ok = setup ? g_app.server->setupFirstAdmin(user, pass) : g_app.server->login(user, pass);
                msg = ok ? "" : g_app.server->takeLastError();
                if (msg == "Wrong username or password.") msg = "Λάθος όνομα ή κωδικός.";
            }
            std::memset(pass, 0, sizeof(pass)); std::memset(pass2, 0, sizeof(pass2));
            if (ok) { setup = -1; AfterLogin(); }
        }
        if (!msg.empty()) ImGui::TextColored(kColOwed, "%s", msg.c_str());
    }
    ImGui::Separator();
    if (ImGui::SmallButton("Χωρίς server: απευθείας στη βάση")) { setup = -1; msg.clear(); SwitchToDirect(); }
    ImGui::EndChild();
    ImGui::End();
}

static void DrawDataConnectionSettings() {
    ImGui::SeparatorText("Σύνδεση δεδομένων");
    static bool init = false; static char host[128], port[16], dll[512]; static std::string saved;
    if (!init) {
        init = true;
        std::string h = ReadConfigSetting("server_host"), pt = ReadConfigSetting("server_port"), d = ReadConfigSetting("server_dll");
        std::snprintf(host, sizeof(host), "%s", h.empty() ? "127.0.0.1" : h.c_str());
        std::snprintf(port, sizeof(port), "%s", pt.empty() ? "5080" : pt.c_str());
        std::snprintf(dll, sizeof(dll), "%s", d.c_str());
    }
    // the switch: the file (default) or the server; it applies at once
    int mode = g_app.server ? 1 : 0;
    if (ImGui::RadioButton("Απευθείας στη βάση (C++)", mode == 0) && mode != 0) { SwitchToDirect(); return; }
    ImGui::SameLine();
    ImGui::BeginDisabled(mode == 0);      // faded: the server is for the developer, not to be switched on by accident (on it already: still free to go back)
    if (ImGui::RadioButton("Μέσω server (.NET)", mode == 1) && mode != 1) { BeginServerSwitch(); return; }
    ImGui::EndDisabled();
    if (mode == 0 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Για τον προγραμματιστή: δεν χρειάζεται στην καθημερινή χρήση.");
    ImGui::SameLine();
    if (g_app.server) ImGui::TextColored(kColIn, "%d από %d κλήσεις δεδομένων πάνε στον server, οι υπόλοιπες ακόμη απευθείας στη βάση.", HttpConn::portedCount(), HTTPCONN_METHODS);
    else ImGui::TextDisabled("(η εφαρμογή διαβάζει και γράφει τη βάση η ίδια, χωρίς σύνδεση χρήστη)");
    if (!g_app.serverNote.empty()) ImGui::TextColored(kColOwed, "%s", g_app.serverNote.c_str());
    ImGui::BeginDisabled(mode == 0);
    const bool srvOpen = ImGui::TreeNode("Ρυθμίσεις server");
    ImGui::EndDisabled();
    if (srvOpen) {
        ImGui::SetNextItemWidth(160); UiInputText("Διεύθυνση##srvhost", host, sizeof(host)); ImGui::SameLine();
        ImGui::SetNextItemWidth(80); UiInputText("Θύρα##srvport", port, sizeof(port), ImGuiInputTextFlags_CharsDecimal);
        ImGui::SetNextItemWidth(520); UiInputTextWithHint("Server (BManager.Api.dll)##srvdll", "κενό = το build του backend δίπλα στο build της εφαρμογής", dll, sizeof(dll));
        ImGui::TextDisabled("Σε αυτόν τον υπολογιστή (127.0.0.1) η εφαρμογή ξεκινά τον server στην ίδια βάση όταν επιλέγεται «Μέσω server», και τον σταματά όταν επιστρέφει στη βάση ή κλείνει.");
        if (ImGui::Button("Αποθήκευση##srvsave")) {
            WriteConfigSettings({ {"server_host", host}, {"server_port", port}, {"server_dll", dll} });
            saved = g_app.server ? "Αποθηκεύτηκε: ισχύει από την επόμενη σύνδεση στον server." : "Αποθηκεύτηκε.";
        }
        if (!saved.empty()) { ImGui::SameLine(); ImGui::TextColored(kColMuted, "%s", saved.c_str()); }
        ImGui::TreePop();
    }
    if (!g_app.server) return;

    // who is logged in, the demo role switch, other accounts
    HttpConn& srv = *g_app.server;
    static std::string msg;
    ImGui::Text("Συνδεδεμένος: %s, ρόλος: %s", srv.username().c_str(), RoleGreek(srv.role()));
    if (srv.role() != srv.realRole()) { ImGui::SameLine(); ImGui::TextColored(kColOwed, "(δοκιμή· ο λογαριασμός είναι %s)", RoleGreek(srv.realRole())); }
    ImGui::SameLine();
    if (ImGui::SmallButton("Αποσύνδεση / άλλος χρήστης")) { srv.logout(); msg.clear(); return; }
    if (srv.realRole() == "admin") {
        ImGui::TextDisabled("Δοκιμαστική αλλαγή ρόλου (μόνο για admin). Οι οθόνες δεν αλλάζουν ακόμα· ο server όμως ελέγχει τον ρόλο σε κάθε κλήση.");
        for (const char* r : { "admin", "worker", "client" }) {
            ImGui::SameLine();
            bool cur = srv.role() == r;
            if (ImGui::RadioButton((std::string(r) + "##actas").c_str(), cur) && !cur) {
                msg = srv.actAs(r) ? std::string("Τώρα ως ") + RoleGreek(r) : srv.takeLastError();
                g_app.reloadAll();
            }
        }
    }
    if (!msg.empty()) ImGui::TextColored(kColMuted, "%s", msg.c_str());
    if (srv.role() != "admin") return;

    if (ImGui::TreeNode("Λογαριασμοί (μόνο admin)")) {
        static std::vector<HttpConn::Account> accs; static bool loaded = false; static std::string amsg;
        if (!loaded || ImGui::SmallButton("Ανανέωση")) { accs = srv.accounts(); loaded = true; }
        {   // the server's logins, on the list module
            static const ListColDef cols[] = { LC("Όνομα"), LC("Ρόλος"), LC("Ενεργός"), LC("Τελευταία σύνδεση (UTC)"), LCA };
            static ListView g;
            auto text = [](const HttpConn::Account& a, int c) -> std::string {
                switch (c) { case 0: return a.username; case 1: return RoleGreek(a.role); case 2: return a.active ? "ναι" : "όχι"; case 3: return a.last_login_at; }
                return std::string(); };
            const auto shown = accs;     // (the list keeps pointers into its rows while drawing; the buttons may reload accs)
            DrawMiniList("server_accounts", g, cols, 5, shown, text, [&](const HttpConn::Account& a, int c) {
                if (c < 4) { CellText(text(a, c).c_str()); return; }
                ImGui::PushID(a.id);
                if (a.username != srv.username() && ImGui::SmallButton(a.active ? "Απενεργοποίηση" : "Ενεργοποίηση")) {
                    amsg = srv.setAccountActive(a.id, !a.active) ? "" : srv.takeLastError();
                    accs = srv.accounts();
                }
                ImGui::PopID(); }, [](const HttpConn::Account&) {});
        }
        static char nu[64] = "", np[128] = ""; static int nr = 1;
        ImGui::SetNextItemWidth(160); UiInputTextWithHint("##nu", "Νέο όνομα", nu, sizeof(nu)); ImGui::SameLine();
        ImGui::SetNextItemWidth(220); UiInputTextWithHint("##np", "Κωδικός (10+ χαρακτήρες)", np, sizeof(np), ImGuiInputTextFlags_Password); ImGui::SameLine();
        const char* roles[] = { "admin", "worker", "client" };
        ImGui::SetNextItemWidth(110); ImGui::Combo("##nr", &nr, roles, 3); ImGui::SameLine();
        if (ImGui::Button("+ Λογαριασμός")) {
            if (srv.createAccount(nu, np, roles[nr])) { amsg = std::string("Δημιουργήθηκε: ") + nu; nu[0] = 0; accs = srv.accounts(); }
            else amsg = srv.takeLastError();
            std::memset(np, 0, sizeof(np));
        }
        if (!amsg.empty()) ImGui::TextColored(kColMuted, "%s", amsg.c_str());
        ImGui::TreePop();
    }
}

void DrawSettingsScreen() {
    DrawArchiveWindow();
    {   bool w = WinterDecor();      // the winter decorations: Santa hat on «Αρχική», lights along the menu
        if (ImGui::Checkbox("Χειμερινός στολισμός (σκούφος και λαμπάκια στο μενού)", &w)) SetWinterDecor(w);
        ImGui::Separator(); }
    ImGui::Text("Βάση Δεδομένων: %s", g_app.dbPath.c_str());
    if (!g_dbPathEditInit) {
        // Pre-fill with the currently-active path (relative, if it already is one)
        // so editing starts from something meaningful rather than an empty box.
        std::snprintf(g_dbPathEdit, sizeof(g_dbPathEdit), "%s", g_app.dbPath.c_str());
        g_dbPathEditInit = true;
    }
    ImGui::TextDisabled("Νέα τοποθεσία (σχετική διαδρομή = μεταφέρσιμο σε άλλο PC):");
    ImGui::SetNextItemWidth(400);
    UiInputText("##dbpathedit", g_dbPathEdit, sizeof(g_dbPathEdit));
    ImGui::SameLine();
    if (ImGui::Button("Αποθήκευση (απαιτεί επανεκκίνηση)")) {
        WriteConfiguredDbPath(g_dbPathEdit);
        g_dbPathSaved = true;
    }
    if (g_dbPathSaved) {
        ImGui::TextColored(ImVec4(0.90f, 0.65f, 0.20f, 1),
            "Αποθηκεύτηκε. Κλείστε και ανοίξτε ξανά την εφαρμογή για να εφαρμοστεί.");
    }
    ImGui::Separator();
    // the three databases: the full one, an empty one (same tables, nothing in it) and a greengrocer's (fruits.db: people as clients, fruit and supermarket goods, one supplier)
    {
        const std::string& dp = g_app.dbPath;
        auto endsWith = [&](const char* s) { const size_t n = std::strlen(s); return dp.size() >= n && dp.compare(dp.size() - n, n, s) == 0; };
        const bool onEmpty = endsWith("empty.db"), onFruits = endsWith("fruits.db"), onSmall = endsWith("small.db"), onMain = !onEmpty && !onFruits && !onSmall;
        const bool haveFruits = DatabaseFileExists("fruits.db"), haveSmall = DatabaseFileExists("small.db");
        auto go = [&](const char* which, const char* label) {
            RequestConfirm("Αλλαγή βάσης", { {"Βάση", onMain ? "πλήρης" : onEmpty ? "κενή (βάση 2)" : onSmall ? "μικρή (βάση 4)" : "φρούτα (βάση 3)", label} }, [which]() {
                if (SwitchDatabaseAndRelaunch(g_app.dbPath, which) && MainWindow()) glfwSetWindowShouldClose(MainWindow(), GLFW_TRUE);
            }); };
        ImGui::TextDisabled("Βάσεις δεδομένων:");
        ImGui::BeginDisabled(onMain); if (ImGui::Button("Κύρια βάση (πλήρης)")) go("main", "πλήρης"); ImGui::EndDisabled();
        ImGui::SameLine(); ImGui::BeginDisabled(onEmpty); if (ImGui::Button("Βάση 2 (κενή)")) go("empty", "κενή (βάση 2)"); ImGui::EndDisabled();
        ImGui::SameLine(); ImGui::BeginDisabled(onFruits || !haveFruits); if (ImGui::Button("Βάση 3 (φρούτα)")) go("fruits", "φρούτα (βάση 3)"); ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(haveFruits ? "Φρουταρία / σούπερ μάρκετ: μόνο πελάτες (άνθρωποι), πολλές υπηρεσίες με ονόματα φρούτων και προϊόντων, ένας προμηθευτής.\nΚλείνει το πρόγραμμα και το ανοίγει ξανά με την άλλη βάση." : "Λείπει το αρχείο fruits.db δίπλα στο πρόγραμμα.");
        ImGui::SameLine(); ImGui::BeginDisabled(onSmall || !haveSmall); if (ImGui::Button("Βάση 4 (μικρή)")) go("small", "μικρή (βάση 4)"); ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(haveSmall ? "Μικρή βάση για εξερεύνηση: 3 πελάτες, 1 πολυκατοικία σε διαχείριση (ένοικοι, συνεργάτες της), 3 υπηρεσίες χρεωμένες σε όλους, 1 σύμβαση, 1 συνεργάτης.\nΚλείνει το πρόγραμμα και το ανοίγει ξανά με την άλλη βάση." : "Λείπει το αρχείο small.db δίπλα στο πρόγραμμα.");
        ImGui::SameLine(); ImGui::TextColored(onMain ? kColMuted : kColOwed, "%s", onMain ? "(τώρα: πλήρης βάση)" : onEmpty ? "(τώρα: κενή βάση 2)" : onSmall ? "(τώρα: βάση 4, μικρή)" : "(τώρα: βάση 3, φρούτα)");
    }
    DrawDataConnectionSettings();
    ImGui::Separator();
    if (ImGui::Button("Αντίγραφο ασφαλείας (CSV)")) {
#ifdef _WIN32
        std::string folder = PickFolderDialogWin32();
        if (!folder.empty()) g_app.conn->exportAllTablesToCSV(folder);
#else
        std::string folder = CurrentTimestampFolder();
        g_app.conn->exportAllTablesToCSV(folder);
#endif
    }
    ImGui::SameLine();
    if (ImGui::Button("Γρήγορη προσθήκη ιδιοκτήτη")) { OpenAddUserKind(0); }     // an owner is a person
    ImGui::SameLine();
    if (ImGui::Button("Χάρτης Βάσης (Node Graph)")) { InitGraphNodes(); g_showNodeGraph = true; }
    ImGui::SameLine();
    if (ImGui::Button("Χρονολόγιο Ενεργειών")) g_showAuditWindow = true;
    ImGui::SameLine();
    if (ImGui::Button("Αρχείο διαγραφών")) g_showArchive = true;
    ImGui::SameLine();
    if (ImGui::Button("Αρχείο σφαλμάτων")) { g_showErrorLog = true; g_errorLogStamp = -1; }

    ImGui::Separator();
    ImGui::TextColored(ImVec4(1, 0.6f, 0.2f, 1), "Κονσόλα Raw SQL");
    ImGui::TextColored(ImVec4(1, 0.3f, 0.3f, 1), "\xE2\x9A\xA0 Εκτελείται απευθείας στη βάση δεδομένων - χωρίς δυνατότητα αναίρεσης.");
    ImGui::TextDisabled("Παραδείγματα:");
    struct SqlExample { const char* label; const char* sql; };
    static const SqlExample sqlExamples[] = {
        { "Χρήστες (20)", "SELECT * FROM users LIMIT 20;" },
        { "Εκκρεμείς πληρωμές", "SELECT * FROM payments WHERE status='pending';" },
        { "Πλήθος υπηρεσιών ανά χρήστη",
          "SELECT u.full_name, COUNT(su.service_id) AS service_count "
          "FROM users u JOIN service_users su ON su.user_id = u.id "
          "GROUP BY u.id ORDER BY service_count DESC;" },
        { "Σύνολο πληρωμών ανά χρήστη",
          "SELECT u.full_name, SUM(p.amount_paid) AS total_paid "
          "FROM users u JOIN payments p ON p.user_id = u.id "
          "GROUP BY u.id ORDER BY total_paid DESC;" },
    };
    for (auto& ex : sqlExamples) {
        if (ImGui::SmallButton(ex.label)) {
            std::snprintf(g_sqlInput, sizeof(g_sqlInput), "%s", ex.sql);
        }
        ImGui::SameLine();
    }
    ImGui::NewLine();
    UiInputTextMultiline("##sql", g_sqlInput, sizeof(g_sqlInput), ImVec2(-1, 100));
    if (ImGui::Button("Εκτέλεση SQL")) {
        // Only a leading SELECT runs immediately; anything else (INSERT/UPDATE/
        // DELETE/DROP/ALTER/etc.) modifies the DB and gets a confirm first.
        std::string q = g_sqlInput;
        size_t start = q.find_first_not_of(" \t\r\n");
        std::string trimmed = (start == std::string::npos) ? "" : q.substr(start);
        std::string upperHead = trimmed.substr(0, 6);
        for (auto& c : upperHead) c = (char)toupper((unsigned char)c);
        bool isSelect = upperHead == "SELECT";
        auto runQuery = [q]() {
            g_sqlError.clear();
            bool ok = g_app.conn->executeRawQuery(q, g_sqlCols, g_sqlRows, g_sqlError);
            g_sqlRan = true;
            if (ok) { g_app.reloadAll(); }
        };
        if (isSelect) {
            runQuery();
        } else {
            RequestConfirm("Αυτή η εντολή θα τροποποιήσει τη βάση δεδομένων - είστε σίγουροι;",
                            { {"SQL", "-", trimmed} }, runQuery);
        }
    }
    if (g_sqlRan) {
        if (!g_sqlError.empty()) {
            ImGui::TextColored(ImVec4(1, 0.3f, 0.3f, 1), "Σφάλμα SQLite: %s", g_sqlError.c_str());
        } else if (!g_sqlCols.empty()) {
            ImGui::Text("%zu σειρές", g_sqlRows.size());
            static ListView sg; static std::string colsKey; static std::vector<ListColDef> cdefs;
            {   std::string k; for (auto& c : g_sqlCols) k += c + "|";
                if (k != colsKey) { colsKey = k; sg = ListView{}; cdefs.clear(); for (auto& c : g_sqlCols) cdefs.push_back({ c.c_str(), ImGuiTableColumnFlags_WidthFixed, 0.0f, true }); } }
            auto text = [](const std::vector<std::string>& r, int c) -> std::string { return c < (int)r.size() ? r[c] : std::string(); };
            ImGui::BeginChild("##sqlresc", ImVec2(0, 260));
            DrawMiniList("sql_results", sg, cdefs.data(), (int)cdefs.size(), g_sqlRows, text, [&](const std::vector<std::string>& r, int c) { CellText(text(r, c).c_str()); }, [](const std::vector<std::string>&) {});
            ImGui::EndChild();
        }
    }
}