// Ιστορικό & Ανάλυση: the cube (clients × services × time).
#include "Ui.h"
// =====================================================================================================
// ΙΣΤΟΡΙΚΟ & ΑΝΑΛΥΣΗ -- the cube. Clients x services x time, what we charged our own clients.
//   Top 60%: clients controls (15%) | two particle cubes, money and quantity (70%) | services controls (15%).
//   Bottom 40%: the face of the cube we chose, as two tables (money, quantity) with a sums row and column.
// The cube shows only colour (a thermogram, coloured by the database's heat()); the numbers are in the tables.
// Axes: 0 = clients (x), 1 = services (y), 2 = time (z, towards the viewer at the start).
// =====================================================================================================
namespace hcube {
static std::string from, to;
static int unit = 0;                                  // 0 day (default), 1 week, 2 month, 3 quarter, 4 year
static DataConn::CubeData data;
static std::string loadedFrom, loadedTo; static int loadedUnit = -1; static long long loadedVer = -1;
static int userKey = 1, svcKey = 1;      // bitmasks of the attributes shown as the name (bit 0 = name), joined with " - "                   // how they are named in the cube and tables
static std::set<int> userOn, svcOn; static bool selInit = false;
static char userFind[64] = "", svcFind[64] = "";
// the three subtabs: what runs on the second axis. Each keeps its own selection, focus and naming.
static int mode = 0, loadedMode = -1;                 // 0 services, 1 packages, 2 contracts
// 0-2 clients × services / packages / contracts; 3-5 partners × services / packages / contracts (what they cost us: 1 direct cost,
// 2 εκκαθάριση, both); 6-8 managed buildings × common costs / money into the reserve / money taken from it
static int srcMask[9] = { 7, 3, 1, 3, 3, 3, 1, 1, 1 }, loadedSrc = -1;
static int DbMode(int m) { return m < 3 ? m : m < 6 ? 10 + m - 3 : 20 + m - 6; }  // where the charges come from: services 1 on their own, 2 in packages, 4 contracts; packages 1 sold, 2 as contracts
static std::string rangeF, rangeT; static bool rangeInit = false;      // the period as picked (empty = all)
static const char* kModeTab[] = { "Υπηρεσίες", "Πακέτα υπηρεσιών", "Συμβάσεις", "Συνεργάτες × Υπηρεσίες", "Συνεργάτες × Πακέτα", "Συνεργάτες × Συμβάσεις",
                                  "Πολυκατοικίες × Κοινά έξοδα", "Πολυκατοικίες × Αποθεματικό (μπήκαν)", "Πολυκατοικίες × Αποθεματικό (χρησιμοποιήθηκε)" };
static const char* kModeAxis[] = { "Υπηρεσίες", "Πακέτα", "Συμβάσεις", "Υπηρεσίες", "Πακέτα", "Συμβάσεις", "Κοινά έξοδα", "Είδος εισόδου", "Πού πήγαν" };
static const char* kModeOne[] = { "Η υπηρεσία", "Το πακέτο", "Η σύμβαση", "Η υπηρεσία", "Το πακέτο", "Η σύμβαση", "Το έξοδο", "Το είδος", "Ο αποδέκτης" };
static const char* kQtyWord[] = { "χρεώσεις", "πακέτα", "συμβάσεις", "κόστη", "κόστη", "κόστη", "αιτίες", "κινήσεις", "κινήσεις" };
static const char* kRowName[] = { "Πελάτες", "Πελάτες", "Πελάτες", "Συνεργάτες", "Συνεργάτες", "Συνεργάτες", "Πολυκατοικίες", "Πολυκατοικίες", "Πολυκατοικίες" };
// Αντίστροφη όψη: the cube and the tables light up what does NOT sell (nothing sold = hottest, the best seller = coldest)
static bool inverse = false; static float leverT = 0.0f;
static const char* kUnits[] = { "Ημέρα", "Εβδομάδα", "Μήνας", "Τρίμηνο", "Έτος" };
static const char* kAxisName[] = { "Πελάτες", "Υπηρεσίες", "Χρόνος" };
// data axis -> space: clients run top to bottom (y), services left to right (x), time from far to near (z).
// So the front face reads like the Excel sheet: clients down, services across, every day stacked behind.
static const int kDim[3] = { 1, 0, 2 };
static const float kDir[3] = { -1.0f, 1.0f, 1.0f };

static std::string DateMinusDays(int days) {
    std::time_t t = std::time(nullptr) - (std::time_t)days * 86400; std::tm tmv{}; localtime_s(&tmv, &t);
    char b[16]; std::strftime(b, sizeof b, "%Y-%m-%d", &tmv); return b;
}
static std::string KeyText(const DataConn::CubeKey& k, int mask) {
    if (mask <= 0) mask = 1;
    const std::string* f[7] = { &k.name, &k.code, &k.special, &k.address, &k.area, &k.postal, &k.phone };
    std::string out; for (int i = 0; i < 7; i++) if (((mask >> i) & 1) && !f[i]->empty()) out += (out.empty() ? "" : " - ") + *f[i];
    return out.empty() ? k.name : out;
}
static float Ease(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }      // smootherstep: starts and stops without a jolt
static float EaseOutQuint(float x) { x = std::clamp(x, 0.0f, 1.0f); const float u = 1.0f - x; return 1.0f - u * u * u * u * u; }
// frame-rate independent approach of `v` to `target` (k: how quickly, per second)
static float Approach(float v, float target, float k, float dt) { return target + (v - target) * std::exp(-k * dt); }
static float EaseOutBack(float x) { x = std::clamp(x, 0.0f, 1.0f); const float c1 = 1.70158f, c3 = c1 + 1.0f; return 1.0f + c3 * (x - 1) * (x - 1) * (x - 1) + c1 * (x - 1) * (x - 1); }
static float EaseOutCubic(float x) { x = std::clamp(x, 0.0f, 1.0f); return 1.0f - (1 - x) * (1 - x) * (1 - x); }
static unsigned Hash(unsigned x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
static unsigned WithAlpha(unsigned col, float a) { return (col & 0x00ffffffu) | ((unsigned)std::clamp(a * 255.0f, 0.0f, 255.0f) << 24); }
static unsigned Shade(unsigned col, float k, float a) {
    const unsigned r = (unsigned)std::min(255.0f, (col & 255) * k), g = (unsigned)std::min(255.0f, ((col >> 8) & 255) * k), b = (unsigned)std::min(255.0f, ((col >> 16) & 255) * k);
    return r | (g << 8) | (b << 16) | ((unsigned)std::clamp(a * 255.0f, 0.0f, 255.0f) << 24);
}

// ---- rotation: a free trackball (no angles that can lock), eased with quaternions -------------------
struct M3 { float m[3][3]; };
static M3 Mul(const M3& a, const M3& b) { M3 r{}; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { float s = 0; for (int k = 0; k < 3; k++) s += a.m[i][k] * b.m[k][j]; r.m[i][j] = s; } return r; }
static M3 RotX(float t) { const float c = std::cos(t), s = std::sin(t); return M3{ { {1, 0, 0}, {0, c, -s}, {0, s, c} } }; }
static M3 RotY(float t) { const float c = std::cos(t), s = std::sin(t); return M3{ { {c, 0, s}, {0, 1, 0}, {-s, 0, c} } }; }
static void Ortho(M3& r) {
    auto nrm = [](float* v) { const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-6f) for (int i = 0; i < 3; i++) v[i] /= l; };
    nrm(r.m[0]); const float d = r.m[1][0] * r.m[0][0] + r.m[1][1] * r.m[0][1] + r.m[1][2] * r.m[0][2];
    for (int i = 0; i < 3; i++) r.m[1][i] -= d * r.m[0][i];
    nrm(r.m[1]);
    r.m[2][0] = r.m[0][1] * r.m[1][2] - r.m[0][2] * r.m[1][1]; r.m[2][1] = r.m[0][2] * r.m[1][0] - r.m[0][0] * r.m[1][2]; r.m[2][2] = r.m[0][0] * r.m[1][1] - r.m[0][1] * r.m[1][0];
}
// the side-diagonal tilt: the axis across comes toward us on the right, the depth runs away a little to the right, up stays up,
// looked at a little from above (also the starting view)
static M3 Iso() { return Mul(RotX(0.42f), RotY(-0.50f)); }
struct Qt { float w, x, y, z; };
static Qt ToQ(const M3& r) {
    const auto& m = r.m; Qt q; const float tr = m[0][0] + m[1][1] + m[2][2];
    if (tr > 0) { const float s = std::sqrt(tr + 1.0f) * 2; q.w = 0.25f * s; q.x = (m[2][1] - m[1][2]) / s; q.y = (m[0][2] - m[2][0]) / s; q.z = (m[1][0] - m[0][1]) / s; }
    else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) { const float s = std::sqrt(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2; q.w = (m[2][1] - m[1][2]) / s; q.x = 0.25f * s; q.y = (m[0][1] + m[1][0]) / s; q.z = (m[0][2] + m[2][0]) / s; }
    else if (m[1][1] > m[2][2]) { const float s = std::sqrt(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2; q.w = (m[0][2] - m[2][0]) / s; q.x = (m[0][1] + m[1][0]) / s; q.y = 0.25f * s; q.z = (m[1][2] + m[2][1]) / s; }
    else { const float s = std::sqrt(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2; q.w = (m[1][0] - m[0][1]) / s; q.x = (m[0][2] + m[2][0]) / s; q.y = (m[1][2] + m[2][1]) / s; q.z = 0.25f * s; }
    return q;
}
static M3 FromQ(Qt q) {
    const float n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z); q.w /= n; q.x /= n; q.y /= n; q.z /= n;
    return M3{ { { 1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y - q.z * q.w), 2 * (q.x * q.z + q.y * q.w) },
                 { 2 * (q.x * q.y + q.z * q.w), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z - q.x * q.w) },
                 { 2 * (q.x * q.z - q.y * q.w), 2 * (q.y * q.z + q.x * q.w), 1 - 2 * (q.x * q.x + q.y * q.y) } } };
}
static Qt Slerp(Qt a, Qt b, float t) {
    float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = { -b.w, -b.x, -b.y, -b.z }; d = -d; }
    if (d > 0.9995f) return { a.w + (b.w - a.w) * t, a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
    const float th = std::acos(d), s = std::sin(th), ka = std::sin((1 - t) * th) / s, kb = std::sin(t * th) / s;
    return { a.w * ka + b.w * kb, a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb };
}
static M3 R = Iso();
static Qt easeA, easeB; static float easeT = 1.0f, easeDur = 0.4f; static int afterEase = 0;   // 1: then show the picked slice
static void EaseTo(const M3& t, float dur) { easeA = ToQ(R); easeB = ToQ(t); easeT = 0; easeDur = dur; }
// the nearest square-on view: every view axis lines up with one cube axis (one of the 24 turns of a cube)
static M3 SnapNearest(const M3& r) {
    static const int P[6][3] = { {0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0} };
    int best = 0; float bs = -1;
    for (int k = 0; k < 6; k++) { float s = 0; for (int i = 0; i < 3; i++) s += std::fabs(r.m[i][P[k][i]]); if (s > bs) { bs = s; best = k; } }
    M3 o{}; for (int i = 0; i < 3; i++) o.m[i][P[best][i]] = r.m[i][P[best][i]] >= 0 ? 1.0f : -1.0f;
    Ortho(o);                                        // row 2 = row 0 x row 1: always a proper turn
    return o;
}
// where the cube rests after a turn: the nearest square-on view tilted to a diagonal (a corner toward us), so the depth axis
// is always seen as depth; of the four tilts, the one nearest to how it was let go
static M3 SnapDiagonal(const M3& r) {
    // whichever axes ended up as depth, across and up stay so; the cube then rests on the same side-diagonal every time
    M3 d = Mul(Iso(), SnapNearest(r)); Ortho(d); return d;

    const M3 s = SnapNearest(r); M3 best = s; float bs = -1e9f;
    for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) {
        const M3 c = Mul(Mul(RotX(0.40f * sx), RotY(0.65f * sy)), s);
        float t = 0; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t += c.m[i][j] * r.m[i][j];
        if (t > bs) { bs = t; best = c; } }
    Ortho(best); return best;
}
// the data axis pointing at the viewer most, how much, and from which side
static int DepthAx(const M3& r, float* align = nullptr, float* nearS = nullptr) {
    int b = 0; for (int ax = 1; ax < 3; ax++) if (std::fabs(r.m[2][kDim[ax]]) > std::fabs(r.m[2][kDim[b]])) b = ax;
    if (align) *align = std::fabs(r.m[2][kDim[b]]); if (nearS) *nearS = r.m[2][kDim[b]] >= 0 ? 1.0f : -1.0f;
    return b;
}
// the two other axes as the table will show them: the one lying more across the screen becomes the columns
static void ScreenFace(const M3& r, int depth, int& rowAx, int& colAx) {
    int o[2], n = 0; for (int ax = 0; ax < 3; ax++) if (ax != depth) o[n++] = ax;
    if (std::fabs(r.m[0][kDim[o[0]]]) >= std::fabs(r.m[0][kDim[o[1]]])) { colAx = o[0]; rowAx = o[1]; } else { colAx = o[1]; rowAx = o[0]; }
}
static void DefaultFace(int depth, int& rowAx, int& colAx) { if (depth == 2) { rowAx = 0; colAx = 1; } else if (depth == 1) { rowAx = 0; colAx = 2; } else { rowAx = 1; colAx = 2; } }

// ---- state of the screen --------------------------------------------------------------------------
static int tableDepth = 2, tableRowAx = 0, tableColAx = 1, tableSlice = -1;
static bool cubeQty = false;                          // the one cube shows quantity instead of money
static int layer = 0;                                 // the layer Προβολή shows, along the current depth axis
static bool layerHot = false;                         // the slider is being used: that layer is lit, the rest dimmed
static int pendingDepth = 2;                          // the face picked in the Πλευρά list: the cube turns to it, then flattens
static int focusAx = -1, focusId = -1;                // a client (0) or service (1) picked in the side lists
// animation: 0 none, 1 slices collapse, 2 cells fly into the tables, 3 the cube comes back
static int anim = 0; static float animT = 0; static int animDepth = 2, animRowAx = 0, animColAx = 1, animSlice = -1; static float animNear = 1;
static ImVec2 lowerMin, lowerMax;
static double testFlatAt = 0; static int testMode = 0;  // tests only
struct ModeState { std::set<int> userOn, svcOn, svcBeforeInverse; bool selInit = false, inverse = false, hadBefore = false; int focusAx = -1, focusId = -1, svcKey = 0, tableSlice = -1; };
static ModeState modeState[9];
static void SwitchMode(int to) {
    if (to == mode) return;
    ModeState& o = modeState[mode];
    o.userOn = userOn; o.svcOn = svcOn; o.selInit = selInit; o.inverse = inverse; o.focusAx = focusAx; o.focusId = focusId; o.tableSlice = tableSlice;
    const ModeState& n = modeState[to];
    userOn = n.userOn; svcOn = n.svcOn; selInit = n.selInit; inverse = n.inverse; focusAx = n.focusAx; focusId = n.focusId; tableSlice = n.tableSlice;
    mode = to; kAxisName[0] = kRowName[to]; kAxisName[1] = kModeAxis[to]; leverT = inverse ? 1.0f : 0.0f; svcFind[0] = 0;
}

// ---- the data on the axes -------------------------------------------------------------------------
struct Axes { std::vector<const DataConn::CubeKey*> u, s; std::unordered_map<int, int> ui, si; int n[3] = { 0, 0, 0 }; };
static Axes BuildAxes() {
    Axes a;
    for (auto& k : data.users) if (userOn.count(k.id)) { a.ui[k.id] = (int)a.u.size(); a.u.push_back(&k); }
    for (auto& k : data.services) if (svcOn.count(k.id)) { a.si[k.id] = (int)a.s.size(); a.s.push_back(&k); }
    a.n[0] = (int)a.u.size(); a.n[1] = (int)a.s.size(); a.n[2] = (int)data.buckets.size();
    return a;
}
static bool CellIdx(const Axes& a, const DataConn::CubeCell& c, int idx[3]) {
    auto i = a.ui.find(c.user_id); if (i == a.ui.end()) return false;
    auto j = a.si.find(c.service_id); if (j == a.si.end()) return false;
    idx[0] = i->second; idx[1] = j->second; idx[2] = c.t; return true;
}
static std::string AxisLabel(const Axes& a, int ax, int i) {
    if (ax == 0) return KeyText(*a.u[i], userKey);
    if (ax == 1) return KeyText(*a.s[i], svcKey);
    return data.buckets[i];
}
static int FocusPos(const Axes& a) {
    if (focusAx == 0) { auto it = a.ui.find(focusId); return it == a.ui.end() ? -1 : it->second; }
    if (focusAx == 1) { auto it = a.si.find(focusId); return it == a.si.end() ? -1 : it->second; }
    return -1;
}

// ---- a flattened face: rows x columns, the depth axis added up (or one layer of it) ---------------
struct Face {
    int depth = 2, rowAx = 0, colAx = 1, slice = -1, R = 0, C = 0;
    std::vector<double> m, rsm, csm; std::vector<int> q, rsq, csq;
    std::vector<unsigned> hm, hq, hrm, hcm, hrq, hcq; double allM = 0; long long allQ = 0;
};
// midpoint rank of ties among the non-zero values; reversed view: nothing sold = 1 (red), the rest 0.05..0.9 the other way round
static double InvPos(double r) { return 0.05 + 0.85 * (1.0 - r); }
template <class T> static void RankHeat(const std::vector<T>& v, std::vector<unsigned>& out) {
    std::vector<T> nz; for (T x : v) if (x != 0) nz.push_back(x);
    std::sort(nz.begin(), nz.end()); out.assign(v.size(), 0);
    for (size_t i = 0; i < v.size(); i++) {
        if (v[i] == 0) { if (inverse) out[i] = DataConn::Heat(1.0); continue; }
        const size_t lo = std::lower_bound(nz.begin(), nz.end(), v[i]) - nz.begin(), le = std::upper_bound(nz.begin(), nz.end(), v[i]) - nz.begin();
        const double r = nz.size() == 1 ? 0.5 : ((double)lo + (double)le - 1.0) / (2.0 * (double)(nz.size() - 1));
        out[i] = DataConn::Heat(inverse ? InvPos(r) : r);
    }
}
static Face BuildFace(const Axes& a, int depth, int rowAx, int colAx, int slice, const std::vector<char>* only = nullptr) {
    Face f; f.depth = depth; f.rowAx = rowAx; f.colAx = colAx; f.slice = slice; f.R = a.n[rowAx]; f.C = a.n[colAx];
    f.m.assign((size_t)f.R * f.C, 0.0); f.q.assign((size_t)f.R * f.C, 0);
    int idx[3];
    for (auto& c : data.cells) {
        if (!CellIdx(a, c, idx)) continue;
        if (slice >= 0 && idx[depth] != slice) continue;
        if (only && !(*only)[idx[depth]]) continue;
        const size_t k = (size_t)idx[rowAx] * f.C + idx[colAx];
        f.m[k] += c.money; f.q[k] += c.qty;
    }
    f.rsm.assign(f.R, 0.0); f.csm.assign(f.C, 0.0); f.rsq.assign(f.R, 0); f.csq.assign(f.C, 0);
    for (int r = 0; r < f.R; r++) for (int c = 0; c < f.C; c++) {
        const size_t k = (size_t)r * f.C + c; f.m[k] = RoundMoney(f.m[k]);
        f.rsm[r] += f.m[k]; f.csm[c] += f.m[k]; f.rsq[r] += f.q[k]; f.csq[c] += f.q[k]; f.allM += f.m[k]; f.allQ += f.q[k];
    }
    for (auto& x : f.rsm) x = RoundMoney(x); for (auto& x : f.csm) x = RoundMoney(x); f.allM = RoundMoney(f.allM);
    RankHeat(f.m, f.hm); RankHeat(f.q, f.hq); RankHeat(f.rsm, f.hrm); RankHeat(f.csm, f.hcm); RankHeat(f.rsq, f.hrq); RankHeat(f.csq, f.hcq);
    return f;
}

// ---- projection ---------------------------------------------------------------------------------
struct Proj { ImVec2 c; float scale; M3 r; };
static Proj MakeProj(ImVec2 mn, ImVec2 mx) {
    Proj p; p.c = ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f + 12.0f); p.scale = std::min(mx.x - mn.x, mx.y - mn.y - 40.0f) * 0.25f; p.r = R; return p;
}
static ImVec2 Project(const Proj& p, const float s[3], float* zOut = nullptr, float dz = 0) {
    float v[3]; for (int i = 0; i < 3; i++) v[i] = p.r.m[i][0] * s[0] + p.r.m[i][1] * s[1] + p.r.m[i][2] * s[2];
    v[2] += dz;
    const float persp = 4.8f / (4.8f - v[2]);
    if (zOut) *zOut = v[2];
    return ImVec2(p.c.x + v[0] * p.scale * persp, p.c.y - v[1] * p.scale * persp);
}
static float CellCoord(int i, int n) { return n <= 0 ? 0.0f : -1.0f + (i + 0.5f) * 2.0f / n; }

// ---- slices -------------------------------------------------------------------------------------
// A stack of slices along whichever axis faces the viewer most. They part with a gap; while two axes face the
// viewer about equally the gaps close (it is not clear which slices we look at), and as a side comes round
// they open again for that axis, and the view settles square on it when let go.
static const int kMaxSlabs = 24;
static int Slabs(int n) { return std::max(1, std::min(n, kMaxSlabs)); }
static int SlabOf(int idx, int n) { return n <= 0 ? 0 : (int)((long long)idx * Slabs(n) / n); }
static void SliceWeights(const M3& r, float w[3]) {
    int b = DepthAx(r); float second = 0;
    for (int ax = 0; ax < 3; ax++) if (ax != b) second = std::max(second, std::fabs(r.m[2][kDim[ax]]));
    w[0] = w[1] = w[2] = 0; w[b] = Ease((std::fabs(r.m[2][kDim[b]]) - second) / 0.45f);
}
// collapse timing: the far slices leave first, the near ones last
static const float kLeave = 0.55f, kMove = 0.40f;
static float SlabLocal(int slab, int S, float T) {
    const float cs = kDir[animDepth] * (-1.0f + (slab + 0.5f) * 2.0f / S);
    const float u = S > 1 ? ((cs * animNear) * S / (S - 1) + 1.0f) * 0.5f : 0.0f;     // 0 far .. 1 near
    return std::clamp((T - kLeave * std::clamp(u, 0.0f, 1.0f)) / kMove, 0.0f, 1.0f);
}

// ---- what the particles are drawn from --------------------------------------------------------------
// Normal view: one blob per cell with activity. Reversed view: one blob per slab cell (at most 24 x 24 x 24) of the whole grid,
// empty ones included -- that is where the colour is. lo..hi: the data positions a blob covers on each axis.
struct Blob { float base[3], half[3]; int lo[3], hi[3]; unsigned colM = 0, colQ = 0; float rM = 0, rQ = 0; };
static void BuildBlobs(const Axes& a, std::vector<Blob>& out) {
    out.clear(); int idx[3];
    if (!inverse) {      // colour and amount both come ready from the database (its rank of the cell): one pass, no sorting here
        out.reserve(data.cells.size());
        for (const auto& c : data.cells) {
            if (!CellIdx(a, c, idx)) continue;
            Blob b; for (int ax = 0; ax < 3; ax++) { b.base[ax] = CellCoord(idx[ax], a.n[ax]); b.half[ax] = a.n[ax] ? 0.9f / a.n[ax] : 0.0f; b.lo[ax] = b.hi[ax] = idx[ax]; }
            b.colM = c.heat_money; b.colQ = c.heat_qty; b.rM = 0.15f + 0.85f * c.rank_money; b.rQ = 0.15f + 0.85f * c.rank_qty; out.push_back(b);
        }
        return;
    }
    // Reversed: an empty cell glows as much as its service (or client) failed to sell over the whole period -- a service that
    // never sold is a solid red slice, an empty day of a best seller hardly shows; a cell that did sell is a few cold points.
    const int S[3] = { Slabs(a.n[0]), Slabs(a.n[1]), Slabs(a.n[2]) };
    const size_t N = (size_t)S[0] * S[1] * S[2];
    std::vector<double> m(N, 0.0), q(N, 0.0), mU(S[0], 0.0), qU(S[0], 0.0), mS(S[1], 0.0), qS(S[1], 0.0);
    for (auto& c : data.cells) if (CellIdx(a, c, idx)) {
        const int u = SlabOf(idx[0], a.n[0]), sv = SlabOf(idx[1], a.n[1]);
        const size_t k = ((size_t)u * S[1] + sv) * S[2] + SlabOf(idx[2], a.n[2]);
        m[k] += c.money; q[k] += c.qty; mU[u] += c.money; qU[u] += c.qty; mS[sv] += c.money; qS[sv] += c.qty;
    }
    auto inv = [](const std::vector<double>& v, std::vector<float>& r) {           // 1 = nothing at all, then 0.05..0.9 the less the hotter
        std::vector<double> nz; for (double x : v) if (x > 0) nz.push_back(x);
        std::sort(nz.begin(), nz.end()); r.assign(v.size(), 1.0f);
        for (size_t i = 0; i < v.size(); i++) if (v[i] > 0) {
            const size_t lo = std::lower_bound(nz.begin(), nz.end(), v[i]) - nz.begin(), le = std::upper_bound(nz.begin(), nz.end(), v[i]) - nz.begin();
            r[i] = (float)InvPos(nz.size() == 1 ? 0.5 : ((double)lo + (double)le - 1.0) / (2.0 * (double)(nz.size() - 1)));
        }
    };
    std::vector<float> rm, rq, rmU, rqU, rmS, rqS; inv(m, rm); inv(q, rq); inv(mU, rmU); inv(qU, rqU); inv(mS, rmS); inv(qS, rqS);
    out.reserve(N);
    for (int s0 = 0; s0 < S[0]; s0++) for (int s1 = 0; s1 < S[1]; s1++) for (int s2 = 0; s2 < S[2]; s2++) {
        const size_t k = ((size_t)s0 * S[1] + s1) * S[2] + s2; const int sv[3] = { s0, s1, s2 };
        Blob b;
        for (int ax = 0; ax < 3; ax++) { b.base[ax] = -1.0f + (sv[ax] + 0.5f) * 2.0f / S[ax]; b.half[ax] = 0.9f / S[ax]; b.lo[ax] = (sv[ax] * a.n[ax] + S[ax] - 1) / S[ax]; b.hi[ax] = ((sv[ax] + 1) * a.n[ax] + S[ax] - 1) / S[ax] - 1; }
        auto pick = [](double v, float cellR, float rowR, float colR, float& r, unsigned& col) {
            if (v > 0) { r = 0.10f; col = DataConn::Heat(cellR); }                 // it sold here: a few points, cold for a big sale
            else { r = std::max(rowR, colR); r = r * r; col = DataConn::Heat(std::max(rowR, colR)); }
        };
        pick(m[k], rm[k], rmU[s0], rmS[s1], b.rM, b.colM);
        pick(q[k], rq[k], rqU[s0], rqS[s1], b.rQ, b.colQ);
        out.push_back(b);
    }
}

static void PlaneQuad(const Proj& p, int dim, float at, ImVec2 out[4]) {
    const int o1 = (dim + 1) % 3, o2 = (dim + 2) % 3; const float u[4] = { -1, 1, 1, -1 }, v[4] = { -1, -1, 1, 1 };
    for (int k = 0; k < 4; k++) { float s[3]; s[dim] = at; s[o1] = u[k]; s[o2] = v[k]; out[k] = Project(p, s); }
}
static void DrawSliceFrames(ImDrawList* dl, const Proj& p, const Axes& a, const float w[3], float alpha, int focusPos) {
    for (int ax = 0; ax < 3; ax++) {
        if (w[ax] < 0.03f || alpha <= 0.01f) continue;
        const int S = Slabs(a.n[ax]);
        for (int sI = 0; sI < S; sI++) {
            ImVec2 q[4]; PlaneQuad(p, kDim[ax], kDir[ax] * (-1.0f + (sI + 0.5f) * 2.0f / S), q);
            dl->AddQuadFilled(q[0], q[1], q[2], q[3], IM_COL32(110, 140, 200, (int)(9 * w[ax] * alpha)));
            dl->AddQuad(q[0], q[1], q[2], q[3], IM_COL32(140, 170, 220, (int)(38 * w[ax] * alpha)), 1.0f);
        }
    }
    if (focusAx >= 0 && focusPos >= 0) {                         // the picked client / service: its own slice, lit
        ImVec2 q[4]; PlaneQuad(p, kDim[focusAx], kDir[focusAx] * CellCoord(focusPos, a.n[focusAx]), q);
        dl->AddQuadFilled(q[0], q[1], q[2], q[3], IM_COL32(255, 220, 140, (int)(22 * alpha)));
        dl->AddQuad(q[0], q[1], q[2], q[3], IM_COL32(255, 220, 140, (int)(170 * alpha)), 1.5f);
    }
}
// the three axes: three real vectors standing next to the cube (off its lowest corner), each exactly as long as the cube is along it, with a tick per
// step of that axis, its name and size in the middle and the first / last entry at its two ends. They turn with the cube in the same projection.
static void DrawAxes(ImDrawList* dl, const Proj& p, const Axes& a, float alpha) {
    static const ImU32 cols[3] = { IM_COL32(110, 175, 255, 255), IM_COL32(255, 175, 90, 255), IM_COL32(120, 220, 140, 255) };
    float best[3] = { 0, 0, 0 }; float by = -1e9f;
    for (int k = 0; k < 8; k++) { float s[3] = { (k & 1) ? 1.f : -1.f, (k & 2) ? 1.f : -1.f, (k & 4) ? 1.f : -1.f }; const ImVec2 sp = Project(p, s); const float sc = sp.y - sp.x * 0.8f;   // the bottom-left corner on screen
        if (sc > by) { by = sc; best[0] = s[0]; best[1] = s[1]; best[2] = s[2]; } }
    const float off = 1.16f;                                  // the axes stand a little outside the cube
    float org[3] = { best[0] * off, best[1] * off, best[2] * off };
    const float zero[3] = { 0, 0, 0 }; const ImVec2 cen = Project(p, zero);
    const ImVec2 cmn = dl->GetClipRectMin(), cmx = dl->GetClipRectMax();
    for (int ax = 0; ax < 3; ax++) {
        const int d = kDim[ax];
        // the axis grows towards later days / further down the list: from the corner along +kDir (screen-space sign flipped by kDir)
        const float sgn = best[d] > 0 ? -1.0f : 1.0f;      // along the cube's own edge, away from the corner      // towards the cube's far side along this axis
        float e[3] = { org[0], org[1], org[2] }; e[d] = org[d] + sgn * 2.0f;      // exactly the cube's length along this axis
        const bool grows = sgn * kDir[ax] > 0;                    // does the data index grow along s0 -> e?
        const ImVec2 s0 = Project(p, org), s1 = Project(p, e);
        const ImU32 c = WithAlpha(cols[ax], 0.95f * alpha), cd = WithAlpha(cols[ax], 0.55f * alpha);
        dl->AddLine(s0, s1, c, 2.4f);
        // ticks: one per entry (at most 40)
        const int n = a.n[ax]; const int nt = std::min(n, 40);
        for (int i = 0; i <= nt && nt > 0; i++) {
            float q[3] = { org[0], org[1], org[2] }; q[d] = org[d] + sgn * 2.0f * (float)i / (float)nt;
            const ImVec2 sp = Project(p, q); ImVec2 nrm(-(s1.y - s0.y), s1.x - s0.x); const float nl = std::max(1.0f, std::sqrt(nrm.x * nrm.x + nrm.y * nrm.y)); nrm.x /= nl; nrm.y /= nl;
            const float tl = (i == 0 || i == nt) ? 6.0f : 3.0f;
            dl->AddLine(ImVec2(sp.x - nrm.x * tl, sp.y - nrm.y * tl), ImVec2(sp.x + nrm.x * tl, sp.y + nrm.y * tl), cd, 1.2f);
        }
        // the arrow head at the end where the data grows
        const ImVec2 from = grows ? s0 : s1, tip = grows ? s1 : s0;
        ImVec2 dir(tip.x - from.x, tip.y - from.y); const float l = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (l > 16) { dir.x /= l; dir.y /= l; const ImVec2 nrm(-dir.y, dir.x);
            dl->AddTriangleFilled(ImVec2(tip.x + dir.x * 7, tip.y + dir.y * 7), ImVec2(tip.x - nrm.x * 5, tip.y - nrm.y * 5), ImVec2(tip.x + nrm.x * 5, tip.y + nrm.y * 5), c); }
        // the name and size in the middle (outside the cube), the first and last entry at the ends
        // the label sits on its own small dark card with a border in the axis' colour: readable over the dots and the lines
        auto put = [&](ImVec2 at, const std::string& s, ImU32 col, bool centre) {
            ImVec2 out(at.x - cen.x, at.y - cen.y); const float ol = std::max(1.0f, std::sqrt(out.x * out.x + out.y * out.y)); out.x /= ol; out.y /= ol;
            const float fsz = ImGui::GetFontSize() * 1.05f;
            const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fsz, FLT_MAX, 0.0f, s.c_str());
            const float padX = 7.0f, padY = 3.0f;
            ImVec2 q(at.x + out.x * (16 + ts.x * 0.5f) - ts.x * 0.5f, at.y + out.y * (14 + ts.y * 0.5f) - ts.y * 0.5f); (void)centre;
            q.x = std::clamp(q.x, cmn.x + 4 + padX, std::max(cmn.x + 4 + padX, cmx.x - ts.x - 4 - padX)); q.y = std::clamp(q.y, cmn.y + 30, std::max(cmn.y + 30, cmx.y - ts.y - 4 - padY));
            dl->AddRectFilled(ImVec2(q.x - padX, q.y - padY), ImVec2(q.x + ts.x + padX, q.y + ts.y + padY), IM_COL32(14, 17, 26, (int)(215 * alpha)), 6.0f);
            dl->AddRect(ImVec2(q.x - padX, q.y - padY), ImVec2(q.x + ts.x + padX, q.y + ts.y + padY), WithAlpha(col, 0.55f * alpha), 6.0f, 0, 1.2f);
            dl->AddText(ImGui::GetFont(), fsz, q, col, s.c_str()); };
        // name and size, and what it runs from and to (the arrow head is at the later end)
        auto cut = [](std::string s) { if (s.size() > 18) { s.resize(16); s += ".."; } return s; };
        std::string lab = std::string(kAxisName[ax]) + " (" + std::to_string(n) + ")";
        if (n > 0 && ax == 2) lab += "\n1 → " + std::to_string(n);      // only the time axis says its range: the others are named in the panels
        put(ImVec2((s0.x + s1.x) * 0.5f, (s0.y + s1.y) * 0.5f), lab, WithAlpha(cols[ax], alpha), true);
    }
}
// a face cell as a flat quad on the near plane: corners (row lo,col lo) (row lo,col hi) (row hi,col hi) (row hi,col lo)
static void FaceQuad(const Proj& p, const Face& f, int r, int c, float nearS, ImVec2 out[4]) {
    const float r0 = -1.0f + r * 2.0f / f.R, r1 = r0 + 2.0f / f.R, c0 = -1.0f + c * 2.0f / f.C, c1 = c0 + 2.0f / f.C;
    const float rr[4] = { r0, r0, r1, r1 }, cc[4] = { c0, c1, c1, c0 };
    for (int k = 0; k < 4; k++) { float s[3]; s[kDim[f.rowAx]] = kDir[f.rowAx] * rr[k]; s[kDim[f.colAx]] = kDir[f.colAx] * cc[k]; s[kDim[f.depth]] = nearS; out[k] = Project(p, s); }
}

// one cube: glowing particles in slices; colour from the database (heat), density from the cell's rank
#ifdef BM_UI_TEST
struct CubeProf { double draw = 0, build = 0, load = 0, frame = 0; int frames = 0, loads = 0, builds = 0; };
static CubeProf g_cprof;
static double ProfNow() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
#define PROF_BEGIN(v) const double v = ProfNow();
#define PROF_ADD(field, v) g_cprof.field += ProfNow() - v;
#else
#define PROF_BEGIN(v)
#define PROF_ADD(field, v)
#endif
static void DrawCube(ImDrawList* dl, ImVec2 mn, ImVec2 mx, const Axes& a, bool money, const std::vector<Blob>& blobs, const Face* partial) {
    if (inverse) dl->AddRectFilledMultiColor(mn, mx, IM_COL32(34, 22, 30, 255), IM_COL32(34, 22, 30, 255), IM_COL32(16, 10, 14, 255), IM_COL32(16, 10, 14, 255));
    else dl->AddRectFilledMultiColor(mn, mx, IM_COL32(24, 29, 40, 255), IM_COL32(24, 29, 40, 255), IM_COL32(12, 14, 20, 255), IM_COL32(12, 14, 20, 255));
    char title[96]; std::snprintf(title, sizeof title, money ? "%s (€)" : "%s (%s)", money ? (inverse ? "Χρήματα που ΔΕΝ μπήκαν" : "Χρήματα") : (inverse ? "Ποσότητα που ΔΕΝ πουλήθηκε" : "Ποσότητα"), kQtyWord[mode]);
    dl->AddText(ImVec2(mn.x + 10, mn.y + 8), inverse ? IM_COL32(255, 190, 170, 255) : IM_COL32(225, 232, 245, 255), title);
    if (anim == 2) return;                                     // the cells are in the air
    dl->PushClipRect(mn, mx, true);
    const Proj p = MakeProj(mn, mx);
    const int fpos = FocusPos(a);
    float w[3]; SliceWeights(R, w);
    const bool collapsing = anim == 1, rebuilding = anim == 3;
    const float alpha = rebuilding ? Ease(animT * 1.4f) : 1.0f;
    float frameAlpha = alpha;
    if (collapsing) { w[0] = w[1] = w[2] = 0; w[animDepth] = 1.0f - Ease(animT * 2.5f); frameAlpha = 1.0f - Ease((animT - 0.5f) * 3.0f); }
    DrawSliceFrames(dl, p, a, w, frameAlpha, collapsing ? -1 : fpos);
    // the layer the slider picks (for Προβολή): an outline always when square on a side, lit while the slider is used
    float lal = 0, lns = 1; const int ldep = DepthAx(R, &lal, &lns);
    const bool showLayer = !collapsing && !rebuilding && lal > 0.92f && a.n[ldep] > 0 && fpos < 0;
    if (showLayer) {
        const int lS = Slabs(a.n[ldep]), lSl = SlabOf(std::min(layer, a.n[ldep] - 1), a.n[ldep]);
        ImVec2 q[4]; PlaneQuad(p, kDim[ldep], kDir[ldep] * (-1.0f + (lSl + 0.5f) * 2.0f / lS), q);
        dl->AddQuadFilled(q[0], q[1], q[2], q[3], IM_COL32(140, 220, 255, layerHot ? 55 : 14));
        dl->AddQuad(q[0], q[1], q[2], q[3], IM_COL32(140, 220, 255, layerHot ? 220 : 90), layerHot ? 2.0f : 1.0f);
    }
    int visible = 0; float sumR = 0; for (auto& b : blobs) { const float r = money ? b.rM : b.rQ; if (r > 0) { visible++; sumR += r; } }
    const int perMax = std::clamp(visible > 0 ? 11000 / visible : 1, 2, 24);   // a draw list holds 65536 vertices here (OpenGL 3.0)
    const float perR = sumR > 0 ? std::clamp(6000.0f / sumR, 0.02f, 24.0f) : 1.0f;   // reversed view: a budget spread by intensity (measured: ~7 vertices a point)
    const int vtxStop = 60000;                                // never past what one draw list can hold here (OpenGL 3.0: 65536), whatever the data
    const int Sd = Slabs(a.n[animDepth]);
    size_t bi = 0;
    for (auto& b : blobs) {
        const size_t me = bi++;
        if (dl->VtxBuffer.Size > vtxStop) break;
        const float r = money ? b.rM : b.rQ; if (r <= 0) continue;
        float sc[3];                                              // per data axis: the centre of its slice
        for (int ax = 0; ax < 3; ax++) { const int S = Slabs(a.n[ax]); sc[ax] = -1.0f + (SlabOf(b.lo[ax], a.n[ax]) + 0.5f) * 2.0f / S; }
        const unsigned col = money ? b.colM : b.colQ;
        int k;
        if (inverse) { const float e = r * perR; k = (int)e; if ((Hash((unsigned)me * 2246822519u + (money ? 7u : 1u)) & 0xffff) / 65535.0f < e - (float)k) k++; if (k <= 0) continue; }
        else k = 1 + (int)(r * (perMax - 1));
        auto has = [&](int ax, int i) { return i >= b.lo[ax] && i <= b.hi[ax]; };
        float fade = alpha, local = 0, dz = 0;
        if (!collapsing && fpos >= 0 && !has(focusAx, fpos)) fade *= 0.13f;      // the picked slice stands out
        if (showLayer && layerHot && !has(ldep, layer)) fade *= 0.15f;            // the slider's layer stands out
        const bool chosen = animSlice < 0 || has(animDepth, animSlice);
        if (collapsing) {
            local = SlabLocal(SlabOf(b.lo[animDepth], a.n[animDepth]), Sd, animT);
            if (!chosen) { dz = -3.0f * EaseOutCubic(local); fade *= 1.0f - local; }    // Προβολή: the other slices fall away
            else if (local >= 1.0f) continue;                                           // arrived: part of the flat table now
            else fade *= 1.0f - Ease((local - 0.8f) * 5.0f);
        }
        if (rebuilding) { const float lt = std::clamp(animT * 1.6f - 0.6f * (float)SlabOf(b.lo[2], a.n[2]) / Slabs(a.n[2]), 0.0f, 1.0f); dz = -2.5f * (1.0f - EaseOutCubic(lt)); fade *= lt; }
        if (fade <= 0.01f) continue;
        for (int j = 0; j < k; j++) {
            const unsigned h = Hash((unsigned)me * 131u + (unsigned)j * 7919u + (money ? 17u : 3u));
            float dpos[3];
            for (int ax = 0; ax < 3; ax++) {
                float q = b.base[ax] + (((Hash(h + ax * 2654435761u) & 0xffff) / 65535.0f) * 2.0f - 1.0f) * b.half[ax];
                dpos[ax] = sc[ax] + (q - sc[ax]) * (1.0f - 0.6f * w[ax]);            // pulled into its slice: the gaps
            }
            float s[3]; for (int ax = 0; ax < 3; ax++) s[kDim[ax]] = kDir[ax] * dpos[ax];
            if (collapsing && chosen) {
                const float e = Ease(local), dd = kDim[animDepth];
                s[(int)dd] += (animNear - s[(int)dd]) * e;
                const float sq = 1.0f - 0.07f * std::sin(local * 3.14159f);           // pressed like a sheet on the way
                for (int d = 0; d < 3; d++) if (d != (int)dd) s[d] *= sq;
            }
            float z2; const ImVec2 sp = Project(p, s, &z2, dz);
            const float fog = std::clamp(0.55f + 0.45f * (z2 + 1.7f) / 3.4f, 0.4f, 1.0f);
            const float sz = 1.05f + 0.55f * (z2 + 1.2f);            // near dots bigger than far ones (and big enough to see)
            const float A = std::clamp(0.45f + 0.5f * r, 0.0f, 1.0f) * fade;
            if ((j & 3) == 0) { const ImDrawListFlags fl = dl->Flags; dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;          // a soft glow, cheap
                                dl->AddCircleFilled(sp, sz * 3.2f, Shade(col, fog, A * 0.16f), 6); dl->Flags = fl; }
            dl->AddRectFilled(ImVec2(sp.x - sz, sp.y - sz), ImVec2(sp.x + sz, sp.y + sz), Shade(col, fog * 1.1f, A));
        }
    }
    // the flat table builds up on the near plane as the slices arrive (colours re-ranked on the running sums)
    if (collapsing && partial && partial->R > 0 && partial->C > 0) {
        const Face& f = *partial;
        for (int r = 0; r < f.R; r++) for (int cc = 0; cc < f.C; cc++) {
            const size_t kk = (size_t)r * f.C + cc; const unsigned col = money ? f.hm[kk] : f.hq[kk]; if (!col) continue;
            ImVec2 qd[4]; FaceQuad(p, f, r, cc, animNear, qd);
            dl->AddQuadFilled(qd[0], qd[1], qd[2], qd[3], WithAlpha(col, 0.86f));
        }
        ImVec2 fr[4]; PlaneQuad(p, kDim[animDepth], animNear, fr);
        const float pulse = 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 10.0f);
        dl->AddQuad(fr[0], fr[1], fr[2], fr[3], IM_COL32(255, 235, 170, (int)(70 + 100 * pulse)), 2.0f);
        int arrived = 0; for (int sI = 0; sI < Sd; sI++) if (SlabLocal(sI, Sd, animT) >= 1.0f) arrived++;
        char b[128]; std::snprintf(b, sizeof b, animSlice < 0 ? "Ισοπέδωση του άξονα «%s»: %d / %d στρώσεις" : "Προβολή μίας στρώσης του άξονα «%s»: %d / %d", kAxisName[animDepth], arrived, Sd);
        const ImVec2 ts = ImGui::CalcTextSize(b);
        dl->AddText(ImVec2((mn.x + mx.x - ts.x) * 0.5f, mx.y - ts.y - 8), IM_COL32(255, 230, 150, 255), b);
    }
    DrawAxes(dl, p, a, alpha);      // the three axes next to the cube, turning with it
    // what the colours mean: a small bar at the bottom right, smallest -> largest (the same colours as the tables below)
    if (!collapsing) {
        const float bw = 150.0f, bh = 10.0f, fs = ImGui::GetFontSize() * 0.86f;
        const char* lo = inverse ? "μικρό κενό" : "λίγα";
        const char* hi = inverse ? "μεγάλο κενό" : "πολλά";
        const ImVec2 lsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, lo), hsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, hi);
        const ImVec2 b1(mx.x - 14 - hsz.x - 8, mx.y - 12 - bh), b0(b1.x - bw, b1.y);
        dl->AddRectFilled(ImVec2(b0.x - lsz.x - 18, b0.y - 8), ImVec2(mx.x - 6, mx.y - 6), IM_COL32(14, 17, 26, 200), 6.0f);
        for (int i = 0; i < 30; i++) {
            const float x0 = b0.x + bw * i / 30.0f, x1 = b0.x + bw * (i + 1) / 30.0f;
            const unsigned c = DataConn::Heat(inverse ? InvPos(i / 29.0) : i / 29.0);
            dl->AddRectFilled(ImVec2(x0, b0.y), ImVec2(x1 + 0.5f, b0.y + bh), c);
        }
        dl->AddRect(ImVec2(b0.x - 1, b0.y - 1), ImVec2(b0.x + bw + 1, b0.y + bh + 1), IM_COL32(200, 210, 230, 90), 2.0f);
        dl->AddText(ImGui::GetFont(), fs, ImVec2(b0.x - lsz.x - 8, b0.y + bh * 0.5f - lsz.y * 0.5f), IM_COL32(205, 214, 230, 255), lo);
        dl->AddText(ImGui::GetFont(), fs, ImVec2(b0.x + bw + 8, b0.y + bh * 0.5f - hsz.y * 0.5f), IM_COL32(205, 214, 230, 255), hi);
    }
    dl->PopClipRect();
}

// ---- the tables: a scrolling grid, with the row labels, column headers and both sums held outside it ----
struct TableGeo { bool ok = false; float x0 = 0, cw = 0, y0 = 0, rh = 0; ImVec2 cmin, cmax; };
static TableGeo tgeo[2];
static std::string Num(double v, bool money) {
    if (!money) return std::to_string((long long)std::llround(v));
    long long c = ToCents(v); const bool neg = c < 0; if (neg) c = -c;
    const std::string whole = std::to_string(c / 100); std::string g;
    for (size_t i = 0; i < whole.size(); i++) { if (i && (whole.size() - i) % 3 == 0) g += '.'; g += whole[i]; }
    if (c % 100) { char b[8]; std::snprintf(b, sizeof b, ",%02lld", c % 100); g += b; }
    return (neg ? "-" : "") + g;
}
static void CellBox(ImDrawList* dl, ImVec2 a, ImVec2 b, unsigned heat, const std::string& txt, bool right, ImU32 emptyBg, float bgAlpha = 0.55f) {
    if (heat) dl->AddRectFilled(ImVec2(a.x + 1, a.y + 1), ImVec2(b.x - 1, b.y - 1), WithAlpha(heat, bgAlpha), 3.0f);
    else dl->AddRectFilled(ImVec2(a.x + 1, a.y + 1), ImVec2(b.x - 1, b.y - 1), emptyBg, 3.0f);
    if (txt.empty()) return;
    const ImVec2 ts = ImGui::CalcTextSize(txt.c_str());
    const float lum = heat ? (0.30f * (heat & 255) + 0.59f * ((heat >> 8) & 255) + 0.11f * ((heat >> 16) & 255)) / 255.0f : 0.0f;
    const ImU32 tc = heat && lum * bgAlpha > 0.42f ? IM_COL32(15, 18, 25, 255) : IM_COL32(232, 238, 248, 255);
    dl->PushClipRect(a, b, true);
    dl->AddText(ImVec2(right ? b.x - ts.x - 6 : a.x + 6, (a.y + b.y - ts.y) * 0.5f), tc, txt.c_str());
    dl->PopClipRect();
}
static void DrawFaceGrid(const char* id, const Face& f, const Axes& a, bool money, float flash, ImVec2 size, bool resetScroll) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float rowH = ImGui::GetTextLineHeight() + 9, headH = rowH + 6, gapS = 6;
    float labelW = 110, cellW = money ? 86 : 54; const float sumW = money ? 104 : 66;
    for (int r = 0; r < f.R && r < 2000; r++) labelW = std::max(labelW, ImGui::CalcTextSize(AxisLabel(a, f.rowAx, r).c_str()).x + 14);
    for (int c = 0; c < f.C && c < 2000; c++) cellW = std::max(cellW, ImGui::CalcTextSize(AxisLabel(a, f.colAx, c).c_str()).x + 12);
    labelW = std::min(labelW, std::max(110.0f, size.x * 0.32f)); cellW = std::min(cellW, 170.0f);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // the grid box: as big as needed, at most what is left after the labels and the sums
    const float maxW = std::max(60.0f, size.x - labelW - sumW - gapS), maxH = std::max(40.0f, size.y - headH - rowH - gapS);
    const float needW = f.C * cellW, needH = f.R * rowH;
    const bool sbY = needH > maxH, sbX = needW + (sbY ? st.ScrollbarSize : 0) > maxW;
    const float gw = std::min(maxW, needW + (sbY ? st.ScrollbarSize : 0)), gh = std::min(maxH, needH + (sbX ? st.ScrollbarSize : 0));
    const ImVec2 g0(o.x + labelW, o.y + headH);
    ImGui::SetCursorScreenPos(g0);
    ImGui::SetNextWindowContentSize(ImVec2(needW, needH));
    if (resetScroll) ImGui::SetNextWindowScroll(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(16, 19, 26, 255));
    ImGui::BeginChild(id, ImVec2(gw, gh), false, ImGuiWindowFlags_HorizontalScrollbar);
    const float sx = ImGui::GetScrollX(), sy = ImGui::GetScrollY();
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    const float visW = gw - (win->ScrollbarY ? st.ScrollbarSize : 0), visH = gh - (win->ScrollbarX ? st.ScrollbarSize : 0);
    const ImVec2 wp = ImGui::GetWindowPos();
    ImDrawList* gdl = ImGui::GetWindowDrawList();
    const int r0 = std::max(0, (int)(sy / rowH)), r1 = std::min(f.R, (int)((sy + visH) / rowH) + 1);
    const int c0 = std::max(0, (int)(sx / cellW)), c1 = std::min(f.C, (int)((sx + visW) / cellW) + 1);
    const ImVec2 mouse = ImGui::GetIO().MousePos; int hr = -1, hc = -1;
    if (ImGui::IsWindowHovered() && mouse.x < wp.x + visW && mouse.y < wp.y + visH) { hc = (int)((mouse.x - wp.x + sx) / cellW); hr = (int)((mouse.y - wp.y + sy) / rowH); if (hc >= f.C || hr >= f.R) hr = hc = -1; }
    for (int r = r0; r < r1; r++) for (int c = c0; c < c1; c++) {
        const size_t k = (size_t)r * f.C + c; const double v = money ? f.m[k] : f.q[k];
        const ImVec2 p0(wp.x - sx + c * cellW, wp.y - sy + r * rowH);
        const bool cross = r == hr || c == hc;
        CellBox(gdl, p0, ImVec2(p0.x + cellW, p0.y + rowH), money ? f.hm[k] : f.hq[k], v != 0 ? Num(v, money) : std::string(inverse ? "0" : ""), true,
                cross ? IM_COL32(255, 255, 255, 14) : IM_COL32(255, 255, 255, 5), cross ? 0.72f : 0.55f);
    }
    if (hr >= 0) {
        const size_t k = (size_t)hr * f.C + hc;
        ImGui::SetTooltip("%s\n%s\n%s%s", AxisLabel(a, f.rowAx, hr).c_str(), AxisLabel(a, f.colAx, hc).c_str(), money ? Eur(f.m[k]).c_str() : (std::to_string(f.q[k]) + " " + kQtyWord[mode]).c_str(),
                          inverse && (money ? f.m[k] == 0 : f.q[k] == 0) ? "\nΤίποτα σε αυτό το διάστημα" : "");
    }
    TableGeo& g = tgeo[money ? 0 : 1];
    g.ok = true; g.x0 = wp.x - sx; g.y0 = wp.y - sy; g.cw = cellW; g.rh = rowH; g.cmin = wp; g.cmax = ImVec2(wp.x + visW, wp.y + visH);
    ImGui::EndChild();
    ImGui::PopStyleColor(); ImGui::PopStyleVar();
    // column headers above the grid, row labels on its left (they follow its scrolling)
    const ImU32 head = IM_COL32(190, 205, 230, 255);
    dl->PushClipRect(ImVec2(g0.x, o.y), ImVec2(g0.x + visW, g0.y), true);
    for (int c = c0; c < c1; c++) {
        const ImVec2 p0(g0.x - sx + c * cellW, o.y);
        dl->PushClipRect(ImVec2(p0.x + 2, p0.y), ImVec2(p0.x + cellW - 2, g0.y), true);
        const std::string t = AxisLabel(a, f.colAx, c);
        dl->AddText(ImVec2(p0.x + 4, o.y + (headH - ImGui::GetTextLineHeight()) * 0.5f), c == hc ? IM_COL32(255, 230, 150, 255) : head, t.c_str());
        dl->PopClipRect();
    }
    dl->PopClipRect();
    dl->PushClipRect(ImVec2(o.x, g0.y), ImVec2(g0.x, g0.y + visH), true);
    for (int r = r0; r < r1; r++) {
        const ImVec2 p0(o.x, g0.y - sy + r * rowH);
        dl->PushClipRect(p0, ImVec2(g0.x - 4, p0.y + rowH), true);
        dl->AddText(ImVec2(p0.x + 4, p0.y + 4), r == hr ? IM_COL32(255, 230, 150, 255) : head, AxisLabel(a, f.rowAx, r).c_str());
        dl->PopClipRect();
    }
    dl->PopClipRect();
    // the corner says what runs where
    { char b[96]; std::snprintf(b, sizeof b, "%s \\ %s", kAxisName[f.rowAx], kAxisName[f.colAx]);
      dl->PushClipRect(o, ImVec2(g0.x - 4, g0.y), true); dl->AddText(ImVec2(o.x + 4, o.y + (headH - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(140, 155, 180, 255), b); dl->PopClipRect(); }
    // the sums, outside the box: a column on the right (one per row), a row underneath (one per column)
    const ImU32 sumBg = flash > 0 ? IM_COL32(255, 230, 150, (int)(40 + 90 * flash)) : IM_COL32(255, 255, 255, 12);
    const float xs = g0.x + gw + gapS, ys = g0.y + gh + gapS;
    dl->AddText(ImVec2(xs + 6, o.y + (headH - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(255, 225, 150, 255), "Σύνολο");
    dl->PushClipRect(ImVec2(xs, g0.y), ImVec2(xs + sumW, g0.y + visH), true);
    for (int r = r0; r < r1; r++) {
        const ImVec2 p0(xs, g0.y - sy + r * rowH); const double v = money ? f.rsm[r] : f.rsq[r];
        CellBox(dl, p0, ImVec2(p0.x + sumW, p0.y + rowH), flash > 0 ? 0 : (money ? f.hrm[r] : f.hrq[r]), v != 0 ? Num(v, money) : std::string(inverse ? "0" : "–"), true, sumBg, inverse ? 0.55f : 0.35f);
    }
    dl->PopClipRect();
    dl->AddText(ImVec2(o.x + 4, ys + 4), IM_COL32(255, 225, 150, 255), "Σύνολο");
    dl->PushClipRect(ImVec2(g0.x, ys), ImVec2(g0.x + visW, ys + rowH), true);
    for (int c = c0; c < c1; c++) {
        const ImVec2 p0(g0.x - sx + c * cellW, ys); const double v = money ? f.csm[c] : f.csq[c];
        CellBox(dl, p0, ImVec2(p0.x + cellW, p0.y + rowH), flash > 0 ? 0 : (money ? f.hcm[c] : f.hcq[c]), v != 0 ? Num(v, money) : std::string(inverse ? "0" : "–"), true, sumBg, inverse ? 0.55f : 0.35f);
    }
    dl->PopClipRect();
    CellBox(dl, ImVec2(xs, ys), ImVec2(xs + sumW, ys + rowH), 0, Num(money ? f.allM : (double)f.allQ, money), true, IM_COL32(255, 225, 150, flash > 0 ? 120 : 45));
    ImGui::SetCursorScreenPos(o); ImGui::Dummy(size);
}

// phase 2: the flat face turns into a straight grid the way the table lies (rows down, columns across), then
// every cell flies to its own cell in the table below, in a wave from the top-left, lifting on the way and
// overshooting a little as it lands. Cells whose place is scrolled out of the table dissolve in the air.
static void DrawFlight(ImVec2 mn, ImVec2 mx, const Face& f, bool money, float T) {
    const TableGeo& g = tgeo[money ? 0 : 1];
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    fg->PushClipRect(ImVec2(lowerMin.x, mn.y), lowerMax, true);
    const Proj p = MakeProj(mn, mx);
    const int span = std::max(1, f.R + f.C - 2);
    const float cs = std::min((mx.x - mn.x) * 0.80f / std::max(1, f.C), (mx.y - mn.y) * 0.72f / std::max(1, f.R));
    const float gx = (mn.x + mx.x - cs * f.C) * 0.5f, gy = (mn.y + mx.y - cs * f.R) * 0.5f + 8.0f;
    const float turn = Ease(T / 0.28f);
    for (int r = 0; r < f.R; r++) for (int c = 0; c < f.C; c++) {
        const size_t k = (size_t)r * f.C + c; const unsigned col = money ? f.hm[k] : f.hq[k]; if (!col) continue;
        ImVec2 src[4]; FaceQuad(p, f, r, c, animNear, src);
        const ImVec2 m0(gx + c * cs, gy + r * cs), m1(m0.x + cs - 1, m0.y + cs - 1);
        const ImVec2 mid[4] = { m0, ImVec2(m1.x, m0.y), m1, ImVec2(m0.x, m1.y) };
        const float delay = 0.24f + 0.26f * (float)(r + c) / span, local = std::clamp((T - delay) / 0.50f, 0.0f, 1.0f);
        ImVec2 d0(g.x0 + c * g.cw + 1, g.y0 + r * g.rh + 1), d1(d0.x + g.cw - 2, d0.y + g.rh - 2);
        const bool hidden = !g.ok || d1.y > g.cmax.y + 1 || d1.x > g.cmax.x + 1 || d0.x < g.cmin.x - 1 || d0.y < g.cmin.y - 1;
        if (hidden) { d0 = ImVec2(m0.x, m0.y + 50); d1 = ImVec2(m1.x, m1.y + 50); }
        const ImVec2 dst[4] = { d0, ImVec2(d1.x, d0.y), d1, ImVec2(d0.x, d1.y) };
        const float e = hidden ? EaseOutCubic(local) : EaseOutQuint(local), lift = hidden ? 0.0f : std::sin(local * 3.14159f) * 18.0f;
        ImVec2 q[4];
        for (int i = 0; i < 4; i++) { const ImVec2 a0(src[i].x + (mid[i].x - src[i].x) * turn, src[i].y + (mid[i].y - src[i].y) * turn); q[i] = ImVec2(a0.x + (dst[i].x - a0.x) * e, a0.y + (dst[i].y - a0.y) * e - lift); }
        const float A = hidden ? 1.0f - Ease(local) : 1.0f - 0.25f * Ease(local);       // lands softly at the tables' tint
        if (A <= 0.01f) continue;
        fg->AddQuadFilled(q[0], q[1], q[2], q[3], WithAlpha(col, 0.92f * A));
        if (local > 0.0f && local < 1.0f && !hidden) fg->AddQuad(q[0], q[1], q[2], q[3], IM_COL32(255, 255, 255, (int)(80 * std::sin(local * 3.14159f))), 1.0f);
    }
    fg->PopClipRect();
}

// ---- v2 of the tables: ONE sheet, like Excel. Frozen header, totals row and label / total columns, searchable, sortable, scrolling (no pages).
// Calm colours: a light tint that grows with the value. A click on a cell opens the log behind it (one hit: straight there; several: choose).
struct SheetState { bool money = true; bool winM = false, winQ = false; char find[64] = ""; };
static SheetState sheetSt;
static bool g_cubeWin = false;      // true while the big tables window is being drawn (a click there opens its choice list there)
struct HitPick { std::vector<DataConn::CubeHit> hits; std::string title; bool open = false, inWin = false; };
static HitPick hitPick;
static std::pair<std::string, std::string> BucketRange(int tb) {
    int y = 0, m = 1, d = 1, ty = 0, tm = 1, td = 1; std::sscanf(from.c_str(), "%d-%d-%d", &y, &m, &d); std::sscanf(to.c_str(), "%d-%d-%d", &ty, &tm, &td);
    const long long f0 = DaysFromCivil(y, m, d), t1 = DaysFromCivil(ty, tm, td); long long lo, hi;
    if (unit == 0) lo = hi = f0 + tb;
    else if (unit == 1) { lo = f0 + 7LL * tb; hi = lo + 6; }
    else if (unit == 2) { const int mm = y * 12 + (m - 1) + tb, yy = mm / 12, mo = mm % 12 + 1; lo = DaysFromCivil(yy, mo, 1); hi = DaysFromCivil(mo == 12 ? yy + 1 : yy, mo == 12 ? 1 : mo + 1, 1) - 1; }
    else if (unit == 3) { const int q = (y * 12 + (m - 1)) / 3 + tb, yy = q / 4, mo = (q % 4) * 3 + 1, m2 = mo + 3; lo = DaysFromCivil(yy, mo, 1); hi = DaysFromCivil(m2 > 12 ? yy + 1 : yy, m2 > 12 ? 1 : m2, 1) - 1; }
    else { lo = DaysFromCivil(y + tb, 1, 1); hi = DaysFromCivil(y + tb + 1, 1, 1) - 1; }
    return { IsoFromDays(std::max(lo, f0)), IsoFromDays(std::min(hi, t1)) };
}
static void OpenHit(const DataConn::CubeHit& h) { if (h.kind == 1) OpenContractView(h.id); else OpenPaymentView(h.id); }
// r / c = -1: that axis is summed. The depth axis follows the face (one layer, or all of it).
static void PickCell(const Face& f, const Axes& a, int r, int c) {
    int idx[3] = { -1, -1, -1 }; idx[f.rowAx] = r; idx[f.colAx] = c; idx[f.depth] = f.slice;
    std::string lo = from, hi = to; if (idx[2] >= 0) { auto br = BucketRange(idx[2]); lo = br.first; hi = br.second; }
    const int uid = idx[0] >= 0 ? a.u[idx[0]]->id : 0; int sid = 0; std::string sname;
    if (idx[1] >= 0) { sid = a.s[idx[1]]->id; sname = a.s[idx[1]]->name; }
    auto hits = g_app.conn->cubeCellHits(DbMode(mode), uid, sid > 0 ? sid : 0, sname, lo, hi, 5000, srcMask[mode]);
    std::set<std::string> names; if (mode == 1) for (auto* s : a.s) names.insert(s->name);
    hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const DataConn::CubeHit& h) { return !userOn.count(h.user_id) || (h.kind == 0 && (mode == 1 ? !names.count(h.label) : !svcOn.count(h.svc))); }), hits.end());
    std::string title;
    for (int ax = 0; ax < 3; ax++) if (idx[ax] >= 0) title += (title.empty() ? "" : " · ") + AxisLabel(a, ax, idx[ax]);
    if (title.empty()) title = "Όλα";
    if (hits.size() == 1) { OpenHit(hits[0]); return; }
    hitPick.hits = hits; hitPick.title = title; hitPick.open = true; hitPick.inWin = g_cubeWin;
}
static void DrawSheetBar() {
    ImGui::AlignTextToFramePadding(); ImGui::SetNextItemWidth(260); UiInputTextWithHint("##sheetfind", "Αναζήτηση γραμμής ή στήλης…", sheetSt.find, sizeof sheetSt.find);
    ImGui::SameLine(0, 16); ImGui::TextDisabled("Κλικ σε κελί: ανοίγει την καταγραφή · κλικ σε επικεφαλίδα: ταξινόμηση · σύνολα: δεξιά και κάτω");
}
static void DrawHitPopup(bool win = false);
static int sheetSumSort[2] = { 0, 0 };       // the sums column's own sorting (money, quantity): 0 off, -1 high first, 1 low first
// both: one table for both, each cell "money | quantity" (sorting, colour and the sums' order follow the money)
static void DrawFaceSheet(const Face& f, const Axes& a, bool mny, float flash, ImVec2 size, bool resetScroll, bool both = false) {
    if (both) mny = true;
    if (f.R > a.n[f.rowAx] || f.C > a.n[f.colAx]) return;      // a face from before the selection changed: never read past the axes
    const std::string fq = FoldGreek(sheetSt.find);
    std::vector<int> rowsIdx, colsIdx, rm, cm;
    for (int r = 0; r < f.R; r++) if (!fq.empty() && FoldGreek(AxisLabel(a, f.rowAx, r)).find(fq) != std::string::npos) rm.push_back(r);
    for (int c = 0; c < f.C; c++) if (!fq.empty() && FoldGreek(AxisLabel(a, f.colAx, c)).find(fq) != std::string::npos) cm.push_back(c);
    if (fq.empty() || rm.size() + cm.size() > 0) {
        if (!rm.empty()) rowsIdx = rm; else for (int r = 0; r < f.R; r++) rowsIdx.push_back(r);
        if (!cm.empty()) colsIdx = cm; else for (int c = 0; c < f.C; c++) colsIdx.push_back(c);
    }
    if (colsIdx.size() > 480) colsIdx.resize(480);
    const float rowH = ImGui::GetTextLineHeight() + 9, gap = 6.0f;
    float labelW = 150, cellW = mny ? 92.0f : 64.0f; const float sumW = mny ? 112.0f : 72.0f;
    for (int r : rowsIdx) { labelW = std::max(labelW, ImGui::CalcTextSize(AxisLabel(a, f.rowAx, r).c_str()).x + 22); if (labelW > 300) break; }
    for (size_t j = 0; j < colsIdx.size() && j < 200; j++) cellW = std::max(cellW, ImGui::CalcTextSize(AxisLabel(a, f.colAx, colsIdx[j]).c_str()).x + 22);
    labelW = std::min(labelW, 300.0f); cellW = std::min(cellW, 180.0f);
    if (both) cellW = std::max(cellW, 150.0f);
    const float sumWb = both ? 180.0f : sumW;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const ImVec2 outer(std::max(160.0f, size.x - sumWb - gap), std::max(80.0f, size.y - rowH - gap));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8, 4));
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, IM_COL32(48, 58, 76, 255)); ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, IM_COL32(70, 84, 108, 255));
    ImGui::PushStyleColor(ImGuiCol_TableRowBg, IM_COL32(0, 0, 0, 0)); ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, IM_COL32(255, 255, 255, 7));
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, IM_COL32(30, 42, 60, 255));
    TableGeo& g = tgeo[mny ? 0 : 1]; g.ok = false;
    const ImGuiTableFlags fl = ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Sortable | ImGuiTableFlags_SortTristate | ImGuiTableFlags_NoSavedSettings;
    std::vector<float> rr((size_t)f.R, 0.0f), cr((size_t)f.C, 0.0f);      // reversed view: 1 = that row / column sold nothing at all, 0 = the best seller
    if (inverse) {
        double mr = 1, mc = 1;
        for (int r = 0; r < f.R; r++) mr = std::max(mr, std::fabs(mny ? f.rsm[r] : (double)f.rsq[r]));
        for (int c = 0; c < f.C; c++) mc = std::max(mc, std::fabs(mny ? f.csm[c] : (double)f.csq[c]));
        for (int r = 0; r < f.R; r++) rr[(size_t)r] = (float)(1.0 - std::fabs(mny ? f.rsm[r] : (double)f.rsq[r]) / mr);
        for (int c = 0; c < f.C; c++) cr[(size_t)c] = (float)(1.0 - std::fabs(mny ? f.csm[c] : (double)f.csq[c]) / mc);
    }
    int pickR = -2, pickC = -2;
    std::vector<std::pair<int, float>> shownRows;           // (row, screen y): where the sums column goes
    float scrollX = 0; ImRect inner;
    const ImU32 txt = IM_COL32(226, 233, 245, 255), dim = IM_COL32(120, 132, 156, 255), gold = IM_COL32(255, 225, 150, 255);
    if (resetScroll) ImGui::SetNextWindowScroll(ImVec2(0, 0));
    if (ImGui::BeginTable(mny ? "##sheetM" : "##sheetQ", 1 + (int)colsIdx.size(), fl, outer)) {
        ImGui::TableSetupColumn((std::string(kAxisName[f.rowAx]) + " \\ " + kAxisName[f.colAx]).c_str(), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoHide, labelW);
        std::vector<std::string> heads; heads.reserve(colsIdx.size());
        for (int c : colsIdx) { heads.push_back(AxisLabel(a, f.colAx, c)); ImGui::TableSetupColumn(heads.back().c_str(), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending, cellW); }
        ImGui::TableSetupScrollFreeze(1, 1);
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers, rowH);
        for (int i = 0; i < 1 + (int)colsIdx.size(); i++) { ImGui::TableSetColumnIndex(i); ImGui::TableHeader(ImGui::TableGetColumnName(i)); if (i >= 1 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", heads[i - 1].c_str()); }
        bool sorted = false;
        if (ImGuiTableSortSpecs* ss = ImGui::TableGetSortSpecs()) if (ss->SpecsCount > 0) {
            sorted = true; sheetSumSort[mny ? 0 : 1] = 0;
            const int sc = ss->Specs[0].ColumnIndex; const bool desc = ss->Specs[0].SortDirection == ImGuiSortDirection_Descending;
            auto val = [&](int r) -> double { const size_t k = (size_t)r * f.C + colsIdx[sc - 1]; return mny ? f.m[k] : (double)f.q[k]; };
            if (sc == 0) std::stable_sort(rowsIdx.begin(), rowsIdx.end(), [&](int x, int y) { const int c = CmpText(AxisLabel(a, f.rowAx, x), AxisLabel(a, f.rowAx, y)); return desc ? c > 0 : c < 0; });
            else std::stable_sort(rowsIdx.begin(), rowsIdx.end(), [&](int x, int y) { return desc ? val(x) > val(y) : val(x) < val(y); });
        }
        if (!sorted && sheetSumSort[mny ? 0 : 1] != 0) {
            const bool desc = sheetSumSort[mny ? 0 : 1] < 0;
            auto sv = [&](int r) { return mny ? f.rsm[r] : (double)f.rsq[r]; };
            std::stable_sort(rowsIdx.begin(), rowsIdx.end(), [&](int x, int y) { return desc ? sv(x) > sv(y) : sv(x) < sv(y); });
        }
        double mx = 1; { const size_t n = f.m.size(); for (size_t k = 0; k < n; k++) mx = std::max(mx, mny ? std::fabs(f.m[k]) : (double)f.q[k]); }
        auto both2 = [&](double m, double q) { return (m != 0 ? Num(m, true) : std::string("–")) + "  |  " + (q != 0 ? Num(q, false) : std::string("–")); };
        auto cell = [&](const char* id, double v, float invK, double qv = 0) -> bool {
            const ImVec2 p = ImGui::GetCursorScreenPos(); const float w = ImGui::GetContentRegionAvail().x;
            if (v != 0) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(70, 150, 230, (int)(14 + 62 * std::sqrt(std::min(1.0, std::fabs(v) / mx)))));
            else if (inverse) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(220, 70, 60, (int)(26 + 130 * invK * invK)));      // reversed: red as much as its client / service failed to sell
            const bool clicked = ImGui::Selectable(id, false, 0, ImVec2(w, ImGui::GetTextLineHeight() + 1));
            const std::string s = both ? (v != 0 || qv != 0 ? both2(v, qv) : std::string(inverse ? "0 | 0" : "")) : v != 0 ? Num(v, mny) : std::string(inverse ? "0" : "");
            if (!s.empty()) { const ImVec2 ts = ImGui::CalcTextSize(s.c_str()); ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + w - ts.x - 1, p.y), v == 0 ? dim : txt, s.c_str()); }
            return clicked; };
        ImGuiListClipper clip; clip.Begin((int)rowsIdx.size(), rowH); bool geo = false;
        while (clip.Step()) for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            const int r = rowsIdx[i]; ImGui::PushID(r); ImGui::TableNextRow(0, rowH);
            ImGui::TableSetColumnIndex(0);
            shownRows.push_back({ r, ImGui::TableGetCellBgRect(ImGui::GetCurrentTable(), 0).Min.y });
            if (ImGui::Selectable(AxisLabel(a, f.rowAx, r).c_str(), false, 0, ImVec2(0, ImGui::GetTextLineHeight() + 1))) { pickR = r; pickC = -1; }
            for (size_t j = 0; j < colsIdx.size(); j++) if (ImGui::TableSetColumnIndex(1 + (int)j)) {
                const int c = colsIdx[j]; const size_t k = (size_t)r * f.C + c; const double v = mny ? f.m[k] : (double)f.q[k];
                if (!geo) { const ImRect rc = ImGui::TableGetCellBgRect(ImGui::GetCurrentTable(), 1 + (int)j); g.ok = true; g.x0 = rc.Min.x - (float)j * cellW; g.y0 = rc.Min.y - i * rowH; g.cw = cellW; g.rh = rowH; geo = true; }      // from the first column on screen: the table may be scrolled sideways
                ImGui::PushID(c);
                if (cell("##c", v, std::max(rr[(size_t)r], cr[(size_t)c]), (double)f.q[k])) { pickR = r; pickC = c; }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s\n%s", AxisLabel(a, f.rowAx, r).c_str(), AxisLabel(a, f.colAx, c).c_str(),
                    (both ? Eur(f.m[k]) + "  ·  " + std::to_string(f.q[k]) + " " + kQtyWord[mode] : mny ? Eur(f.m[k]) : std::to_string(f.q[k]) + " " + kQtyWord[mode]).c_str());
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        scrollX = ImGui::GetScrollX(); inner = ImGui::GetCurrentTable()->InnerClipRect;
        ImGui::EndTable();
    }
    ImGui::PopStyleColor(5); ImGui::PopStyleVar();
    g.cmin = ImVec2(g.x0, o.y + rowH * 2 + 6); g.cmax = ImVec2(o.x + outer.x - 14, o.y + outer.y - 14); g.cmin.y = std::max(g.cmin.y, g.y0);

    // ---- the sums, outside the table (like a matrix): a row underneath and a column on the right, following the table's own scrolling ----
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 sumBg = flash > 0 ? IM_COL32(255, 230, 150, (int)(40 + 90 * flash)) : IM_COL32(255, 255, 255, 14);
    auto sumCell = [&](const char* id, ImVec2 p, float w, double v, bool* hot, double qv = 0) -> bool {
        ImGui::SetCursorScreenPos(p); const bool click = ImGui::InvisibleButton(id, ImVec2(w, rowH)); const bool hv = ImGui::IsItemHovered();
        dl->AddRectFilled(ImVec2(p.x + 1, p.y + 1), ImVec2(p.x + w - 1, p.y + rowH - 1), hv ? IM_COL32(255, 230, 150, 60) : (inverse && v == 0 ? IM_COL32(220, 70, 60, 80) : sumBg), 3.0f);
        const std::string s = both ? ((v != 0 ? Num(v, true) : std::string("–")) + "  |  " + (qv != 0 ? Num(qv, false) : std::string("–"))) : v != 0 ? Num(v, mny) : std::string(inverse ? "0" : "–");
        const ImVec2 ts = ImGui::CalcTextSize(s.c_str()); dl->AddText(ImVec2(p.x + w - ts.x - 8, p.y + (rowH - ts.y) * 0.5f), v == 0 ? dim : gold, s.c_str());
        if (hot) *hot = hv; return click; };
    const float rightX = o.x + outer.x + gap, belowY = o.y + outer.y + gap;
    ImGui::PushID(mny ? "sheetM" : "sheetQ");      // the money and the quantity table draw in the same window: their ids must differ
    // the column on the right: one sum per row, under its header (a click on the header sorts by it)
    {   ImGui::SetCursorScreenPos(ImVec2(rightX, o.y)); ImGui::PushID(mny ? "sumhM" : "sumhQ");
        if (ImGui::InvisibleButton("##h", ImVec2(sumWb, rowH))) { int& st = sheetSumSort[mny ? 0 : 1]; st = st == 0 ? -1 : st < 0 ? 1 : 0; }
        ImGui::PopID();
        dl->AddRectFilled(ImVec2(rightX, o.y), ImVec2(rightX + sumWb, o.y + rowH), IM_COL32(30, 42, 60, 255));
        const int st = sheetSumSort[mny ? 0 : 1]; std::string h = std::string("Σύνολο") + (st < 0 ? " ▼" : st > 0 ? " ▲" : "");
        dl->AddText(ImVec2(rightX + 8, o.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(255, 225, 150, 255), h.c_str());
        dl->PushClipRect(ImVec2(rightX, o.y + rowH), ImVec2(rightX + sumWb, o.y + outer.y - ImGui::GetStyle().ScrollbarSize), true);
        ImGui::PushClipRect(ImVec2(rightX, o.y + rowH), ImVec2(rightX + sumWb, o.y + outer.y - ImGui::GetStyle().ScrollbarSize), true);
        for (auto& [r, y] : shownRows) { ImGui::PushID(r); if (sumCell("##rs", ImVec2(rightX, y), sumWb, mny ? f.rsm[r] : (double)f.rsq[r], nullptr, (double)f.rsq[r])) { pickR = r; pickC = -1; } ImGui::PopID(); }
        ImGui::PopClipRect(); dl->PopClipRect();
    }
    // the row underneath: one sum per column, aligned with the columns
    if (g.ok) {
        const ImVec2 cmn(o.x + labelW, belowY), cmx(inner.Max.x, belowY + rowH);
        dl->AddText(ImVec2(o.x + 8, belowY + (rowH - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(255, 225, 150, 255), "Σύνολο");
        ImGui::PushClipRect(cmn, cmx, true); dl->PushClipRect(cmn, cmx, true);
        for (size_t j = 0; j < colsIdx.size(); j++) {
            const float x = g.x0 + (float)j * cellW; if (x + cellW < cmn.x || x > cmx.x) continue;
            ImGui::PushID((int)j); if (sumCell("##cs", ImVec2(x, belowY), cellW, mny ? f.csm[colsIdx[j]] : (double)f.csq[colsIdx[j]], nullptr, (double)f.csq[colsIdx[j]])) { pickR = -1; pickC = colsIdx[j]; } ImGui::PopID();
        }
        dl->PopClipRect(); ImGui::PopClipRect();
    }
    ImGui::PopID();
    (void)scrollX;
    if (both) tgeo[1] = tgeo[0];          // one table: the flying cells of both kinds land on it
    if (pickR != -2) PickCell(f, a, pickR, pickC);
    ImGui::SetCursorScreenPos(o); ImGui::Dummy(ImVec2(size.x, size.y));
}
// The chosen face as a list like every other one: sorting and filters in the header, the «⋯» menu, the enlarge-to-sheet
// button, rows in pages (as many as fit, never more) and columns in pages (kColPage at a time), so it never overflows and only
// what is on screen is ever built, however big the face. Each cell: «€ | quantity», coloured by its share; a click opens it.
static void DrawFaceList(const Face& f, const Axes& a, ImVec2 size) {
    static const int kColPage = 16;
    static int colPage = 0; static size_t lastKey = 1;
    static ListView g; static std::vector<std::string> names; static std::vector<ListColDef> defs;
    if (f.R > a.n[f.rowAx] || f.C > a.n[f.colAx]) return;
    const int nPages = std::max(1, (f.C + kColPage - 1) / kColPage);
    colPage = std::clamp(colPage, 0, nPages - 1);
    // the column pages: ◀ «Στήλες 1–16 από 120» ▶ (and a slider when there are many)
    {   const int c0 = colPage * kColPage, c1 = std::min(f.C, c0 + kColPage);
        ImGui::AlignTextToFramePadding();
        if (nPages > 1) { ImGui::BeginDisabled(colPage == 0); if (ImGui::ArrowButton("##cpl", ImGuiDir_Left)) colPage--; ImGui::EndDisabled(); ImGui::SameLine(0, 4); }
        ImGui::Text("%s %d–%d από %d", kAxisName[f.colAx], f.C ? c0 + 1 : 0, c1, f.C);
        if (nPages > 1) { ImGui::SameLine(0, 4); ImGui::BeginDisabled(colPage >= nPages - 1); if (ImGui::ArrowButton("##cpr", ImGuiDir_Right)) colPage++; ImGui::EndDisabled(); }
        if (nPages > 3) { ImGui::SameLine(0, 10); ImGui::SetNextItemWidth(160); int pg = colPage + 1; if (ImGui::SliderInt("##cpg", &pg, 1, nPages, "σελίδα στηλών %d")) colPage = pg - 1; }
        ImGui::SameLine(0, 14); ImGui::TextDisabled("· κλικ σε κελί: οι χρεώσεις του · κλικ σε επικεφαλίδα: ταξινόμηση · κάθε κελί: € | %s", kQtyWord[mode]); }
    const int c0 = colPage * kColPage, c1 = std::min(f.C, c0 + kColPage), nc = c1 - c0, ncols = nc + 2;
    size_t key = (size_t)f.rowAx * 7 + (size_t)f.colAx * 131 + (size_t)c0 * 1000003u + (size_t)f.C * 31 + (size_t)f.R * 17 + (size_t)mode * 5;
    for (int c = c0; c < c1; c++) key = key * 1099511628211ull + std::hash<std::string>()(AxisLabel(a, f.colAx, c));
    if (key != lastKey) {       // other columns: a new list (the search stays)
        lastKey = key; std::string q = g.q; g = ListView{}; std::snprintf(g.q, sizeof g.q, "%s", q.c_str());
        names.clear(); defs.clear();
        names.push_back(kAxisName[f.rowAx]);
        for (int c = c0; c < c1; c++) names.push_back(AxisLabel(a, f.colAx, c));
        names.push_back(nPages > 1 ? "Σύνολο γραμμής (όλες οι στήλες)" : "Σύνολο γραμμής");
        for (auto& nm : names) defs.push_back({ nm.c_str(), ImGuiTableColumnFlags_WidthFixed, 0.0f, true });
        g.freezeCols = 1; g.rememberOrder = false;
        std::vector<ListNumCol> nums; for (int c = 1; c <= c1 - c0 + 1; c++) nums.push_back({ c, LN_MONEY, c <= c1 - c0 ? 1 : 0 });   // the value columns make the row sum (our own total column does not count twice)
        g.Numbers(nums);
        // the «Σύνολο» row underneath, over every page of rows; the row totals are our own last column (the whole row, not just this page of columns)
        static bool sumsSet = false; if (!sumsSet) { sumsSet = true; ListView::Sums& su = ListView::SumsOf("cube_face"); su.mode = 2; su.allPages = true; }   // once: the user's choice in «⋯» then stays
    }
    std::vector<int> rows((size_t)f.R); for (int r = 0; r < f.R; r++) rows[(size_t)r] = r;
    auto mOf = [&](int r, int col) -> double { return col == nc + 1 ? f.rsm[r] : f.m[(size_t)r * f.C + c0 + col - 1]; };
    auto qOf = [&](int r, int col) -> long long { return col == nc + 1 ? (long long)f.rsq[r] : (long long)f.q[(size_t)r * f.C + c0 + col - 1]; };
    auto text = [&](const int& r, int col) -> std::string {       // what sorting, filters and Excel read: the money (the quantity is drawn beside it)
        if (col == 0) return AxisLabel(a, f.rowAx, r);
        const double m = mOf(r, col); return m != 0 ? Eur(m) : std::string(); };
    const std::vector<const int*> shown = g.Shown(rows, text, ncols);
    g.pager.total = (int)shown.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
    g.BindShown(shown, rows, text, ncols, [&](const int& r, int col) -> double { return col == 0 ? std::nan("") : mOf(r, col); });
    double mx = 1; for (size_t k = 0; k < f.m.size(); k++) mx = std::max(mx, std::fabs(f.m[k]));
    double mxs = 1; for (int r = 0; r < f.R; r++) mxs = std::max(mxs, std::fabs(f.rsm[r]));
    const ImU32 txt = IM_COL32(226, 233, 245, 255), dim = IM_COL32(120, 132, 156, 255), gold = IM_COL32(255, 225, 150, 255);
    int pickR = -2, pickC = -2;
    auto both = [&](double m, long long q) { return (m != 0 ? Num(m, true) : std::string("–")) + "  |  " + (q != 0 ? std::to_string(q) : std::string("–")); };
    auto valueCell = [&](double m, long long q, double share, ImU32 col, bool isSum) -> bool {
        const ImVec2 p = ImGui::GetCursorScreenPos(); const float w = std::max(ImGui::GetContentRegionAvail().x, 120.0f);
        if (m != 0 || q != 0) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, isSum ? IM_COL32(255, 225, 150, 22) : IM_COL32(70, 150, 230, (int)(12 + 70 * std::sqrt(std::min(1.0, std::fabs(share))))));
        else if (inverse && !isSum) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(220, 70, 60, 60));
        const bool clicked = ImGui::Selectable("##c", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(w, ImGui::GetTextLineHeight()));
        const std::string t = m != 0 || q != 0 ? both(m, q) : std::string(inverse ? "0 | 0" : "");
        if (!t.empty()) { const ImVec2 ts = ImGui::CalcTextSize(t.c_str()); ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + w - ts.x - 2, p.y), m == 0 && q == 0 ? dim : col, t.c_str()); }
        return clicked; };
    const float pagerH = ImGui::GetFrameHeightWithSpacing() + 4.0f;
    ImGui::PushID((int)(key & 0x7fffffff));
    const bool began = g.Begin("cube_face", "##facelist", defs.data(), ncols, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX,
                ImVec2(size.x, std::max(120.0f, size.y - pagerH)));
    if (began) {
        for (int i = g.pager.offset; i < std::min(g.pager.total, g.pager.offset + g.pager.pageSize); i++) {
            const int r = *shown[(size_t)i];
            ImGui::PushID(r); g.Row();
            for (int d = 0; d < ncols; d++) {
                if (!ImGui::TableSetColumnIndex(d)) continue;
                const int col = g.order[d];
                ImGui::PushID(col);
                if (col == 0) {
                    const std::string nm = AxisLabel(a, f.rowAx, r);
                    if (ImGui::Selectable(nm.c_str(), false, ImGuiSelectableFlags_AllowOverlap)) { pickR = r; pickC = -1; }
                } else {
                    const double m = mOf(r, col); const long long q = qOf(r, col);
                    const bool sum = col == nc + 1;
                    if (valueCell(m, q, sum ? m / mxs : m / mx, sum ? gold : txt, sum)) { pickR = r; pickC = sum ? -1 : c0 + col - 1; }
                    if (ImGui::IsItemHovered() && (m != 0 || q != 0))
                        ImGui::SetTooltip("%s\n%s\n%s  ·  %lld %s", AxisLabel(a, f.rowAx, r).c_str(), sum ? "Σύνολο γραμμής" : AxisLabel(a, f.colAx, c0 + col - 1).c_str(), Eur(m).c_str(), q, kQtyWord[mode]);
                }
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        g.End();
    }
    ImGui::PopID();
    DrawPager(g.pager, "cubepg");
    tgeo[0].ok = tgeo[1].ok = false;          // the flying cells land on the table as a whole
    if (pickR != -2) PickCell(f, a, pickR, pickC);
}
static void DrawHitPopup(bool win) {
    if (hitPick.open && hitPick.inWin == win) { ImGui::OpenPopup("##cubehits"); hitPick.open = false; }
    ImGui::SetNextWindowSizeConstraints(ImVec2(560, 120), ImVec2(900, 520));
    if (ImGui::BeginPopup("##cubehits")) {
        ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1), "%s", ShowDate(hitPick.title).c_str());
        if (hitPick.hits.empty()) ImGui::TextDisabled("Δεν βρέθηκε καταγραφή για αυτό το κελί.");
        else {
            ImGui::TextDisabled("%d καταγραφές: διαλέξτε μία για να ανοίξει", (int)hitPick.hits.size());
            static ListView hg2; static std::string hk; if (hk != hitPick.title) { hk = hitPick.title; hg2 = ListView{}; }
            static const ListColDef cols[] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία / σύμβαση"), LC("Χρεώθηκε"), LC("Εισπράχθηκε") };
            auto text = [](const auto& h, int c) -> std::string { switch (c) { case 0: return DateGr(h.date); case 1: return h.client; case 2: return h.label;
                case 3: return Eur(h.due); default: return Eur(h.paid); } };
            ImGui::BeginChild("##hitsc", ImVec2(860, 330));
            auto text_num_cube_hits = [&](const auto& h, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return std::nan("");
                case 3: return (double)(h.due); default: return std::nan(""); }  return std::nan(""); };
            hg2.Numbers({ {3, LN_MONEY, true} });
            DrawMiniListN("cube_hits", hg2, cols, 5, hitPick.hits, text,
                [&](const auto& h, int c) { if (c == 4) ImGui::TextColored(kColIn, "%s", Eur(h.paid).c_str()); else CellText(text(h, c).c_str()); },
                [](const auto& h) { OpenHit(h); ImGui::CloseCurrentPopup(); }, text_num_cube_hits);
            ImGui::EndChild();
        }
        ImGui::EndPopup();
    }
}

// the first place where `fq` (already folded: no accents, no case) matches inside `s`, in the bytes of `s`
static bool FindFolded(const std::string& s, const std::string& fq, size_t& b, size_t& e) {
    if (fq.empty() || s.empty()) return false;
    std::vector<size_t> pos; for (size_t i = 0; i <= s.size(); i++) if (i == s.size() || (((unsigned char)s[i]) & 0xC0) != 0x80) pos.push_back(i);
    for (size_t a = 0; a + 1 < pos.size(); a++) for (size_t z = a + 1; z < pos.size() && z <= a + fq.size() + 4; z++)
        if (FoldGreek(s.substr(pos[a], pos[z] - pos[a])) == fq) { b = pos[a]; e = pos[z]; return true; }
    return false;
}
static void DrawHL(ImDrawList* dl, ImVec2 p, const std::string& s, const std::string& fq, ImU32 col) {
    size_t b = 0, e = 0;
    if (!FindFolded(s, fq, b, e)) { dl->AddText(p, col, s.c_str()); return; }
    const std::string pre = s.substr(0, b), mid = s.substr(b, e - b), post = s.substr(e);
    const float w0 = pre.empty() ? 0.0f : ImGui::CalcTextSize(pre.c_str()).x, w1 = ImGui::CalcTextSize(mid.c_str()).x;
    if (!pre.empty()) dl->AddText(p, col, pre.c_str());
    dl->AddRectFilled(ImVec2(p.x + w0 - 1, p.y), ImVec2(p.x + w0 + w1 + 1, p.y + ImGui::GetTextLineHeight()), IM_COL32(255, 210, 90, 210), 2.0f);
    dl->AddText(ImVec2(p.x + w0, p.y), IM_COL32(20, 22, 30, 255), mid.c_str());
    if (!post.empty()) dl->AddText(ImVec2(p.x + w0 + w1, p.y), col, post.c_str());
}
// the controls of one side: how they are named, search, which ones are in; clicking a name picks it
static void DrawKeyPanel(const char* title, int ax, std::vector<DataConn::CubeKey>& keys, std::set<int>& on, int& key, const char* const* keyNames, int nKeys, char* find, size_t findSz) {
    SectionTitle(title);
    ImGui::SetNextItemWidth(-1);
    if (key <= 0) key = 1;
    { std::string prev; for (int i = 0; i < nKeys; i++) if ((key >> i) & 1) prev += (prev.empty() ? "" : " - ") + std::string(keyNames[i]);
      if (ImGui::BeginCombo("##key", ("Εμφάνιση ως: " + prev).c_str())) {
          for (int i = 0; i < nKeys; i++) { bool b = ((key >> i) & 1) != 0; if (ImGui::Checkbox(keyNames[i], &b)) { if (b) key |= 1 << i; else if ((key & ~(1 << i)) != 0) key &= ~(1 << i); } }
          ImGui::EndCombo(); } }
    ImGui::SetNextItemWidth(-1); UiInputTextWithHint("##find", "Αναζήτηση", find, findSz);
    const bool findOpen = ImGui::IsItemActive() || (find[0] && ImGui::IsItemHovered());     // typing (or a search waiting under the mouse): the list opens beside
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("Γράψτε: η λίστα ανοίγει δίπλα με ό,τι βρέθηκε");
    if (ImGui::SmallButton("Όλοι")) for (auto& k : keys) on.insert(k.id);
    ImGui::SameLine(); if (ImGui::SmallButton("Κανείς")) on.clear();
    ImGui::SameLine();
    if (!inverse) { if (ImGui::SmallButton("Top 20")) { on.clear(); for (size_t i = 0; i < keys.size() && i < 20; i++) on.insert(keys[i].id); } }
    else if (ImGui::SmallButton("Τελευταία 20")) { on.clear(); for (size_t i = keys.size(); i > 0 && keys.size() - i < 20; i--) on.insert(keys[i - 1].id); }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(inverse ? "Τα 20 με τα λιγότερα χρήματα στο διάστημα (και όσα δεν πούλησαν τίποτα)" : "Τα 20 με τα περισσότερα χρήματα στο διάστημα");
    int none = 0; for (auto& k : keys) if (k.qty == 0) none++;
    ImGui::TextDisabled("%d από %d · κλικ στο όνομα: επιλογή", (int)on.size(), (int)keys.size());
    if (none > 0) ImGui::TextColored(inverse ? ImVec4(1.0f, 0.45f, 0.35f, 1) : ImVec4(0.55f, 0.58f, 0.65f, 1), "%d χωρίς τίποτα στο διάστημα", none);
    double kmax = 0; for (auto& k : keys) kmax = std::max(kmax, std::fabs(k.money));
    {   // the heat strip: every entry, best seller on the left, coloured by its money; ticked ones stand up. Hover: who; click: tick / untick
        const float W = ImGui::GetContentRegionAvail().x, H = 22.0f; const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##heatstrip", ImVec2(std::max(1.0f, W), H));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, ImVec2(p0.x + W, p0.y + H), IM_COL32(20, 24, 32, 255), 4.0f);
        const int n = (int)keys.size();
        if (n > 0 && W > 4) {
            const float sw = W / n;
            int hov = -1; if (ImGui::IsItemHovered()) hov = std::clamp((int)((ImGui::GetIO().MousePos.x - p0.x) / sw), 0, n - 1);
            for (int i = 0; i < n; i++) {
                const auto& k = keys[(size_t)i]; const bool sel = on.count(k.id) > 0;
                const double sh = kmax > 0 ? std::fabs(k.money) / kmax : 0;
                const ImU32 c = k.qty == 0 ? IM_COL32(60, 66, 80, 255) : DataConn::Heat(std::sqrt(sh));
                const float top = sel ? p0.y + 2 : p0.y + H * 0.45f;
                dl->AddRectFilled(ImVec2(p0.x + i * sw, top), ImVec2(p0.x + (i + 1) * sw - (sw > 3 ? 1 : 0), p0.y + H - 2), sel ? c : WithAlpha(c, 0.45f));
            }
            if (hov >= 0) {
                const auto& k = keys[(size_t)hov];
                dl->AddRect(ImVec2(p0.x + hov * sw - 1, p0.y), ImVec2(p0.x + (hov + 1) * sw + 1, p0.y + H), IM_COL32(255, 255, 255, 200), 2.0f, 0, 1.5f);
                ImGui::SetTooltip("%s\n%s · %d %s\n%s", ShowDate(k.name).c_str(), Eur(k.money).c_str(), k.qty, kQtyWord[mode], on.count(k.id) ? "κλικ: αφαίρεση" : "κλικ: προσθήκη");
                if (ImGui::IsItemClicked()) { if (on.count(k.id)) on.erase(k.id); else on.insert(k.id); }
            }
        }
    }
    // the search looks in EVERY attribute; each entry is named as «Εμφάνιση ως» says, the other attributes under it, the match highlighted
    const std::string f = FoldGreek(find);
    auto fieldsOf = [](const DataConn::CubeKey& k) { return std::array<const std::string*, 7>{ &k.name, &k.code, &k.special, &k.address, &k.area, &k.postal, &k.phone }; };
    std::vector<DataConn::CubeKey*> shown;
    for (auto& k : keys) { bool ok = f.empty(); if (!ok) for (auto* s : fieldsOf(k)) if (FoldGreek(*s).find(f) != std::string::npos) { ok = true; break; } if (ok) shown.push_back(&k); }
    if (inverse) std::reverse(shown.begin(), shown.end());           // what sells least first
    // The list opens over the cube when the mouse is on the bar below (a click keeps it open): one long list, no pages. It grows
    // as you scroll down (another 40 each time the end comes near), so only what was scrolled to is ever built and drawn.
    struct PanelList { bool onlyOn = false, pinned = false; int loaded = 40; std::string lastFind; float leaveT = 0; };
    static PanelList pls[3]; PanelList& L = pls[ax < 0 || ax > 2 ? 0 : ax];
    if (L.lastFind != find) { L.lastFind = find; L.loaded = 40; }
    const float lh = ImGui::GetTextLineHeight(), selH = lh * 2 + 4;
    char bar[160]; std::snprintf(bar, sizeof bar, "Λίστα: %d %s  ►##klist", (int)shown.size(), f.empty() ? "όλοι" : "βρέθηκαν");
    const bool barHit = ImGui::Button(bar, ImVec2(-1, 0));
    if (barHit) L.pinned = !L.pinned;
    const bool barHover = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Περάστε το ποντίκι: η λίστα ανοίγει δίπλα · κλικ: μένει ανοιχτή");
    const ImVec2 barMin = ImGui::GetItemRectMin(), barMax = ImGui::GetItemRectMax();
    {   // what is in the cube on this side, always in view: the ticked ones in the order of the list (most money first), only
        // the rows on screen are drawn (a clipper), and the list holds pointers only, so a big side costs nothing extra
        static std::vector<const DataConn::CubeKey*> tick; tick.clear();
        for (auto& k : keys) if (on.count(k.id)) tick.push_back(&k);
        if (inverse) std::reverse(tick.begin(), tick.end());
        double tm = 0; long long tq = 0; for (auto* k : tick) { tm += k->money; tq += k->qty; }
        ImGui::TextColored(ImVec4(0.85f, 0.90f, 1.0f, 1), "Στον κύβο: %d", (int)tick.size());
        if (!tick.empty()) { ImGui::SameLine(); ImGui::TextDisabled("· %s · %lld %s", Eur(RoundMoney(tm)).c_str(), tq, kQtyWord[mode]); }
        const float hh = std::max(ImGui::GetTextLineHeightWithSpacing() * 5 + 8, ImGui::GetContentRegionAvail().y - 4);
        ImGui::BeginChild(ax == 0 ? "##intick0" : "##intick1", ImVec2(0, hh), true);
        if (tick.empty()) ImGui::TextDisabled("κανένας: τσεκάρετε από τη λίστα ή τη λωρίδα");
        int drop = -1;
        ImGuiListClipper clip; clip.Begin((int)tick.size());
        while (clip.Step()) for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            const auto& k = *tick[(size_t)i]; ImGui::PushID(k.id);
            if (ImGui::SmallButton("x")) drop = k.id;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Έξω από τον κύβο");
            ImGui::SameLine();
            const bool sel = focusAx == ax && focusId == k.id;
            const std::string mt = k.qty ? Eur(k.money) : std::string("–");
            const float mw = ImGui::CalcTextSize(mt.c_str()).x, w = ImGui::GetContentRegionAvail().x;
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##f", sel, ImGuiSelectableFlags_AllowOverlap, ImVec2(w, 0))) { if (sel) focusAx = focusId = -1; else { focusAx = ax; focusId = k.id; } }
            UI_NOTE(k.name.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s · %d %s\nκλικ: φωτίζεται στον κύβο", ShowDate(k.name).c_str(), Eur(k.money).c_str(), k.qty, kQtyWord[mode]);
            ImDrawList* dl = ImGui::GetWindowDrawList(); const float lh2 = ImGui::GetTextLineHeight();
            const double sh = kmax > 0 ? std::fabs(k.money) / kmax : 0;
            dl->AddRectFilled(ImVec2(p0.x, p0.y + 3), ImVec2(p0.x + 4, p0.y + lh2 - 2), k.qty ? DataConn::Heat(std::sqrt(sh)) : IM_COL32(60, 66, 80, 255));
            dl->PushClipRect(p0, ImVec2(p0.x + w - mw - 10, p0.y + lh2), true);
            dl->AddText(ImVec2(p0.x + 8, p0.y), IM_COL32(226, 233, 245, 255), KeyText(k, key).c_str());
            dl->PopClipRect();
            dl->AddText(ImVec2(p0.x + w - mw - 2, p0.y), IM_COL32(170, 182, 205, 255), mt.c_str());
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (drop >= 0) { on.erase(drop); if (focusAx == ax && focusId == drop) focusAx = focusId = -1; }
    }
    static int openAx = -1;                     // one list open at a time
    if (barHover || L.pinned || findOpen) openAx = ax;
    const bool isOpen = openAx == ax;
    if (!isOpen) return;
    // the list window: next to the panel, toward the middle of the screen, as tall as the screen allows
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float W = 420.0f, H = std::min(vp->WorkSize.y - 80.0f, 640.0f);
    const float x = ax == 0 ? barMax.x + 6.0f : barMin.x - W - 6.0f;
    const float y = std::clamp(barMin.y - H * 0.5f, vp->WorkPos.y + 40.0f, vp->WorkPos.y + vp->WorkSize.y - H - 10.0f);
    ImGui::SetNextWindowPos(ImVec2(x, y)); ImGui::SetNextWindowSize(ImVec2(W, H));
    ImGui::SetNextWindowBgAlpha(0.97f);
    bool hovered = false;
    if (ImGui::Begin(ax == 0 ? "##keylist0" : "##keylist1", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing)) {
        hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        ImGui::TextColored(ImVec4(0.85f, 0.90f, 1.0f, 1), "%s", title); ImGui::SameLine();
        ImGui::TextDisabled("· %d από %d τσεκαρισμένοι", (int)on.size(), (int)keys.size());
        ImGui::SetNextItemWidth(-90); UiInputTextWithHint("##find2", "Αναζήτηση", find, findSz); ImGui::SameLine();
        if (ImGui::SmallButton(L.pinned ? "Κλείσιμο" : "Καρφίτσωμα")) { L.pinned = !L.pinned; if (!L.pinned) openAx = -1; }
        ImGui::Checkbox("μόνο τσεκαρισμένοι", &L.onlyOn);
        if (L.onlyOn) { std::vector<DataConn::CubeKey*> o; for (auto* k : shown) if (on.count(k->id)) o.push_back(k); shown.swap(o); }
        ImGui::BeginChild("##keys", ImVec2(0, 0), true);
        const int n = std::min((int)shown.size(), L.loaded);
        for (int i = 0; i < n; i++) {
            auto& k = *shown[i]; bool b = on.count(k.id) > 0;
            ImGui::PushID(k.id);
            if (ImGui::Checkbox("##on", &b)) { if (b) on.insert(k.id); else { on.erase(k.id); if (focusAx == ax && focusId == k.id) focusAx = focusId = -1; } }
            ImGui::SameLine();
            const bool sel = focusAx == ax && focusId == k.id;
            const ImVec2 p0 = ImGui::GetCursorScreenPos(); const float w = ImGui::GetContentRegionAvail().x;
            if (!ImGui::IsRectVisible(p0, ImVec2(p0.x + w, p0.y + selH))) { ImGui::Dummy(ImVec2(w, selH)); ImGui::PopID(); continue; }   // scrolled away: only its space
            if (ImGui::Selectable("##sel", sel, 0, ImVec2(0, selH))) { if (sel) { focusAx = focusId = -1; } else { focusAx = ax; focusId = k.id; on.insert(k.id); } }
            UI_NOTE(k.name.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s · %d %s%s", ShowDate(k.name).c_str(), Eur(k.money).c_str(), k.qty, kQtyWord[mode], k.qty == 0 ? "\nτίποτα σε αυτό το διάστημα" : "");
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(p0, ImVec2(p0.x + w, p0.y + selH), true);
            const ImU32 c1 = k.qty == 0 ? (inverse ? IM_COL32(255, 140, 115, 255) : IM_COL32(140, 148, 166, 255)) : IM_COL32(230, 236, 248, 255), c2 = IM_COL32(135, 148, 172, 255);
            DrawHL(dl, ImVec2(p0.x + 4, p0.y + 1), KeyText(k, key), f, c1);      // named the way «Εμφάνιση ως» says, like the tables
            std::string rest; { auto fl = fieldsOf(k); for (size_t q = 0; q < fl.size(); q++) if (!fl[q]->empty() && !((key >> q) & 1)) rest += (rest.empty() ? "" : " · ") + *fl[q]; }
            DrawHL(dl, ImVec2(p0.x + 4, p0.y + 2 + lh), rest, f, c2);
            if (kmax > 0 && k.qty > 0) {      // its share of the money: a small bar on the right, coloured like the cube
                const float sh = (float)(std::fabs(k.money) / kmax), bw = 70.0f, bx = p0.x + w - bw - 6, by = p0.y + 4;
                dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + 6), IM_COL32(255, 255, 255, 18), 3.0f);
                dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + std::max(2.0f, bw * sh), by + 6), DataConn::Heat(std::sqrt(sh)), 3.0f);
                const std::string mt = Eur(k.money); const ImVec2 ts = ImGui::CalcTextSize(mt.c_str());
                dl->AddText(ImVec2(p0.x + w - ts.x - 6, p0.y + 2 + lh), IM_COL32(170, 182, 205, 255), mt.c_str());
            }
            dl->PopClipRect();
            ImGui::PopID();
        }
        if (n < (int)shown.size()) {
            ImGui::TextDisabled("φορτώνονται κι άλλοι…");
            if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - selH * 6) L.loaded += 40;      // the end is near: the next 40
        } else if (shown.empty()) ImGui::TextDisabled("κανένα");
        else ImGui::TextDisabled("— τέλος της λίστας (%d) —", (int)shown.size());
        ImGui::EndChild();
    }
    ImGui::End();
    // the mouse left both the bar and the list (and it is not pinned): it closes a moment later
    if (barHover || hovered || L.pinned || findOpen) L.leaveT = 0;
    else if ((L.leaveT += ImGui::GetIO().DeltaTime) > 0.35f) { openAx = -1; L.leaveT = 0; }
}
static void StartFlatten(int depth, float nearS, int slice) {
    anim = 1; animT = 0; animDepth = depth; animNear = nearS; animSlice = slice; ScreenFace(R, depth, animRowAx, animColAx);
}
// turn square on to the picked client's / service's slice, with time running across
static void GoToFocusAcrossTime() {
    M3 t{}; const int tdim = kDim[2];
    t.m[0][tdim] = 1.0f;                                   // view x: time, later to the right
    if (focusAx == 0) t.m[1][kDim[1]] = 1.0f; else t.m[1][kDim[0]] = 1.0f;   // view y: the other list
    Ortho(t);
    EaseTo(t, 0.7f); afterEase = 1;
}
} // namespace hcube

// a lever (a small switch): the text beside it says which view is on now
static bool Lever(const char* id, bool* v, float* anim, const char* offText, const char* onText, const char* tip) {
    const float h = ImGui::GetFrameHeight() * 0.86f, w = h * 2.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    bool changed = false;
    if (ImGui::IsItemClicked()) { *v = !*v; changed = true; }
    const bool hov = ImGui::IsItemHovered();
    *anim = hcube::Approach(*anim, *v ? 1.0f : 0.0f, 11.0f, ImGui::GetIO().DeltaTime);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float t = *anim;
    const ImU32 off = IM_COL32(70, 82, 104, 255), on = IM_COL32(215, 75, 60, 255);
    auto mix = [](ImU32 a, ImU32 b, float k) { auto c = [&](int sh) { return (int)(((a >> sh) & 255) * (1 - k) + ((b >> sh) & 255) * k); }; return IM_COL32(c(0), c(8), c(16), 255); };
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), mix(off, on, t), h * 0.5f);
    if (hov) dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(255, 255, 255, 90), h * 0.5f, 0, 1.5f);
    const float r = h * 0.5f - 2.0f;
    dl->AddCircleFilled(ImVec2(p.x + h * 0.5f + t * (w - h), p.y + h * 0.5f), r, IM_COL32(245, 247, 250, 255), 20);
    ImGui::SameLine(0, 8); ImGui::AlignTextToFramePadding();
    if (*v) ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1), "%s", onText); else ImGui::TextDisabled("%s", offText);
    if ((hov || ImGui::IsItemHovered()) && tip) ImGui::SetTooltip("%s", tip);
    if (ImGui::IsItemClicked()) { *v = !*v; changed = true; }          // the text switches too
    return changed;
}

void DrawHistoryScreen() {
    using namespace hcube;
#ifdef BM_UI_TEST
    struct FrameProf { double t0 = ProfNow(); ~FrameProf() {
        g_cprof.frame += ProfNow() - t0;
        if (++g_cprof.frames >= 120) {
            if (const char* d = std::getenv("BM_UI_OUT")) if (FILE* f = std::fopen((std::string(d) + "\\cubeprof.txt").c_str(), "a")) {
                std::fprintf(f, "screen %.2f ms/frame, cube drawing %.2f ms/frame, particles built %d times (%.1f ms), cube loaded %d times (%.1f ms), frame dt %.1f ms\n",
                             g_cprof.frame / g_cprof.frames, g_cprof.draw / g_cprof.frames, g_cprof.builds, g_cprof.build, g_cprof.loads, g_cprof.load, ImGui::GetIO().DeltaTime * 1000.0f);
                std::fclose(f); }
            g_cprof = CubeProf{}; } } } framePr;
#endif
    if (from.empty()) {
        to = CurrentDateString(); from = DateMinusDays(29);
        // tests only: BM_TEST_CUBE = "days,yaw,pitch,mode", angles in milliradians;
        // mode 1 flattens the face in view 8 s after start, mode 2 picks the top client and shows it across time
        if (const char* e = std::getenv("BM_TEST_CUBE")) { int d = 29, ym = -650, pm = 400; testMode = 0;
            std::sscanf(e, "%d,%d,%d,%d", &d, &ym, &pm, &testMode); from = DateMinusDays(d); R = Mul(RotX(pm / 1000.0f), RotY(ym / 1000.0f)); if (testMode) testFlatAt = ImGui::GetTime() + 8.0; }
    }
    // ---- the three subtabs: what the second axis is ----
    static bool showUpper = true, showCubes = true;      // the eye: the whole upper half; the cube: the cubes (the clients and services lists then take the whole upper half)
    const ImVec2 tabRowPos = ImGui::GetCursorScreenPos();
    {   // ---- what we look at, as one sentence: «Δείξε [Πελάτες × Υπηρεσίες | Πελάτες × Πακέτα] από [chips]» + ready-made views ----
        auto seg = [](const char* label, bool on, const char* tip) {
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 14.0f); ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 5));
            ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(0.25f, 0.50f, 0.85f, 1) : ImVec4(0.17f, 0.20f, 0.26f, 1));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? ImVec4(0.30f, 0.57f, 0.92f, 1) : ImVec4(0.23f, 0.27f, 0.35f, 1));
            ImGui::PushStyleColor(ImGuiCol_Text, on ? ImVec4(1, 1, 1, 1) : ImVec4(0.72f, 0.77f, 0.86f, 1));
            const bool c = ImGui::Button(label);
            ImGui::PopStyleColor(3); ImGui::PopStyleVar(2);
            if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
            return c; };
        auto chip = [&](const char* label, int bit, const char* tip) {
            int& m = srcMask[mode]; const bool on = (m & bit) != 0;
            if (seg(label, on, tip) && anim == 0) { if (!on) m |= bit; else if ((m & ~bit) != 0) m &= ~bit; }
            ImGui::SameLine(0, 6); };
        // who runs down the side: clients (what they bought), partners (what they cost us), buildings (their months and reserve)
        const int who = mode < 3 ? 0 : mode < 6 ? 1 : 2;
        ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Δείξε"); ImGui::SameLine(0, 8);
        if (seg("Πελάτες", who == 0, "Τι αγόρασαν οι πελάτες (έσοδα)") && anim == 0 && who != 0) SwitchMode(0);
        ImGui::SameLine(0, 4);
        if (seg("Συνεργάτες", who == 1, "Τι μας κόστισαν οι συνεργάτες (αρνητικά ποσά): άμεσο κόστος, εκκαθάριση ή και τα δύο") && anim == 0 && who != 1) SwitchMode(3);
        ImGui::SameLine(0, 4);
        if (seg("Πολυκατοικίες", who == 2, "Οι πολυκατοικίες που διαχειριζόμαστε: κοινά έξοδα των μηνών, το αποθεματικό") && anim == 0 && who != 2) SwitchMode(6);
        ImGui::SameLine(0, 10); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("×"); ImGui::SameLine(0, 10);
        if (who == 0) {
            if (seg("Υπηρεσίες", mode == 0, "Κάθε γραμμή υπηρεσίας: μόνη της, μέσα σε πακέτο ή δόση σύμβασης (διαλέξτε δεξιά)") && anim == 0) SwitchMode(0);
            ImGui::SameLine(0, 4);
            if (seg("Πακέτα", mode == 1, "Πακέτα υπηρεσιών: όπως πουλήθηκαν ή ως συμβάσεις (διαλέξτε δεξιά)") && anim == 0) SwitchMode(1);
        } else if (who == 1) {
            if (seg("Υπηρεσίες", mode == 3, "Το κόστος κάθε υπηρεσίας ανά συνεργάτη") && anim == 0) SwitchMode(3);
            ImGui::SameLine(0, 4);
            if (seg("Πακέτα", mode == 4, "Το κόστος των πακέτων ανά συνεργάτη") && anim == 0) SwitchMode(4);
            ImGui::SameLine(0, 4);
            if (seg("Συμβάσεις", mode == 5, "Το κόστος των συμβάσεων (κάθε δόση στη δική της ημερομηνία) ανά συνεργάτη") && anim == 0) SwitchMode(5);
        } else {
            if (seg("Κοινά έξοδα", mode == 6, "Τα έξοδα των μηνών, κάτω από την κοινή συντόμευση που αντιστοιχούν (ΔΕΗ, Αμοιβή…)") && anim == 0) SwitchMode(6);
            ImGui::SameLine(0, 4);
            if (seg("Αποθεματικό: μπήκαν", mode == 7, "Ό,τι μπήκε στο αποθεματικό, ανά είδος") && anim == 0) SwitchMode(7);
            ImGui::SameLine(0, 4);
            if (seg("Αποθεματικό: χρησιμοποιήθηκε", mode == 8, "Ό,τι βγήκε από το αποθεματικό, ανά αποδέκτη") && anim == 0) SwitchMode(8);
        }
        if (who != 2) { ImGui::SameLine(0, 18); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("από"); ImGui::SameLine(0, 8); }
        if (mode == 0) {
            chip("μεμονωμένες", 1, "Υπηρεσίες που χρεώθηκαν μόνες τους");
            chip("μέσα σε πακέτα", 2, "Οι υπηρεσίες ενός πακέτου, η καθεμία στη δική της ημερομηνία");
            chip("δόσεις συμβάσεων", 4, "Κάθε δόση σύμβασης στη δική της ημερομηνία (όχι όλη η σύμβαση μαζί), κάτω από αυτό που αφορά");
        } else if (mode == 1) {
            chip("πωλήσεις πακέτων", 1, "Πακέτα που χρεώθηκαν ως πακέτο");
            chip("ως σύμβαση", 2, "Συμβάσεις για πακέτο: κάθε δόση στη δική της ημερομηνία");
        } else if (who == 1) {
            chip("άμεσο κόστος", 1, "Ό,τι πληρώσαμε ή χρωστάμε στον συνεργάτη με τη χρέωση (γραμμή κόστους), στη δική της ημερομηνία");
            chip("εκκαθάριση", 2, "Ό,τι του δόθηκε με Εκκαθάριση δουλειών, στην ημερομηνία της εκκαθάρισης· και τα δύο μαζί = το σύνολο");
        }
        ImGui::SameLine(0, 18);
        ImGui::SetNextItemWidth(250);
        if (ImGui::BeginCombo("##presets", "Έτοιμες ματιές…")) {
            struct P { const char* name; int mode, src, unit, days; bool inv; };      // days < 0: from 1 January
            static const P ps[] = {
                { "Όλα μαζί, ανά μήνα, φέτος", 0, 7, 2, -1, false },
                { "Συμβάσεις: τι πέφτει κάθε μήνα (12 μήνες)", 0, 4, 2, 365, false },
                { "Πακέτα: πωλήσεις και συμβάσεις ανά τρίμηνο (2 χρόνια)", 1, 3, 3, 730, false },
                { "Αυτή την εβδομάδα, ανά ημέρα", 0, 7, 0, 6, false },
                { "Τελευταίες 12 εβδομάδες, ανά εβδομάδα", 0, 7, 1, 83, false },
                { "Τι δεν πουλάει (6 μήνες)", 0, 7, 2, 182, true } };
            for (auto& pr : ps) if (ImGui::Selectable(pr.name) && anim == 0) {
                SwitchMode(pr.mode); srcMask[pr.mode] = pr.src; unit = pr.unit;
                rangeT = CurrentDateString(); rangeF = pr.days < 0 ? rangeT.substr(0, 4) + "-01-01" : DateMinusDays(pr.days); rangeInit = true;
                if (inverse != pr.inv) { inverse = pr.inv; leverT = inverse ? 1.0f : 0.0f; }
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Συνηθισμένες ερωτήσεις με ένα κλικ: ρυθμίζει τι δείχνει, από πού, το διάστημα και το βήμα χρόνου");
        ImGui::Spacing();
    }
    {   // top right, in the row of the tab: an eye (the upper half) and a cube (the cubes); faded = off
        const ImVec2 after = ImGui::GetCursorScreenPos();
        const float bsz = 28.0f, rightEdge = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        ImDrawList* idl = ImGui::GetWindowDrawList();
        const char* tip = "Οι κύβοι: ανοιχτό / κλειστό. Κλειστό = οι κύβοι κρύβονται και οι πελάτες και οι υπηρεσίες παίρνουν όλη την πάνω οθόνη. Τίποτα άλλο δεν αλλάζει.";
        const float bw = bsz * 2.0f + 6.0f;
        ImGui::SetCursorScreenPos(ImVec2(rightEdge - bw, tabRowPos.y));
        if (ImGui::InvisibleButton("##cubesToggle", ImVec2(bw, bsz - 2))) { showCubes = !showCubes; if (!showCubes) { anim = 0; afterEase = 0; easeT = 1.0f; } }      // switching off in the middle of a flight: nothing stays half done
        const bool hv = ImGui::IsItemHovered(); if (hv) ImGui::SetTooltip("%s", tip);
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        const ImU32 col = IM_COL32(190, 215, 245, hv ? 255 : (showCubes ? 235 : 85));
        idl->AddRectFilled(mn, mx, IM_COL32(255, 255, 255, hv ? 26 : 10), 6.0f);
        {   // the eye (left half) ...
            const ImVec2 c(mn.x + bw * 0.27f, (mn.y + mx.y) * 0.5f);
            ImVec2 pts[40]; int n = 0; const int N = 18;
            for (int i = 0; i <= N; i++) { const float tt = (float)i / N; pts[n++] = ImVec2(c.x + (tt * 2 - 1) * 11.0f, c.y - 6.5f * std::sin(3.14159f * tt)); }
            for (int i = N - 1; i >= 1; i--) { const float tt = (float)i / N; pts[n++] = ImVec2(c.x + (tt * 2 - 1) * 11.0f, c.y + 6.5f * std::sin(3.14159f * tt)); }
            idl->AddPolyline(pts, n, col, ImDrawFlags_Closed, 1.8f); idl->AddCircleFilled(c, 3.6f, col);
        }
        {   // ... and the cube (right half)
            const ImVec2 c(mn.x + bw * 0.74f, (mn.y + mx.y) * 0.5f);
            ImVec2 v[6]; for (int k = 0; k < 6; k++) { const float ang = -1.5708f + (float)k * 1.0472f; v[k] = ImVec2(c.x + 10.5f * std::cos(ang), c.y + 10.5f * std::sin(ang)); }
            idl->AddPolyline(v, 6, col, ImDrawFlags_Closed, 1.8f);
            idl->AddLine(c, v[5], col, 1.6f); idl->AddLine(c, v[1], col, 1.6f); idl->AddLine(c, v[3], col, 1.6f);
        }
        ImGui::SetCursorScreenPos(after);
    }
    // ---- top bar: the period and the time step ----
    {   std::string& pf = rangeF; std::string& pt = rangeT;
        if (!rangeInit) { pf = from; pt = to; rangeInit = true; }
        if (DrawDateRange("hcrange", pf, pt)) {}
        from = pf.empty() ? g_app.conn->firstChargeDate() : pf; to = pt.empty() ? CurrentDateString() : pt;      // «όλες»: from the first charge to today
        if (from.empty()) from = to; }
    ImGui::SameLine(0, 24); ImGui::AlignTextToFramePadding(); CellText("Βήμα χρόνου:"); ImGui::SameLine(); ImGui::SetNextItemWidth(110);
    { const ImVec2 cp = ImGui::GetCursorScreenPos(); UI_NOTE("##unit", cp, ImVec2(cp.x + 110, cp.y + ImGui::GetFrameHeight())); }
    ImGui::Combo("##unit", &unit, kUnits, IM_ARRAYSIZE(kUnits));
    if (from > to) std::swap(from, to);
    const long long ver = g_app.conn->dataVersion();
    if (from != loadedFrom || to != loadedTo || unit != loadedUnit || ver != loadedVer || mode != loadedMode || srcMask[mode] * 16 + mode != loadedSrc) {
        loadedSrc = srcMask[mode] * 16 + mode;
        { PROF_BEGIN(t0) data = g_app.conn->historyCube(from, to, unit, DbMode(mode), srcMask[mode]); PROF_ADD(load, t0)
#ifdef BM_UI_TEST
          g_cprof.loads++;
#endif
        }
        loadedFrom = from; loadedTo = to; loadedUnit = unit; loadedVer = ver; loadedMode = mode;
        if (!selInit) {         // the 20 with the most money on each side (only those with something in the period)
            for (size_t i = 0; i < data.users.size() && i < 20; i++) if (data.users[i].qty > 0) userOn.insert(data.users[i].id);
            for (size_t i = 0; i < data.services.size() && i < 20; i++) if (data.services[i].qty > 0) svcOn.insert(data.services[i].id);
            selInit = true;
        }
    }
    ImGui::SameLine(0, 24);
    ImGui::TextDisabled("%d χρονικά βήματα · %d κελιά με κίνηση", (int)data.buckets.size(), (int)data.cells.size());
    if (data.buckets.size() > 500) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.7f, 0.3f, 1), "Πολλά βήματα: διαλέξτε μεγαλύτερο βήμα χρόνου."); }

    Axes a = BuildAxes();
    static std::vector<Blob> blobs;
    {   // the particles only change with the data, the selection or the view: not every frame
        size_t sg = (size_t)ver * 1000003u + data.cells.size() + (inverse ? 7 : 0) + (size_t)mode * 13 + (size_t)unit * 17 + std::hash<std::string>()(from + to) + (size_t)loadedSrc * 7919u;
        for (auto* k : a.u) sg = sg * 31 + (size_t)k->id;      // what is really on the axes now (the lever / panels may change the sets later in the frame)
        for (auto* k : a.s) sg = sg * 37 + (size_t)k->id;
        static size_t lastSg = 0; static bool have = false;
        if (!have || sg != lastSg) { PROF_BEGIN(t0) BuildBlobs(a, blobs); lastSg = sg; have = true; PROF_ADD(build, t0)
#ifdef BM_UI_TEST
            g_cprof.builds++;
#endif
        }
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    // the three sections of the upper half (clients | cubes | services): their widths are fractions the user drags (defaults: 18% / the rest / 18%);
    // and the border between the upper half and the tables below (default: 46% of the height)
    static float fracL = 0.18f, fracR = 0.18f, fracH = 0.5f, fracTop = 0.46f;
    const float splW = 8.0f, itemSp = ImGui::GetStyle().ItemSpacing.x;
    const float topH = showUpper ? std::floor(avail.y * fracTop) : 0.0f;
    float sideL, sideR, midW = 0.0f;
    if (showCubes) {
        sideL = std::floor(avail.x * fracL); sideR = std::floor(avail.x * fracR);
        const float minMid = 320.0f, room = avail.x - 2 * splW - 4 * itemSp;
        if (room - sideL - sideR < minMid) { const float over = minMid - (room - sideL - sideR); sideL = std::max(100.0f, sideL - over * 0.5f); sideR = std::max(100.0f, sideR - over * 0.5f); }
        midW = avail.x - sideL - sideR - 2 * splW - 4 * itemSp;
    } else {      // no cubes: the two lists share the whole upper half
        const float room = avail.x - splW - 2 * itemSp; sideL = std::floor(room * fracH); sideR = room - sideL;
    }
    bool resetScroll = false;
    auto vsplit = [&](const char* id, float& frac, float sign, float lo, float hi, float def) {      // a divider you drag sideways
        ImGui::InvisibleButton(id, ImVec2(splW, topH));
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsItemActive()) frac = std::clamp(frac + sign * ImGui::GetIO().MouseDelta.x / std::max(1.0f, avail.x), lo, hi);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) frac = def;
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2((a.x + b.x) * 0.5f - 1.5f, a.y + 6), ImVec2((a.x + b.x) * 0.5f + 1.5f, b.y - 6), hot ? IM_COL32(120, 190, 255, 230) : IM_COL32(110, 125, 150, 110), 2.0f); };
    static const char* uKeys[] = { "Όνομα", "ΚΩΔ", "Ειδικός κωδικός", "Διεύθυνση", "Περιοχή", "Τ.Κ.", "Τηλέφωνο" };
    static const char* sKeys[] = { "Όνομα", "Κωδικός" };

    if (showUpper) {
    ImGui::BeginChild("##hcleft", ImVec2(sideL, topH), true);
    DrawKeyPanel(kAxisName[0], 0, data.users, userOn, userKey, uKeys, 7, userFind, sizeof userFind);
    ImGui::EndChild();
    ImGui::SameLine(); if (showCubes) vsplit("##splL", fracL, 1.0f, 0.08f, 0.40f, 0.18f); else vsplit("##splL", fracH, 1.0f, 0.2f, 0.8f, 0.5f); ImGui::SameLine();
    // ---- centre: the two cubes ----
    if (showCubes) {
    ImGui::BeginChild("##hcmid", ImVec2(midW, topH), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float dt = ImGui::GetIO().DeltaTime;
    if (easeT < 1.0f) {
        easeT = std::min(1.0f, easeT + dt / easeDur); R = FromQ(Slerp(easeA, easeB, Ease(easeT)));
        if (easeT >= 1.0f && afterEase == 1) {
            afterEase = 0; const int fp = FocusPos(a);
            if (fp >= 0 && anim == 0) { float ns; DepthAx(R, nullptr, &ns); StartFlatten(focusAx, ns, fp); }
        } else if (easeT >= 1.0f && afterEase == 2) {
            afterEase = 0;
            if (anim == 0 && a.n[0] > 0 && a.n[1] > 0) { float ns; DepthAx(R, nullptr, &ns); StartFlatten(pendingDepth, ns, -1); }
        }
    }
    float align = 0, nearS = 1; const int depth = DepthAx(R, &align, &nearS);
    const bool nearFace = align > 0.92f;
    const int nDepth = a.n[depth];
    layer = std::clamp(layer, 0, std::max(0, nDepth - 1));
    if (testFlatAt > 0 && ImGui::GetTime() > testFlatAt && anim == 0) {
        testFlatAt = 0;
        if (testMode == 2 && !a.u.empty()) { focusAx = 0; focusId = a.u[0]->id; GoToFocusAcrossTime(); }
        else StartFlatten(depth, nearS, -1);
    }
    const bool busy = anim != 0 || easeT < 1.0f;
    float leverX = 0;
    {   // controls of the cubes
        ImGui::BeginDisabled(busy || a.n[0] == 0 || a.n[1] == 0);
        if (ImGui::Button("Ισοπέδωση")) StartFlatten(depth, nearS, -1);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Όλες οι στρώσεις του άξονα «%s» προστίθενται σε έναν πίνακα.", kAxisName[depth]);
        ImGui::SameLine();
        if (ImGui::Button("Προβολή")) StartFlatten(depth, nearS, layer);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Μόνο μία στρώση του άξονα «%s», χωρίς άθροιση.", kAxisName[depth]);
        ImGui::SameLine(); ImGui::SetNextItemWidth(std::min(220.0f, midW * 0.22f));
        leverX = ImGui::GetCursorScreenPos().x;
        if (nDepth > 0) {
            const std::string lab = AxisLabel(a, depth, layer);
            const bool moved = ImGui::SliderInt("##layer", &layer, 0, nDepth - 1, lab.c_str());
            if ((moved || ImGui::IsItemActivated()) && anim == 0) {          // the tables follow the slider: that one layer, at once
                tableDepth = depth; ScreenFace(R, depth, tableRowAx, tableColAx); tableSlice = layer;
            }
            layerHot = ImGui::IsItemActive() || ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Στρώση του βάθους (%s): οι πίνακες κάτω δείχνουν αμέσως μόνο αυτή τη στρώση.\nΣτον κύβο φωτίζεται με γαλάζιο πλαίσιο. «Όλο το βάθος» κάτω: ξανά τα αθροίσματα.\n«Προβολή» κάνει το ίδιο με κίνηση· η «Ισοπέδωση» τις αθροίζει όλες.", kAxisName[depth]);
        } else layerHot = false;
        ImGui::EndDisabled();
        ImGui::SameLine();
        const int fp = FocusPos(a);
        if (fp >= 0) {
            const std::string nm = AxisLabel(a, focusAx, fp);
            ImGui::BeginDisabled(busy);
            if (ImGui::Button(focusAx == 0 ? (mode < 3 ? "Ο πελάτης στον χρόνο" : mode < 6 ? "Ο συνεργάτης στον χρόνο" : "Η πολυκατοικία στον χρόνο") : (std::string(kModeOne[mode]) + " στον χρόνο").c_str())) GoToFocusAcrossTime();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s: %s ανά βήμα χρόνου", nm.c_str(), focusAx == 0 ? "ό,τι αγόρασε" : "οι πελάτες");
            ImGui::SameLine(); ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.55f, 1), "%s", nm.c_str());
            ImGui::SameLine(); if (ImGui::SmallButton("×")) focusAx = focusId = -1;
        } else if (nearFace) {
            int ra, ca; ScreenFace(R, depth, ra, ca);
            ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "Γραμμές: %s · Στήλες: %s · Βάθος: %s", kAxisName[ra], kAxisName[ca], kAxisName[depth]);
        } else ImGui::TextDisabled("Σύρετε για να γυρίσετε · διπλό κλικ: αρχική θέση");
    }
    (void)leverX; (void)leverT;       // the levers (reversed view, money/quantity) are gone: normal view, money
    const float timeH = 48.0f;      // the time strip under the cube
    const ImVec2 cmn = ImGui::GetCursorScreenPos(), csz = ImVec2(ImGui::GetContentRegionAvail().x, std::max(60.0f, ImGui::GetContentRegionAvail().y - timeH));
    ImGui::InvisibleButton("##cubes", ImVec2(std::max(1.0f, csz.x), std::max(1.0f, csz.y)));
    static float spinX = 0, spinY = 0;           // turning speed (radians per second): the drag's momentum, fading out after release
    static bool coasting = false;
    if (ImGui::IsItemActive() && anim == 0 && afterEase == 0) {
        const ImVec2 d = ImGui::GetIO().MouseDelta; const float sdt = std::max(1e-3f, dt);
        if (d.x != 0 || d.y != 0) { R = Mul(RotX(d.y * 0.008f), Mul(RotY(d.x * 0.008f), R)); Ortho(R); easeT = 1.0f; }
        spinX = Approach(spinX, d.y * 0.008f / sdt, 18.0f, dt); spinY = Approach(spinY, d.x * 0.008f / sdt, 18.0f, dt); coasting = false;
    }
    if (ImGui::IsItemDeactivated() && anim == 0 && afterEase == 0) {
        float al; DepthAx(R, &al);
        if (std::fabs(spinX) + std::fabs(spinY) <= 0.15f) { EaseTo(SnapDiagonal(R), 0.5f); spinX = spinY = 0; }   // let go: settle on the nearest diagonal
        else coasting = std::fabs(spinX) + std::fabs(spinY) > 0.15f;             // else drift on a little, slowing down
    }
    if (coasting && !ImGui::IsItemActive()) {
        if (anim != 0 || afterEase != 0 || easeT < 1.0f) { coasting = false; spinX = spinY = 0; }
        else {
            R = Mul(RotX(spinX * dt), Mul(RotY(spinY * dt), R)); Ortho(R);
            spinX = Approach(spinX, 0.0f, 3.2f, dt); spinY = Approach(spinY, 0.0f, 3.2f, dt);
            if (std::fabs(spinX) + std::fabs(spinY) < 0.05f) { coasting = false; spinX = spinY = 0; EaseTo(SnapDiagonal(R), 0.5f); }
        }
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && anim == 0) { coasting = false; spinX = spinY = 0; EaseTo(Iso(), 0.75f); }
    // animation: 1 the slices collapse onto the near side, 2 the cells fly into the tables, 3 the cube comes back
    static Face full, partial;
    if (anim != 0) {
        const float dur = anim == 1 ? 2.1f : anim == 2 ? 1.6f : 1.2f;
        const bool first = anim == 1 && animT == 0.0f;
        animT += dt / dur;
        if (anim == 1) {
            if (first) full = BuildFace(a, animDepth, animRowAx, animColAx, animSlice);
            std::vector<char> arrived(a.n[animDepth], 0); const int Sd = Slabs(a.n[animDepth]);
            for (int i = 0; i < a.n[animDepth]; i++) arrived[i] = SlabLocal(SlabOf(i, a.n[animDepth]), Sd, animT) >= 1.0f;
            partial = BuildFace(a, animDepth, animRowAx, animColAx, animSlice, &arrived);
        }
        if (animT >= 1.0f) {
            animT = 0;
            if (anim == 1) { anim = 2; tableDepth = animDepth; tableRowAx = animRowAx; tableColAx = animColAx; tableSlice = animSlice; resetScroll = true; }
            else if (anim == 2) { anim = 3; EaseTo(Iso(), 1.2f); }
            else anim = 0;
        }
        if (anim == 2) resetScroll = true;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {   // a calm stage behind the cube: a soft vertical gradient, a faint floor glow
        const ImVec2 e(cmn.x + csz.x, cmn.y + csz.y);
        dl->AddRectFilledMultiColor(cmn, e, IM_COL32(26, 32, 46, 255), IM_COL32(26, 32, 46, 255), IM_COL32(14, 17, 24, 255), IM_COL32(14, 17, 24, 255));
        dl->AddCircleFilled(ImVec2(cmn.x + csz.x * 0.5f, cmn.y + csz.y * 0.62f), std::min(csz.x, csz.y) * 0.42f, IM_COL32(70, 120, 200, 14), 64);
        dl->AddRect(cmn, e, IM_COL32(255, 255, 255, 16), 8.0f);
    }
    const float gap = 8.0f, halfW = (csz.x - gap) * 0.5f;
    const ImVec2 m0 = cmn, m1 = ImVec2(cmn.x + halfW, cmn.y + csz.y), q0 = ImVec2(cmn.x + halfW + gap, cmn.y), q1 = ImVec2(cmn.x + csz.x, cmn.y + csz.y);
    if (a.n[0] == 0 || a.n[1] == 0) {
        char b[160]; std::snprintf(b, sizeof b, data.cells.empty() && !inverse ? "Δεν υπάρχει τίποτα στο διάστημα (%s)." : "Διαλέξτε πελάτες αριστερά και %s δεξιά.", kModeAxis[mode]);
        dl->AddText(ImVec2(cmn.x + 20, cmn.y + 20), IM_COL32(200, 200, 200, 255), b);
    } else {
        // each cube in its own (see-through, mouse-transparent) child: its own draw list, so neither runs out of vertices
        auto cubeIn = [&](const char* id, ImVec2 c0, ImVec2 c1, bool money) {
            ImGui::SetCursorScreenPos(c0);
            ImGui::BeginChild(id, ImVec2(c1.x - c0.x, c1.y - c0.y), false, ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
            { PROF_BEGIN(t0) DrawCube(ImGui::GetWindowDrawList(), c0, c1, a, money, blobs, anim == 1 ? &partial : nullptr); PROF_ADD(draw, t0) }
            ImGui::EndChild(); };
        (void)m1; (void)q0; (void)q1;
        const ImVec2 c1(cmn.x + csz.x, cmn.y + csz.y);       // one cube: money, or quantity (the lever beside «Αντίστροφη όψη»)
        cubeIn("##cube1", m0, c1, !cubeQty);
        if (anim == 2) DrawFlight(m0, c1, full, !cubeQty, animT);
        const char* lo = inverse ? "πουλάνε" : "λιγότερα"; const char* hi = inverse ? "δεν πουλάνε" : "περισσότερα";
        const float lw = 120, hw = ImGui::CalcTextSize(hi).x, lx = cmn.x + csz.x - hw - lw - 12, ly = cmn.y + 10;
        for (int i = 0; i < 40; i++) dl->AddRectFilled(ImVec2(lx + i * lw / 40, ly), ImVec2(lx + (i + 1) * lw / 40, ly + 8), DataConn::Heat(i / 39.0));
        dl->AddText(ImVec2(lx - ImGui::CalcTextSize(lo).x - 6, ly - 4), IM_COL32(170, 182, 205, 255), lo); dl->AddText(ImVec2(lx + lw + 6, ly - 4), inverse ? IM_COL32(255, 160, 140, 255) : IM_COL32(170, 182, 205, 255), hi);
    }
    {   // the time strip: one block per time step, coloured by its money (what is on the axes now). Hover: the step; click: that step
        // alone in the table below (clients × services), the cube's depth slider goes there too; click again: all the time steps
        const int nt = a.n[2]; const ImVec2 p0(cmn.x, cmn.y + csz.y + 6); const float W = csz.x, H = timeH - 26;
        ImGui::SetCursorScreenPos(p0);
        ImGui::InvisibleButton("##timestrip", ImVec2(std::max(1.0f, W), H));
        ImDrawList* tdl = ImGui::GetWindowDrawList();
        tdl->AddRectFilled(p0, ImVec2(p0.x + W, p0.y + H), IM_COL32(18, 22, 30, 255), 5.0f);
        static std::vector<double> tm; static size_t tmSig = 0;
        size_t sig = (size_t)ver * 31 + data.cells.size() + (size_t)loadedSrc * 7 + (size_t)nt * 131; for (auto* k : a.u) sig = sig * 31 + (size_t)k->id; for (auto* k : a.s) sig = sig * 37 + (size_t)k->id;
        if (sig != tmSig || (int)tm.size() != nt) { tmSig = sig; tm.assign((size_t)std::max(0, nt), 0.0);
            for (auto& c : data.cells) { int idx[3]; if (CellIdx(a, c, idx) && idx[2] >= 0 && idx[2] < nt) tm[(size_t)idx[2]] += c.money; } }
        if (nt > 0 && W > 4) {
            double mxT = 0; for (double v : tm) mxT = std::max(mxT, std::fabs(v));
            const float sw = W / nt; int hov = -1;
            if (ImGui::IsItemHovered()) hov = std::clamp((int)((ImGui::GetIO().MousePos.x - p0.x) / sw), 0, nt - 1);
            for (int i = 0; i < nt; i++) {
                const double sh = mxT > 0 ? std::fabs(tm[(size_t)i]) / mxT : 0;
                const bool picked = tableDepth == 2 && tableSlice == i;
                const float top = p0.y + H - 3 - (H - 6) * (float)std::max(0.12, sh);
                dl->AddRectFilled(ImVec2(p0.x + i * sw + (sw > 4 ? 1 : 0), top), ImVec2(p0.x + (i + 1) * sw - (sw > 4 ? 1 : 0), p0.y + H - 3),
                                  sh > 0 ? DataConn::Heat(std::sqrt(sh)) : IM_COL32(52, 58, 72, 255), sw > 6 ? 2.0f : 0.0f);
                if (picked) tdl->AddRect(ImVec2(p0.x + i * sw, p0.y + 1), ImVec2(p0.x + (i + 1) * sw, p0.y + H - 1), IM_COL32(255, 225, 150, 255), 2.0f, 0, 2.0f);
            }
            if (hov >= 0) {
                tdl->AddRect(ImVec2(p0.x + hov * sw, p0.y), ImVec2(p0.x + (hov + 1) * sw, p0.y + H), IM_COL32(255, 255, 255, 210), 2.0f, 0, 1.5f);
                ImGui::SetTooltip("%s\n%s\nκλικ: μόνο αυτό το βήμα στον πίνακα", AxisLabel(a, 2, hov).c_str(), Eur(tm[(size_t)hov]).c_str());
                if (ImGui::IsItemClicked() && anim == 0) {
                    if (tableDepth == 2 && tableSlice == hov) tableSlice = -1;
                    else { tableDepth = 2; tableRowAx = 0; tableColAx = 1; tableSlice = hov; layer = hov; }
                }
            }
            tdl->AddText(ImVec2(p0.x + 6, p0.y + H + 1), IM_COL32(130, 142, 166, 255), (AxisLabel(a, 2, 0)).c_str());
            const std::string last = AxisLabel(a, 2, nt - 1); const float lw = ImGui::CalcTextSize(last.c_str()).x;
            tdl->AddText(ImVec2(p0.x + W - lw - 6, p0.y + H + 1), IM_COL32(130, 142, 166, 255), last.c_str());
        }
    }
    ImGui::EndChild();
    ImGui::SameLine(); vsplit("##splR", fracR, -1.0f, 0.08f, 0.40f, 0.18f); ImGui::SameLine();
    }      // showCubes
    ImGui::BeginChild("##hcright", ImVec2(sideR, topH), true);
    DrawKeyPanel(kModeAxis[mode], 1, data.services, svcOn, svcKey, sKeys, 2, svcFind, sizeof svcFind);
    ImGui::EndChild();
    {   // the border between the upper half and the tables: drag it up or down (double click: back to the default)
        ImGui::InvisibleButton("##splH", ImVec2(avail.x, 8.0f));
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (ImGui::IsItemActive()) fracTop = std::clamp(fracTop + ImGui::GetIO().MouseDelta.y / std::max(1.0f, avail.y), 0.15f, 0.80f);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) fracTop = 0.46f;
        const ImVec2 a0 = ImGui::GetItemRectMin(), b0 = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a0.x + 6, (a0.y + b0.y) * 0.5f - 1.5f), ImVec2(b0.x - 6, (a0.y + b0.y) * 0.5f + 1.5f), hot ? IM_COL32(120, 190, 255, 230) : IM_COL32(110, 125, 150, 110), 2.0f);
    }
    }      // showUpper

    // ---- bottom 40%: the chosen face as two tables ----
    lowerMin = ImGui::GetCursorScreenPos();
    static int faceExport = 0;      // 1 = the money table, 2 = the quantity table
    static bool totalsOnly = false; // «ΣΥΝΟΛΑ»: no 2D table, just the rows' sums and the columns' sums, with their names
    ImGui::BeginChild("##hclow", ImVec2(0, 0), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    lowerMax = ImVec2(lowerMin.x + ImGui::GetWindowWidth(), lowerMin.y + ImGui::GetWindowHeight());
    {   char f0[96], f1[96], f2[96];
        std::snprintf(f0, sizeof f0, "%s × %s (βάθος: χρόνος)", kAxisName[0], kAxisName[1]); std::snprintf(f1, sizeof f1, "%s × Χρόνος (βάθος: %s)", kAxisName[0], kAxisName[1]);
        std::snprintf(f2, sizeof f2, "%s × Χρόνος (βάθος: %s)", kAxisName[1], kAxisName[0]);
        const char* faces[] = { f0, f1, f2 };
        const int shownDepth = afterEase == 2 ? pendingDepth : tableDepth;
        int fsel = shownDepth == 2 ? 0 : shownDepth == 1 ? 1 : 2;
        (void)faces;
        if (tableSlice >= a.n[tableDepth]) tableSlice = -1;
        if (tableSlice >= 0) {
            ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.55f, 1), "Μόνο %s: %s", kAxisName[tableDepth], AxisLabel(a, tableDepth, tableSlice).c_str());
            ImGui::SameLine(); if (ImGui::SmallButton("Όλο το βάθος")) tableSlice = -1;
        } else ImGui::TextDisabled("%s × %s · κάθε κελί: όλος ο άξονας «%s» μαζί (%s – %s) · αλλάζει από τον κύβο: γυρίστε τον, «Ισοπέδωση» ή «Προβολή»",
                                   kAxisName[tableRowAx], kAxisName[tableColAx], kAxisName[tableDepth], DateGr(from).c_str(), DateGr(to).c_str());
        if (inverse) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1), "· Αντίστροφη όψη: κόκκινο = δεν πούλησε"); }
    }
    if (a.n[0] && a.n[1]) {
        static Face fcache; static size_t fsig = 0; static bool fhave = false;
        {   size_t sg = (size_t)ver * 1000003u + data.cells.size() + (inverse ? 7 : 0) + (size_t)mode * 13 + (size_t)unit * 17 + std::hash<std::string>()(from + to) + (size_t)loadedSrc * 7919u;
            for (int part : { tableDepth, tableRowAx, tableColAx, tableSlice + 2 }) sg = sg * 1099511628211ull + (size_t)(part + 1);      // every part of WHICH face counts, one after the other
            for (auto* k : a.u) sg = sg * 31 + (size_t)k->id;      // what is really on the axes now (the lever / panels may change the sets later in the frame)
            for (auto* k : a.s) sg = sg * 37 + (size_t)k->id;
            if (!fhave || sg != fsig) { fcache = BuildFace(a, tableDepth, tableRowAx, tableColAx, tableSlice); fsig = sg; fhave = true; } }
        const Face& f = fcache;
        if (faceExport) {
            const int what = faceExport; faceExport = 0;          // 3 = the one table: money and quantity, a sheet each
            auto sheet = [&](bool money) {
                xlsx::Sheet sh; sh.name = money ? "Χρήματα" : std::string("Ποσότητα (") + kQtyWord[mode] + ")"; sh.freezeRows = 1; sh.freezeCols = 1;
                std::vector<xlsx::Cell> h = { xlsx::T(std::string(kAxisName[f.rowAx]) + " \\ " + kAxisName[f.colAx], xlsx::Header) };
                for (int c = 0; c < f.C; c++) h.push_back(xlsx::T(AxisLabel(a, f.colAx, c), xlsx::Header));
                h.push_back(xlsx::T("Σύνολο", xlsx::Header)); sh.rows.push_back(h);
                for (int r = 0; r < f.R; r++) {
                    std::vector<xlsx::Cell> row = { xlsx::T(AxisLabel(a, f.rowAx, r)) };
                    for (int c = 0; c < f.C; c++) { const size_t k = (size_t)r * f.C + c; row.push_back(money ? xlsx::N(f.m[k], xlsx::Money) : xlsx::N((double)f.q[k], xlsx::Int)); }
                    row.push_back(money ? xlsx::N(f.rsm[r], xlsx::SumMoney) : xlsx::N((double)f.rsq[r], xlsx::SumInt));
                    sh.rows.push_back(row);
                }
                std::vector<xlsx::Cell> sum = { xlsx::T("Σύνολο", xlsx::SumLabel) };
                for (int c = 0; c < f.C; c++) sum.push_back(money ? xlsx::N(f.csm[c], xlsx::SumMoney) : xlsx::N((double)f.csq[c], xlsx::SumInt));
                sum.push_back(money ? xlsx::N(f.allM, xlsx::SumMoney) : xlsx::N((double)f.allQ, xlsx::SumInt));
                sh.rows.push_back(sum);
                return sh; };
            const std::string face = std::string(kAxisName[f.rowAx]) + " × " + kAxisName[f.colAx];
            const std::string depthText = tableSlice >= 0 ? std::string("μόνο ") + kAxisName[tableDepth] + ": " + AxisLabel(a, tableDepth, tableSlice) : std::string("άθροισμα όλου του άξονα «") + kAxisName[tableDepth] + "»";
            const std::string title = std::string("Ιστορικό & Ανάλυση - ") + kModeTab[mode] + " - " + face;
            std::vector<xlsx::Sheet> sheets;
            if (what == 1 || what == 3) sheets.push_back(sheet(true));
            if (what == 2 || what == 3) sheets.push_back(sheet(false));
            sheets.push_back(ExportInfoSheet(title, { { "Διάστημα", DateGr(from) + " – " + DateGr(to) }, { "Βήμα χρόνου", kUnits[unit] },
                { "Πλευρά", face }, { "Βάθος", depthText }, { "Όψη", inverse ? "Αντίστροφη (ό,τι δεν πουλάει)" : "Κανονική" },
                { "Επιλογή", std::to_string(a.n[0]) + " πελάτες, " + std::to_string(a.n[1]) + " " + kModeAxis[mode] } }));
            SaveWorkbook(title, sheets);
        }
        const ImVec2 av = ImGui::GetContentRegionAvail();
        const bool preparing = anim == 1 || anim == 2 || afterEase == 1 || afterEase == 2 || easeT < 1.0f && afterEase != 0;      // a new face is being made: turning, collapsing, flying in
        static float tAlphaSm = 1.0f;
        const float tTarget = preparing ? 0.10f : anim == 3 ? 0.10f + 0.90f * Ease(animT * 2.5f) : 1.0f;
        tAlphaSm = Approach(tAlphaSm, tTarget, preparing ? 7.0f : 10.0f, ImGui::GetIO().DeltaTime);
        if (std::fabs(tAlphaSm - tTarget) < 0.004f) tAlphaSm = tTarget;
        const float tAlpha = tAlphaSm;
        const float flash = anim == 3 ? 1.0f - Ease(animT) : 0.0f;
        const ImVec2 t0 = ImGui::GetCursorScreenPos();
        // one table, like every other list (its own enlarge-to-sheet button in «⋯»); the green Excel: the whole face, every column, money and quantity
        const float usable = av.x;
        const float sh = av.y - ImGui::GetFrameHeightWithSpacing();
        const float xbw = ImGui::CalcTextSize("Excel").x + ImGui::GetFrameHeight() * 0.82f + 14;
        (void)xbw;
        (void)flash; (void)resetScroll;
        DrawFaceList(f, a, ImVec2(usable, sh));
        DrawHitPopup(false);
        if (tAlpha < 1.0f) ImGui::GetForegroundDrawList()->AddRectFilled(t0, lowerMax, WithAlpha(ImGui::GetColorU32(ImGuiCol_WindowBg), 0.92f * (1.0f - tAlpha)));
        if (preparing || anim == 3) {      // loading, on top of the faded tables
            ImDrawList* ldl = ImGui::GetForegroundDrawList(); const ImVec2 c((t0.x + lowerMax.x) * 0.5f, (t0.y + lowerMax.y) * 0.5f - 10.0f); const float tm = (float)ImGui::GetTime();
            for (int i = 0; i < 10; i++) { const float ang = tm * 5.0f - (float)i * 0.45f; ldl->AddCircleFilled(ImVec2(c.x + std::cos(ang) * 16.0f, c.y + std::sin(ang) * 16.0f), 3.2f - 0.22f * (float)i, IM_COL32(140, 200, 255, (int)(255 - 22 * i))); }
            const char* msg = "Ετοιμάζεται ο νέος πίνακας…"; const ImVec2 ts = ImGui::CalcTextSize(msg);
            ldl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y + 28.0f), IM_COL32(200, 215, 240, 255), msg);
        }
    }
    ImGui::EndChild();
}