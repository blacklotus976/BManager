// Formula columns of the lists: storage (sheets.ini) and the formula language. See ListSheet.h.
#include "ListSheet.h"
#include "AppCore.h"
#include "ListView.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>

// ---- storage ----------------------------------------------------------------------------------------------------------
// sheets.ini, one formula column per line:  list id <TAB> name <TAB> colour (hex) <TAB> format <TAB> formula
// From «# v2» on, formulas are saved with the columns' names; an older file had letters in the list's definition order.
static std::string g_sheetPath;
static std::map<std::string, std::vector<SheetCol>> g_sheets;
static std::map<std::string, std::string> g_rowSums;                          // list -> its own row total formula
static std::map<std::string, std::map<std::string, std::string>> g_cells;    // list -> "row,col" -> what was written
static int g_sheetGen = 1;

static std::string SheetEsc(const std::string& s) {
    std::string o; for (char c : s) { if (c == '\t') o += "\\t"; else if (c == '\n') o += "\\n"; else if (c == '\\') o += "\\\\"; else o += c; } return o;
}
static std::string SheetUnesc(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size()) { const char n = s[++i]; o += n == 't' ? '\t' : n == 'n' ? '\n' : n; }
        else o += s[i];
    }
    return o;
}
void SheetLoad(const std::string& path) {
    g_sheetPath = path; g_sheets.clear(); g_rowSums.clear(); g_cells.clear();
    std::ifstream f(std::filesystem::u8path(path)); std::string line; bool v2 = false;
    while (std::getline(f, line)) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "# v2") { v2 = true; continue; }
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> p; size_t a = 0;
        for (int k = 0; k < 4; k++) { const size_t b = line.find('\t', a); if (b == std::string::npos) break; p.push_back(line.substr(a, b - a)); a = b + 1; }
        if (p.size() < 4) continue;
        p.push_back(line.substr(a));
        if (p[1] == "#rowsum") { g_rowSums[SheetUnesc(p[0])] = SheetUnesc(p[4]); continue; }
        if (p[1].rfind("#cell ", 0) == 0) { g_cells[SheetUnesc(p[0])][p[1].substr(6)] = SheetUnesc(p[4]); continue; }
        SheetCol c; c.name = SheetUnesc(p[1]); c.color = (unsigned)std::strtoul(p[2].c_str(), nullptr, 16); c.fmt = std::atoi(p[3].c_str()); c.expr = SheetUnesc(p[4]);
        c.legacy = !v2;
        g_sheets[SheetUnesc(p[0])].push_back(c);
    }
    g_sheetGen++;
}
void SheetSave() {
    if (g_sheetPath.empty()) return;
    std::ofstream f(std::filesystem::u8path(g_sheetPath), std::ios::trunc);
    f << "# The formula columns of the lists (made in a list's spreadsheet view). One per line:\n"
         "# list <TAB> name <TAB> colour <TAB> format <TAB> formula (columns by [name], so moving a column never changes a result)\n"
         "# v2\n";
    for (auto& [id, cols] : g_sheets)
        for (auto& c : cols) { char col[16]; std::snprintf(col, sizeof col, "%08X", c.color);
            f << SheetEsc(id) << '\t' << SheetEsc(c.name) << '\t' << col << '\t' << c.fmt << '\t' << SheetEsc(c.expr) << '\n'; }
    // a table's own row total, and its free cells (name #rowsum / #cell row,col)
    for (auto& [id, e] : g_rowSums) if (!e.empty()) f << SheetEsc(id) << "\t#rowsum\t0\t0\t" << SheetEsc(e) << '\n';
    for (auto& [id, cells] : g_cells) for (auto& [at, v] : cells) if (!v.empty()) f << SheetEsc(id) << "\t#cell " << at << "\t0\t0\t" << SheetEsc(v) << '\n';
}
std::vector<SheetCol>& SheetColsOf(const std::string& listId) { return g_sheets[listId]; }
std::string& SheetRowSumOf(const std::string& listId) { return g_rowSums[listId]; }
std::map<std::string, std::string>& SheetCellsOf(const std::string& listId) { return g_cells[listId]; }
int SheetGen() { return g_sheetGen; }
void SheetTouch() { g_sheetGen++; SheetSave(); }

std::string SheetLetter(int i) {
    std::string s; i++;
    while (i > 0) { const int r = (i - 1) % 26; s.insert(s.begin(), (char)('A' + r)); i = (i - 1) / 26; }
    return s;
}
static int LetterIndex(const std::string& up) {            // "A" -> 0, "AA" -> 26; -1 when too long to be a column
    if (up.empty() || up.size() > 3) return -1;
    int idx = 0; for (char ch : up) idx = idx * 26 + (ch - 'A' + 1);
    return idx - 1;
}

// ---- numbers and dates as shown ------------------------------------------------------------------------------------------
bool SheetNumber(const std::string& t, double& v) {
    if (t.empty() || t == "—" || t == "-") return false;
    xlsx::Cell c; if (!xlsx::ParseShown(t, c) || !c.isNum || c.style == xlsx::Date) return false;
    v = c.num; if (t.find('%') != std::string::npos) v /= 100.0;
    return true;
}
std::string SheetFormat(double v, int fmt) {
    if (!std::isfinite(v)) return "#ΣΦΑΛΜΑ";
    if (fmt == 1) return Eur(v);
    char b[64];
    const bool whole = fmt == 2 || (fmt == 0 && std::fabs(v - std::round(v)) < 1e-9);
    if (whole) std::snprintf(b, sizeof b, "%.0f", std::round(v));
    else std::snprintf(b, sizeof b, "%.2f", v);
    std::string s = b; for (auto& ch : s) if (ch == '.') ch = ',';
    return s;
}
// days since 1970-01-01 (civil calendar) <-> y, m, d
static long DaysFrom(int y, int m, int d) {
    y -= m <= 2; const long era = (y >= 0 ? y : y - 399) / 400; const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}
static void CivilFrom(long z, int& y, int& m, int& d) {
    z += 719468; const long era = (z >= 0 ? z : z - 146096) / 146097; const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153; d = (int)(doy - (153 * mp + 2) / 5 + 1); m = (int)(mp < 10 ? mp + 3 : mp - 9); y = (int)(yoe + era * 400 + (m <= 2));
}
// "2026-12-08", "08.12.2026", "8/12/2026" (a time after it is ignored) -> days
static bool ParseDate(const std::string& s, long& days) {
    int a = 0, b = 0, c = 0; char s1 = 0, s2 = 0;
    if (std::sscanf(s.c_str(), "%d%c%d%c%d", &a, &s1, &b, &s2, &c) != 5 || s1 != s2 || !(s1 == '-' || s1 == '.' || s1 == '/')) return false;
    int y, m, d; if (a > 31) { y = a; m = b; d = c; } else { d = a; m = b; y = c; }
    if (m < 1 || m > 12 || d < 1 || d > 31 || y < 1900 || y > 2200) return false;
    days = DaysFrom(y, m, d); return true;
}
static std::string DateText(long days) { int y, m, d; CivilFrom(days, y, m, d); char b[16]; std::snprintf(b, sizeof b, "%02d.%02d.%04d", d, m, y); return b; }

// ---- UTF-8 text helpers (LEN, LEFT, MID... count letters, not bytes) -----------------------------------------------------
static std::vector<std::string> Chars(const std::string& s) {
    std::vector<std::string> o;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        o.push_back(s.substr(i, n)); i += n;
    }
    return o;
}
static std::string Join(const std::vector<std::string>& v, size_t from, size_t n) {
    std::string o; for (size_t i = from; i < v.size() && i < from + n; i++) o += v[i]; return o;
}
// upper / lower: Latin and Greek (the accented Greek letters keep their accent)
static std::string ChangeCase(const std::string& s, bool upper) {
    std::string o;
    for (auto& ch : Chars(s)) {
        if (ch.size() == 1) { o += (char)(upper ? std::toupper((unsigned char)ch[0]) : std::tolower((unsigned char)ch[0])); continue; }
        if (ch.size() == 2) {
            unsigned cp = ((unsigned char)ch[0] & 0x1F) << 6 | ((unsigned char)ch[1] & 0x3F);
            if (upper) { if (cp >= 0x3B1 && cp <= 0x3C9 && cp != 0x3C2) cp -= 32; else if (cp == 0x3C2) cp = 0x3A3;
                         else if (cp == 0x3AC) cp = 0x386; else if (cp >= 0x3AD && cp <= 0x3AF) cp -= 37; else if (cp == 0x3CC) cp = 0x38C; else if (cp == 0x3CD || cp == 0x3CE) cp -= 63; }
            else { if (cp >= 0x391 && cp <= 0x3A9) cp += 32; else if (cp == 0x386) cp = 0x3AC; else if (cp >= 0x388 && cp <= 0x38A) cp += 37; else if (cp == 0x38C) cp = 0x3CC; else if (cp == 0x38E || cp == 0x38F) cp += 63; }
            o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); continue;
        }
        o += ch;
    }
    return o;
}
std::string SheetFold(const std::string& s) {
    std::string low = ChangeCase(s, false), o;
    for (auto& ch : Chars(low)) {
        if (ch == "ά") o += "α"; else if (ch == "έ") o += "ε"; else if (ch == "ή") o += "η"; else if (ch == "ί" || ch == "ϊ" || ch == "ΐ") o += "ι";
        else if (ch == "ό") o += "ο"; else if (ch == "ύ" || ch == "ϋ" || ch == "ΰ") o += "υ"; else if (ch == "ώ") o += "ω"; else if (ch == "ς") o += "σ";
        else o += ch;
    }
    return o;
}
static std::string Proper(const std::string& s) {
    std::string o; bool start = true;
    for (auto& ch : Chars(s)) {
        const bool letter = ch.size() > 1 || std::isalpha((unsigned char)ch[0]);
        o += letter ? ChangeCase(ch, start) : ch; start = !letter;
    }
    return o;
}

// ---- the functions ---------------------------------------------------------------------------------------------------------
static const std::vector<SheetFnInfo> kFns = {
    { "SUM", "(τιμές ή στήλη C:C; ...)", "Αριθμοί", "Άθροισμα των τιμών. Με C:C: όλη η στήλη (όλες οι γραμμές της λίστας).", "SUM(C; D)    SUM(C:C)", "αθροισμα συνολο προσθεση total add plus" },
    { "AVERAGE", "(τιμές ή C:C; ...)", "Αριθμοί", "Μέσος όρος.", "AVERAGE(C:C)", "μεσος ορος μεσο avg mean" },
    { "MIN", "(τιμές ή C:C; ...)", "Αριθμοί", "Η μικρότερη τιμή.", "MIN(C; 100)", "ελαχιστο μικροτερο minimum" },
    { "MAX", "(τιμές ή C:C; ...)", "Αριθμοί", "Η μεγαλύτερη τιμή.", "MAX(C:C)", "μεγιστο μεγαλυτερο maximum" },
    { "COUNT", "(τιμές ή C:C; ...)", "Αριθμοί", "Πόσες από τις τιμές είναι αριθμοί.", "COUNT(C:C)", "πληθος μετρηση ποσα number" },
    { "COUNTA", "(τιμές ή C:C; ...)", "Αριθμοί", "Πόσες τιμές δεν είναι κενές.", "COUNTA(B:B)", "πληθος μη κενα" },
    { "COUNTBLANK", "(C:C)", "Αριθμοί", "Πόσα κενά κελιά.", "COUNTBLANK(E:E)", "κενα αδεια empty" },
    { "PRODUCT", "(τιμές; ...)", "Αριθμοί", "Γινόμενο των τιμών.", "PRODUCT(C; D; 1,24)", "γινομενο πολλαπλασιασμος multiply times" },
    { "SUMPRODUCT", "(C:C; D:D)", "Στήλες", "Πολλαπλασιάζει τις στήλες γραμμή-γραμμή και αθροίζει (π.χ. ποσότητα × τιμή).", "SUMPRODUCT(C:C; D:D)", "ποσοτητα τιμη" },
    { "MEDIAN", "(τιμές ή C:C)", "Αριθμοί", "Η μεσαία τιμή (διάμεσος).", "MEDIAN(C:C)", "διαμεσος μεσαια" },
    { "STDEV", "(τιμές ή C:C)", "Αριθμοί", "Τυπική απόκλιση (δείγματος).", "STDEV(C:C)", "αποκλιση διασπορα deviation" },
    { "LARGE", "(C:C; k)", "Στήλες", "Η k-οστή μεγαλύτερη τιμή της στήλης.", "LARGE(C:C; 2)", "δευτερο top" },
    { "SMALL", "(C:C; k)", "Στήλες", "Η k-οστή μικρότερη τιμή της στήλης.", "SMALL(C:C; 1)", "bottom" },
    { "RANK", "(τιμή; C:C; [1 = από το μικρό])", "Στήλες", "Η θέση της τιμής στη στήλη (1 = η μεγαλύτερη).", "RANK(C; C:C)", "θεση καταταξη σειρα" },
    { "COUNTIF", "(C:C; κριτήριο)", "Στήλες", "Πόσες γραμμές της στήλης ταιριάζουν: \"Ιδιώτης\", \">100\", \"<>0\".", "COUNTIF(D:D; \"Ιδιώτης\")", "μετρηση συνθηκη" },
    { "SUMIF", "(C:C; κριτήριο; [D:D])", "Στήλες", "Άθροισμα των γραμμών που ταιριάζουν (της D:D αν δοθεί, αλλιώς της C:C).", "SUMIF(D:D; \"Ιδιώτης\"; F:F)", "αθροισμα συνθηκη" },
    { "AVERAGEIF", "(C:C; κριτήριο; [D:D])", "Στήλες", "Μέσος όρος των γραμμών που ταιριάζουν.", "AVERAGEIF(C:C; \">0\")", "μεσος συνθηκη" },
    { "ABS", "(x)", "Αριθμοί", "Απόλυτη τιμή (χωρίς πρόσημο).", "ABS(C - D)", "απολυτη" },
    { "SIGN", "(x)", "Αριθμοί", "Το πρόσημο: 1, 0 ή -1.", "SIGN(C - D)", "προσημο sing θετικο αρνητικο" },
    { "ROUND", "(x; δεκαδικά)", "Αριθμοί", "Στρογγυλοποίηση.", "ROUND(C / 3; 2)", "στρογγυλοποιηση στρογγυλο" },
    { "ROUNDUP", "(x; δεκαδικά)", "Αριθμοί", "Στρογγυλοποίηση προς τα πάνω.", "ROUNDUP(C; 0)", "πανω" },
    { "ROUNDDOWN", "(x; δεκαδικά)", "Αριθμοί", "Στρογγυλοποίηση προς τα κάτω.", "ROUNDDOWN(C; 0)", "κατω" },
    { "TRUNC", "(x; [δεκαδικά])", "Αριθμοί", "Κόβει τα δεκαδικά (χωρίς στρογγυλοποίηση).", "TRUNC(C)", "κοψιμο" },
    { "INT", "(x)", "Αριθμοί", "Ο ακέραιος (προς τα κάτω).", "INT(C / 12)", "ακεραιο integer" },
    { "CEILING", "(x; [βήμα])", "Αριθμοί", "Προς τα πάνω στο πολλαπλάσιο του βήματος.", "CEILING(C; 5)", "ταβανι" },
    { "FLOOR", "(x; [βήμα])", "Αριθμοί", "Προς τα κάτω στο πολλαπλάσιο του βήματος.", "FLOOR(C; 5)", "πατωμα" },
    { "MOD", "(x; διαιρέτης)", "Αριθμοί", "Το υπόλοιπο της διαίρεσης.", "MOD(C; 2)", "υπολοιπο" },
    { "SQRT", "(x)", "Αριθμοί", "Τετραγωνική ρίζα.", "SQRT(C)", "ριζα root" },
    { "POWER", "(x; εκθέτης)", "Αριθμοί", "Δύναμη (το ίδιο με x ^ εκθέτης).", "POWER(C; 2)", "δυναμη τετραγωνο" },
    { "EXP", "(x)", "Αριθμοί", "e στη δύναμη x.", "EXP(1)", "εκθετικο" },
    { "LN", "(x)", "Αριθμοί", "Φυσικός λογάριθμος.", "LN(C)", "φυσικος" },
    { "LOG", "(x; [βάση])", "Αριθμοί", "Λογάριθμος (βάση 10 αν δεν δοθεί).", "LOG(C; 2)", "λογαριθμος" },
    { "LOG10", "(x)", "Αριθμοί", "Λογάριθμος με βάση 10.", "LOG10(C)", "δεκαδικος" },
    { "PI", "()", "Αριθμοί", "Ο αριθμός π.", "PI() * C ^ 2", "π κυκλος" },
    { "VALUE", "(κείμενο)", "Αριθμοί", "Το κείμενο ως αριθμός (\"12,50 €\" → 12,5).", "VALUE(D)", "μετατροπη" },
    { "LEN", "(κείμενο)", "Κείμενα", "Πόσα γράμματα έχει (μήκος).", "LEN(B)", "μηκος μεγεθος γραμματα size length chars" },
    { "UPPER", "(κείμενο)", "Κείμενα", "Όλα κεφαλαία.", "UPPER(B)", "κεφαλαια capitals" },
    { "LOWER", "(κείμενο)", "Κείμενα", "Όλα πεζά.", "LOWER(B)", "πεζα μικρα small" },
    { "PROPER", "(κείμενο)", "Κείμενα", "Κάθε λέξη με κεφαλαίο το πρώτο γράμμα.", "PROPER(B)", "κεφαλαιο λεξη" },
    { "TRIM", "(κείμενο)", "Κείμενα", "Χωρίς κενά στην αρχή και στο τέλος.", "TRIM(B)", "κενα καθαρισμα" },
    { "LEFT", "(κείμενο; n)", "Κείμενα", "Τα πρώτα n γράμματα.", "LEFT(B; 3)", "αριστερα αρχη πρωτα" },
    { "RIGHT", "(κείμενο; n)", "Κείμενα", "Τα τελευταία n γράμματα.", "RIGHT(E; 4)", "δεξια τελος τελευταια" },
    { "MID", "(κείμενο; από; n)", "Κείμενα", "n γράμματα από τη θέση «από».", "MID(B; 2; 3)", "μεση κομματι" },
    { "FIND", "(τι; πού)", "Κείμενα", "Η θέση του «τι» μέσα στο «πού» (0 αν δεν υπάρχει· με κεφαλαία/πεζά).", "FIND(\"@\"; F)", "θεση βρες" },
    { "SEARCH", "(τι; πού)", "Κείμενα", "Όπως FIND, χωρίς διάκριση κεφαλαίων/πεζών και τόνων.", "SEARCH(\"αθηνα\"; D)", "αναζητηση ψαξε" },
    { "SUBSTITUTE", "(κείμενο; παλιό; νέο)", "Κείμενα", "Αντικαθιστά κάθε «παλιό» με «νέο».", "SUBSTITUTE(E; \" \"; \"\")", "αντικατασταση αλλαγη" },
    { "REPLACE", "(κείμενο; από; n; νέο)", "Κείμενα", "Αντικαθιστά n γράμματα από τη θέση «από».", "REPLACE(E; 1; 3; \"+30\")", "αντικαταστασε" },
    { "REPT", "(κείμενο; n)", "Κείμενα", "Το κείμενο n φορές.", "REPT(\"*\"; C)", "επαναληψη repeat" },
    { "CONCAT", "(κείμενα; ...)", "Κείμενα", "Ενώνει κείμενα (το ίδιο με & ή +). Π.χ. [Email] & \" - γεια σου\".", "CONCAT(B; \" - \"; D)", "ενωση συνενωση join" },
    { "EXACT", "(α; β)", "Κείμενα", "1 αν είναι ακριβώς ίδια (με κεφαλαία/πεζά).", "EXACT(B; C)", "ιδια ακριβως" },
    { "FIXED", "(x; [δεκαδικά])", "Κείμενα", "Ο αριθμός ως κείμενο με τόσα δεκαδικά.", "FIXED(C; 1)", "μορφη text" },
    { "IF", "(συνθήκη; αν ναι; [αν όχι])", "Λογικά", "Διαλέγει τιμή με μια συνθήκη.", "IF(C > 100; \"μεγάλο\"; \"μικρό\")", "αν εαν συνθηκη" },
    { "IFERROR", "(τιμή; αν σφάλμα)", "Λογικά", "Η τιμή, ή η δεύτερη αν η πρώτη βγάζει σφάλμα.", "IFERROR(C / D; 0)", "λαθος" },
    { "AND", "(συνθήκες; ...)", "Λογικά", "1 αν ισχύουν όλες.", "AND(C > 0; D > 0)", "και ολα" },
    { "OR", "(συνθήκες; ...)", "Λογικά", "1 αν ισχύει έστω μία.", "OR(C = 0; D = 0)", "η καποιο" },
    { "XOR", "(συνθήκες; ...)", "Λογικά", "1 αν ισχύει μονός αριθμός από αυτές.", "XOR(C > 0; D > 0)", "αποκλειστικο" },
    { "NOT", "(συνθήκη)", "Λογικά", "Το αντίθετο.", "NOT(ISBLANK(F))", "οχι αντιθετο" },
    { "CHOOSE", "(n; α; β; ...)", "Λογικά", "Η n-οστή από τις τιμές.", "CHOOSE(C; \"ένα\"; \"δύο\")", "επιλογη διαλεξε" },
    { "ISBLANK", "(τιμή)", "Λογικά", "1 αν είναι κενό.", "ISBLANK(F)", "κενο αδειο" },
    { "ISNUMBER", "(τιμή)", "Λογικά", "1 αν είναι αριθμός.", "ISNUMBER(C)", "αριθμος" },
    { "ISTEXT", "(τιμή)", "Λογικά", "1 αν είναι κείμενο (όχι αριθμός, όχι κενό).", "ISTEXT(C)", "κειμενο" },
    { "ISERROR", "(τιμή)", "Λογικά", "1 αν βγάζει σφάλμα.", "ISERROR(C / D)", "σφαλμα" },
    { "TODAY", "()", "Ημερομηνίες", "Η σημερινή ημερομηνία.", "DAYS(TODAY(); O)", "σημερα σημερινη now" },
    { "DATE", "(έτος; μήνας; ημέρα)", "Ημερομηνίες", "Μια ημερομηνία.", "DATE(2026; 12; 31)", "ημερομηνια" },
    { "YEAR", "(ημερομηνία)", "Ημερομηνίες", "Το έτος.", "YEAR(O)", "ετος χρονια" },
    { "MONTH", "(ημερομηνία)", "Ημερομηνίες", "Ο μήνας (1-12).", "MONTH(O)", "μηνας" },
    { "DAY", "(ημερομηνία)", "Ημερομηνίες", "Η ημέρα του μήνα.", "DAY(O)", "μερα" },
    { "WEEKDAY", "(ημερομηνία)", "Ημερομηνίες", "Η ημέρα της εβδομάδας (1 = Δευτέρα ... 7 = Κυριακή).", "WEEKDAY(O)", "εβδομαδα" },
    { "DAYS", "(τέλος; αρχή)", "Ημερομηνίες", "Πόσες ημέρες από την «αρχή» ως το «τέλος».", "DAYS(TODAY(); O)", "ημερες διαφορα διαστημα" },
};
const std::vector<SheetFnInfo>& SheetFunctions() { return kFns; }
const SheetFnInfo* SheetFindFunction(const std::string& name) {
    std::string up = name; for (auto& c : up) c = (char)std::toupper((unsigned char)c);
    if (up == "AVG") up = "AVERAGE"; else if (up == "CONCATENATE") up = "CONCAT";
    for (auto& f : kFns) if (up == f.name) return &f;
    return nullptr;
}
const SheetFnInfo* SheetGuessFunction(const std::string& word) {
    const std::string w = SheetFold(word); if (w.size() < 2) return nullptr;
    for (auto& f : kFns) {                               // a word in its list: SIZE -> LEN, SING -> SIGN, ΜΗΚΟΣ -> LEN
        const std::string ws = " " + SheetFold(f.words) + " ";
        if (ws.find(" " + w + " ") != std::string::npos) return &f;
    }
    for (auto& f : kFns) if (SheetFold(f.name).rfind(w, 0) == 0) return &f;   // the start of its name
    return nullptr;
}

// texts may be quoted '…', «…», “…” or „…“ too (what a Greek keyboard or Word gives): turned into Excel's "…" before anything else
static std::string NormQuotes(const std::string& e) {
    static const std::pair<std::string, std::string> kQ[] = { {"'", "'"}, {"Â«", "Â»"}, {"â", "â"}, {"â", "â"} };
    std::string o;
    for (size_t p = 0; p < e.size();) {
        if (e[p] == '"') { const size_t q = e.find('"', p + 1); const size_t end = q == std::string::npos ? e.size() : q + 1; o += e.substr(p, end - p); p = end; continue; }
        if (e[p] == '[') { const size_t q = e.find(']', p); const size_t end = q == std::string::npos ? e.size() : q + 1; o += e.substr(p, end - p); p = end; continue; }
        bool done = false;
        for (auto& [a, b] : kQ) if (e.compare(p, a.size(), a) == 0) {
            const size_t q = e.find(b, p + a.size());
            if (q == std::string::npos) break;
            o += '"' + e.substr(p + a.size(), q - p - a.size()) + '"'; p = q + b.size(); done = true; break;
        }
        if (!done) o += e[p++];
    }
    return o;
}

// ---- letters <-> names -----------------------------------------------------------------------------------------------------
// walks a formula: strings are kept as they are, [names] and bare letters go through the callbacks; a word before «(» is a
// function, TRUE/FALSE stay, a word with digits (C2) stays (the parser explains it)
static std::string Rewrite(const std::string& e0, const std::function<std::string(const std::string&)>& onLetter,
                           const std::function<std::string(const std::string&)>& onName) {
    std::string o; const std::string e = NormQuotes(e0);
    for (size_t p = 0; p < e.size();) {
        const char c = e[p];
        if (c == '"') { const size_t q = e.find('"', p + 1); const size_t end = q == std::string::npos ? e.size() : q + 1; o += e.substr(p, end - p); p = end; continue; }
        if (c == '[') { const size_t q = e.find(']', p); if (q == std::string::npos) { o += e.substr(p); break; } o += onName(e.substr(p + 1, q - p - 1)); p = q + 1; continue; }
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            size_t q = p; while (q < e.size() && ((e[q] >= 'A' && e[q] <= 'Z') || (e[q] >= 'a' && e[q] <= 'z') || (e[q] >= '0' && e[q] <= '9'))) q++;
            const std::string w = e.substr(p, q - p); size_t r = q; while (r < e.size() && e[r] == ' ') r++;
            std::string up = w; for (auto& ch : up) ch = (char)std::toupper((unsigned char)ch);
            const bool isFn = r < e.size() && e[r] == '(';
            const bool letters = std::all_of(up.begin(), up.end(), [](char ch) { return ch >= 'A' && ch <= 'Z'; });
            size_t ld = 0; while (ld < up.size() && up[ld] >= 'A' && up[ld] <= 'Z') ld++;
            const bool cellRef = !isFn && ld > 0 && ld < up.size() && std::all_of(up.begin() + ld, up.end(), [](char ch) { return ch >= '0' && ch <= '9'; });   // E2: column E, row 2
            if (cellRef) o += onLetter(up.substr(0, ld)) + up.substr(ld);
            else if (isFn || up == "TRUE" || up == "FALSE" || !letters) o += w; else o += onLetter(up);
            p = q; continue;
        }
        o += c; p++;
    }
    return o;
}
static std::string NameOf(int idx, const SheetRefs& refs, const std::vector<SheetCol>& cols) {
    const int nb = (int)refs.names.size();
    if (idx >= 0 && idx < nb) return refs.names[idx];
    if (idx >= nb && idx - nb < (int)cols.size()) return cols[idx - nb].name;
    return std::string();
}
static int IndexOf(const std::string& name, const SheetRefs& refs, const std::vector<SheetCol>& cols) {
    for (size_t i = 0; i < refs.names.size(); i++) if (CmpText(refs.names[i], name) == 0) return (int)i;
    for (size_t k = 0; k < cols.size(); k++) if (CmpText(cols[k].name, name) == 0) return (int)(refs.names.size() + k);
    return -1;
}
std::string SheetToNames(const std::string& expr, const SheetRefs& refs, const std::vector<SheetCol>& cols) {
    return Rewrite(expr,
        [&](const std::string& L) { const std::string n = NameOf(LetterIndex(L), refs, cols); return n.empty() ? L : "[" + n + "]"; },
        [&](const std::string& n) { const int i = IndexOf(n, refs, cols); return "[" + (i >= 0 ? NameOf(i, refs, cols) : n) + "]"; });
}
std::string SheetToLetters(const std::string& expr, const SheetRefs& refs, const std::vector<SheetCol>& cols) {
    return Rewrite(expr, [](const std::string& L) { return L; },
        [&](const std::string& n) { const int i = IndexOf(n, refs, cols); return i >= 0 ? SheetLetter(i) : "[" + n + "]"; });
}
void SheetRenameRefs(std::vector<SheetCol>& cols, const std::string& from, const std::string& to) {
    for (auto& c : cols) c.expr = Rewrite(c.expr, [](const std::string& L) { return L; },
        [&](const std::string& n) { return CmpText(n, from) == 0 ? "[" + to + "]" : "[" + n + "]"; });
}
std::vector<std::string> SheetUsersOf(const std::vector<SheetCol>& cols, const std::string& name) {
    std::vector<std::string> out;
    for (auto& c : cols) { bool uses = false;
        Rewrite(c.expr, [](const std::string& L) { return L; }, [&](const std::string& n) { if (CmpText(n, name) == 0) uses = true; return n; });
        if (uses && CmpText(c.name, name) != 0) out.push_back(c.name); }
    return out;
}
std::string SheetCheckName(const std::string& name, const SheetRefs& refs, const std::vector<SheetCol>& cols, int self) {
    std::string t = name; while (!t.empty() && t.back() == ' ') t.pop_back(); while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    if (t.empty()) return "Η στήλη χρειάζεται όνομα.";
    if (t.find_first_of("[]\"\t") != std::string::npos) return "Το όνομα δεν μπορεί να έχει [ ] ή εισαγωγικά.";
    if (t.size() > 60) return "Πολύ μεγάλο όνομα.";
    for (auto& n : refs.names) if (CmpText(n, t) == 0) return "Υπάρχει ήδη στήλη της λίστας με αυτό το όνομα.";
    for (size_t k = 0; k < cols.size(); k++) if ((int)k != self && CmpText(cols[k].name, t) == 0) return "Υπάρχει ήδη στήλη με τύπο με αυτό το όνομα.";
    return std::string();
}

// ---- the formula language ------------------------------------------------------------------------------------------------
namespace {
struct V { bool num = false, blank = false; double n = 0; std::string s; const std::vector<SheetVal>* range = nullptr; int rangeCol = -1; };
struct Fail { std::string why; };
const std::vector<SheetVal> kNoRows;

static const size_t kNoRow = (size_t)-1;                 // a free cell: on no row of the list
class Eval {
public:
    // check = only the formula's shape is checked: every cell is blank, nothing in the data is an error
    Eval(const SheetRefs& r, const std::vector<SheetCol>& cols, int self, SheetCalc* calc, size_t row, bool check)
        : refs_(r), cols_(cols), self_(self), calc_(calc), row_(row), check_(check) {}
    V Run(const std::string& expr) {
        src_ = NormQuotes(expr); p_ = 0;
        Skip(); if (p_ < src_.size() && src_[p_] == '=') p_++;
        Skip(); if (p_ >= src_.size()) throw Fail{ "κενός τύπος" };
        V v = Cmp(); Skip();
        if (p_ < src_.size()) {
            if (src_[p_] == ')') throw Fail{ "περισσεύει μια «)»" };
            throw Fail{ "δεν καταλαβαίνω το «" + src_.substr(p_, 12) + "»" };
        }
        if (v.range) throw Fail{ "μια ολόκληρη στήλη (C:C) μπαίνει μόνο μέσα σε συνάρτηση, π.χ. SUM(C:C)" };
        return v;
    }
private:
    const SheetRefs& refs_; const std::vector<SheetCol>& cols_; int self_; SheetCalc* calc_; size_t row_; bool check_;
    std::string src_; size_t p_ = 0;

    void Skip() { while (p_ < src_.size() && (src_[p_] == ' ' || src_[p_] == '\t')) p_++; }
    bool Eat(const char* t) { Skip(); const size_t n = std::strlen(t); if (src_.compare(p_, n, t) == 0) { p_ += n; return true; } return false; }
    bool Sep() { return Eat(";") || Eat(","); }
    [[noreturn]] static void Whole() { throw Fail{ "μια ολόκληρη στήλη (C:C) μπαίνει μόνο σε συναρτήσεις όπως SUM, COUNTIF, SUMPRODUCT" }; }
    double Num(const V& v) const {
        if (v.range) Whole();
        if (v.num) return v.n;
        if (v.blank || v.s.empty()) return 0;
        double d; if (SheetNumber(v.s, d)) return d;
        long days; if (ParseDate(v.s, days)) return (double)days;
        if (check_) return 0;
        throw Fail{ "«" + v.s + "» δεν είναι αριθμός" };
    }
    static std::string Str(const V& v) { if (v.range) Whole(); return v.num ? SheetFormat(v.n, 0) : v.s; }
    static V N(double d) { V v; v.num = true; v.n = d; return v; }
    static V S(const std::string& s) { V v; v.s = s; v.blank = s.empty(); return v; }
    static bool Truth(const V& v) { if (v.range) Whole(); if (v.num) return v.n != 0; double d; if (SheetNumber(v.s, d)) return d != 0; return !v.s.empty(); }
    static V FromVal(const SheetVal& sv) { V v; if (sv.isNum) { v.num = true; v.n = sv.num; } else { v.s = sv.text; v.blank = v.s.empty(); } return v; }
    void DataFail(const std::string& why) const { if (!check_) throw Fail{ why }; }
    double Div(double a, double d) const { if (d == 0) { DataFail("διαίρεση με το 0"); return 0; } return a / d; }

    V Cmp() {
        V a = Add();
        for (;;) {
            Skip();
            const char* ops[] = { "<=", ">=", "<>", "=", "<", ">" }; int op = -1;
            for (int i = 0; i < 6; i++) if (Eat(ops[i])) { op = i; break; }
            if (op < 0) return a;
            V b = Add();
            const int c = Compare(a, b);
            const bool r = op == 0 ? c <= 0 : op == 1 ? c >= 0 : op == 2 ? c != 0 : op == 3 ? c == 0 : op == 4 ? c < 0 : c > 0;
            a = N(r ? 1 : 0);
        }
    }
    int Compare(const V& a, const V& b) const {
        double x, y;
        const bool nums = (a.num || a.blank || SheetNumber(Str(a), x)) && (b.num || b.blank || SheetNumber(Str(b), y));
        if (nums) { x = Num(a); y = Num(b); return x < y ? -1 : x > y ? 1 : 0; }
        long da, db; if (ParseDate(Str(a), da) && ParseDate(Str(b), db)) return da < db ? -1 : da > db ? 1 : 0;
        return CmpText(Str(a), Str(b));
    }
    V Add() {
        V a = Mul();
        for (;;) {
            if (Eat("+")) {                // numbers add up; if either side is a text (not a number or date), «+» joins them like «&»
                V b = Mul();
                auto isText = [](const V& v) { if (v.range || v.num || v.blank || v.s.empty()) return false; double d; long days; return !SheetNumber(v.s, d) && !ParseDate(v.s, days); };
                a = isText(a) || isText(b) ? S(Str(a) + Str(b)) : N(Num(a) + Num(b));
            }
            else if (Eat("-")) a = N(Num(a) - Num(Mul()));
            else if (Eat("&")) a = S(Str(a) + Str(Mul()));
            else return a;
        }
    }
    V Mul() {
        V a = Pow();
        for (;;) {
            if (Eat("*")) a = N(Num(a) * Num(Pow()));
            else if (Eat("/")) { const double d = Num(Pow()); a = N(Div(Num(a), d)); }
            else if (Eat("%")) a = N(Num(a) / 100.0);
            else return a;
        }
    }
    V Pow() { V a = Unary(); if (Eat("^")) return N(std::pow(Num(a), Num(Pow()))); return a; }
    V Unary() { if (Eat("-")) return N(-Num(Unary())); if (Eat("+")) return N(Num(Unary())); return Prim(); }

    // a column reference (by letter index): one cell of this row, or (after «:») the whole column
    void CheckRef(int idx) const {
        const int nb = (int)refs_.logical.size();
        if (idx < 0) throw Fail{ "δεν υπάρχει τέτοια στήλη" };
        if (idx < nb) return;
        const int k = idx - nb;
        if (k == self_) throw Fail{ "ένας τύπος δεν μπορεί να χρησιμοποιεί τη δική του στήλη" };
        if (k < (int)cols_.size() && k > self_) throw Fail{ "η στήλη " + SheetLetter(idx) + " («" + cols_[k].name + "») είναι μετά από αυτή: ένας τύπος βλέπει μόνο τις στήλες πριν από αυτόν" };
        if (k >= (int)cols_.size()) throw Fail{ "δεν υπάρχει στήλη " + SheetLetter(idx) };
    }
    V Cell(int idx) {
        if (row_ == kNoRow) return Range(idx);         // a free cell is on no row: a bare column is the whole column, SUM(G) = SUM(G:G)
        return CellAt(idx, row_);
    }
    // one cell by its row number as the sheet shows it (E2 = column E, 2nd row)
    V RowCell(int idx, long n) {
        if (n < 1) throw Fail{ "οι γραμμές αρχίζουν από το 1" };
        if (check_ || !calc_) { CheckRef(idx); V v; v.blank = true; return v; }
        if ((size_t)n > calc_->rows.size()) throw Fail{ "δεν υπάρχει γραμμή " + std::to_string(n) + " (η λίστα έχει " + std::to_string(calc_->rows.size()) + ")" };
        return CellAt(idx, (size_t)(n - 1));
    }
    long RowNumber() { long n = 0; bool any = false; while (p_ < src_.size() && src_[p_] >= '0' && src_[p_] <= '9') { n = n * 10 + (src_[p_++] - '0'); any = true; } return any ? n : -1; }
    V CellAt(int idx, size_t row) {
        CheckRef(idx);
        if (check_ || !calc_) { V v; v.blank = true; return v; }
        const size_t row_ = row;
        const int nb = (int)refs_.logical.size();
        if (idx < nb) {
            const auto& cells = calc_->rows[row_]; const int l = refs_.logical[idx];
            V v; v.s = l < (int)cells.size() ? cells[l] : std::string(); v.blank = v.s.empty();
            double d; if (SheetNumber(v.s, d)) { v.num = true; v.n = d; }
            return v;
        }
        const SheetVal& sv = calc_->Get(row_, idx - nb);
        if (!sv.err.empty()) throw Fail{ "η στήλη " + SheetLetter(idx) + " («" + cols_[idx - nb].name + "») έχει σφάλμα σε αυτή τη γραμμή" };
        return FromVal(sv);
    }
    V Range(int idx) {
        CheckRef(idx);
        V v; v.rangeCol = idx; v.range = (check_ || !calc_) ? &kNoRows : &calc_->Column(idx);
        return v;
    }
    int RefIndex() {                                   // a «[name]» or a letter: which column
        Skip();
        if (p_ < src_.size() && src_[p_] == '[') {
            const size_t e = src_.find(']', p_);
            if (e == std::string::npos) throw Fail{ "λείπει «]»" };
            const std::string name = src_.substr(p_ + 1, e - p_ - 1); p_ = e + 1;
            const int i = IndexOf(name, refs_, cols_);
            if (i < 0) throw Fail{ "δεν υπάρχει στήλη «" + name + "»" };
            return i;
        }
        std::string w; while (p_ < src_.size() && ((src_[p_] >= 'A' && src_[p_] <= 'Z') || (src_[p_] >= 'a' && src_[p_] <= 'z'))) w += (char)std::toupper((unsigned char)src_[p_++]);
        if (w.empty()) throw Fail{ "μετά το «:» χρειάζεται στήλη, π.χ. C:C" };
        const int i = LetterIndex(w); if (i < 0) throw Fail{ "δεν υπάρχει στήλη " + w };
        return i;
    }
    V RefOrRange(int idx) {
        Skip();
        if (p_ < src_.size() && src_[p_] == ':') {
            p_++; const int j = RefIndex();
            if (j != idx) throw Fail{ "μια περιοχή είναι μία ολόκληρη στήλη, π.χ. C:C (όχι " + SheetLetter(idx) + ":" + SheetLetter(j) + ")" };
            return Range(idx);
        }
        return Cell(idx);
    }
    V Prim() {
        Skip();
        if (p_ >= src_.size()) throw Fail{ "ο τύπος τελειώνει απότομα" };
        const char c = src_[p_];
        if (c == '(') { p_++; V v = Cmp(); if (!Eat(")")) throw Fail{ "λείπει «)»" }; return v; }
        if (c == '"') {
            p_++; std::string s;
            while (p_ < src_.size() && src_[p_] != '"') s += src_[p_++];
            if (p_ >= src_.size()) throw Fail{ "λείπει το κλείσιμο του «\"»" };
            p_++; return S(s);
        }
        if (c == '[') { const int i = RefIndex(); const long n = RowNumber(); return n >= 0 ? RowCell(i, n) : RefOrRange(i); }
        if ((c >= '0' && c <= '9') || c == '.') {
            std::string t;
            while (p_ < src_.size()) {
                const char d = src_[p_];
                if (d >= '0' && d <= '9') t += d;
                else if ((d == '.' || d == ',') && p_ + 1 < src_.size() && src_[p_ + 1] >= '0' && src_[p_ + 1] <= '9' && t.find('.') == std::string::npos) t += '.';
                else break;
                p_++;
            }
            if (t.empty()) throw Fail{ "μη έγκυρος αριθμός" };
            return N(std::atof(t.c_str()));
        }
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            std::string w; while (p_ < src_.size() && ((src_[p_] >= 'A' && src_[p_] <= 'Z') || (src_[p_] >= 'a' && src_[p_] <= 'z') || (src_[p_] >= '0' && src_[p_] <= '9'))) w += src_[p_++];
            std::string up = w; for (auto& ch : up) ch = (char)std::toupper((unsigned char)ch);
            Skip();
            if (p_ < src_.size() && src_[p_] == '(') {
                p_++;
                const SheetFnInfo* f = SheetFindFunction(up);
                if (!f) { const SheetFnInfo* g = SheetGuessFunction(up);
                          throw Fail{ "δεν υπάρχει συνάρτηση " + up + (g ? std::string(" — μήπως εννοείτε ") + g->name + g->args + ";" : std::string(" (δείτε τις «Συναρτήσεις»)")) }; }
                return Call(f->name);
            }
            if (up == "TRUE") return N(1);
            if (up == "FALSE") return N(0);
            {   size_t ld = 0; while (ld < up.size() && up[ld] >= 'A' && up[ld] <= 'Z') ld++;
                if (ld > 0 && ld < up.size() && std::all_of(up.begin() + ld, up.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) {
                    const int ci = LetterIndex(up.substr(0, ld));
                    if (ci < 0 || ci >= (int)(refs_.names.size() + cols_.size())) throw Fail{ "δεν υπάρχει στήλη " + up.substr(0, ld) };
                    return RowCell(ci, std::atol(up.c_str() + ld)); } }
            if (!std::all_of(up.begin(), up.end(), [](char ch) { return ch >= 'A' && ch <= 'Z'; }))
                throw Fail{ "«" + w + "»: οι στήλες γράφονται με γράμμα (C) ή με το όνομά τους σε αγκύλες ([Τιμή]), όχι σαν κελί του Excel (C2)" };
            const int idx = LetterIndex(up);
            if (idx < 0 || idx >= (int)(refs_.names.size() + cols_.size())) {
                const SheetFnInfo* g = SheetGuessFunction(up);
                if (g) throw Fail{ "«" + w + "»: μήπως εννοείτε τη συνάρτηση " + std::string(g->name) + g->args + ";" };
                throw Fail{ "δεν υπάρχει στήλη " + up + " · αν είναι κείμενο, σε εισαγωγικά: \"" + w + "\"" };
            }
            return RefOrRange(idx);
        }
        if ((unsigned char)c >= 0x80) throw Fail{ "οι στήλες γράφονται με γράμμα (C) ή με το όνομά τους σε αγκύλες ([Τιμή])· τα κείμενα σε εισαγωγικά: \"γεια σου\" (ή 'γεια σου')" };
        throw Fail{ std::string("δεν καταλαβαίνω το «") + c + "»" };
    }
    std::vector<V> Args() {
        std::vector<V> a; Skip();
        if (Eat(")")) return a;
        for (;;) {
            a.push_back(Cmp());
            if (Sep()) continue;
            if (Eat(")")) return a;
            throw Fail{ "λείπει «)» ή «;»" };
        }
    }
    // every number in the arguments (a whole column gives its rows' numbers; texts and blanks in a column are skipped)
    std::vector<double> Numbers(const std::vector<V>& a) const {
        std::vector<double> out;
        for (auto& v : a) {
            if (v.range) { for (auto& sv : *v.range) { if (!sv.err.empty()) { DataFail("η στήλη " + SheetLetter(v.rangeCol) + " έχει σφάλμα"); continue; } if (sv.isNum) out.push_back(sv.num); } }
            else out.push_back(Num(v));
        }
        return out;
    }
    static bool Matches(const SheetVal& sv, const std::string& crit) {
        std::string op, val = crit;
        for (const char* o : { "<=", ">=", "<>", "=", "<", ">" }) if (crit.rfind(o, 0) == 0) { op = o; val = crit.substr(std::strlen(o)); break; }
        double x = 0, y = 0; const bool nums = SheetNumber(val, y) && (sv.isNum ? (x = sv.num, true) : SheetNumber(sv.text, x));
        int c;
        if (nums) c = x < y ? -1 : x > y ? 1 : 0;
        else { if (!op.empty() && op != "=" && op != "<>") return false; c = CmpText(sv.isNum ? SheetFormat(sv.num, 0) : sv.text, val); }
        if (op.empty() || op == "=") return c == 0;
        return op == "<>" ? c != 0 : op == "<" ? c < 0 : op == ">" ? c > 0 : op == "<=" ? c <= 0 : c >= 0;
    }
    const std::vector<SheetVal>& RangeArg(const V& v, const std::string& f) const {
        if (!v.range) throw Fail{ f + ": εδώ χρειάζεται ολόκληρη στήλη, π.χ. C:C" };
        return *v.range;
    }
    // jumps over one argument (to the next ; , or the closing parenthesis at this depth)
    void SkipArg() {
        int depth = 0; bool q = false;
        for (; p_ < src_.size(); p_++) {
            const char c = src_[p_];
            if (q) { if (c == '"') q = false; continue; }
            if (c == '"') q = true;
            else if (c == '(') depth++;
            else if (c == ')') { if (depth == 0) return; depth--; }
            else if ((c == ';' || c == ',') && depth == 0) {
                const bool decimal = c == ',' && p_ > 0 && p_ + 1 < src_.size() && std::isdigit((unsigned char)src_[p_ - 1]) && std::isdigit((unsigned char)src_[p_ + 1]);
                if (!decimal) return;
            }
        }
    }
    // one argument that may fail: its value, or false (and the parser stands after it)
    bool TryArg(V& out) {
        const size_t at = p_;
        if (check_) { out = Cmp(); return true; }
        try { out = Cmp(); return true; }
        catch (const Fail&) { p_ = at; SkipArg(); return false; }
    }
    V Call(const std::string& f) {
        // the lazy ones: only what is needed is worked out (a division by 0 in the branch not taken is not an error)
        if (f == "IF") {
            V c = Cmp(); if (!Sep()) throw Fail{ "IF(συνθήκη; αν ναι; αν όχι)" };
            const bool took = check_ || Truth(c);
            V yes; if (took) yes = Cmp(); else SkipArg();
            V no = S("");
            if (Sep()) { if (!took || check_) no = Cmp(); else SkipArg(); }
            if (!Eat(")")) throw Fail{ "λείπει «)»" };
            return (check_ || took) ? yes : no;
        }
        if (f == "IFERROR" || f == "ISERROR") {
            V v; const bool ok = TryArg(v);
            if (f == "ISERROR") { if (!Eat(")")) throw Fail{ "ISERROR(τιμή)" }; return N(ok ? 0 : 1); }
            if (!Sep()) throw Fail{ "IFERROR(τιμή; αν σφάλμα)" };
            V alt; if (!ok || check_) alt = Cmp(); else SkipArg();
            if (!Eat(")")) throw Fail{ "λείπει «)»" };
            return ok ? v : alt;
        }
        std::vector<V> a = Args();
        auto need = [&](size_t lo, size_t hi) {
            if (a.size() < lo || a.size() > hi) { const SheetFnInfo* fi = SheetFindFunction(f); throw Fail{ f + ": λάθος πλήθος ορισμάτων · " + f + (fi ? fi->args : "") }; } };
        auto num = [&](size_t i) { return Num(a[i]); };
        auto str = [&](size_t i) { return Str(a[i]); };
        auto date = [&](size_t i) -> long {
            if (a[i].num) return (long)a[i].n;
            long d; if (ParseDate(Str(a[i]), d)) return d;
            if (!check_) throw Fail{ f + ": «" + Str(a[i]) + "» δεν είναι ημερομηνία" };
            return 0; };
        // numbers
        if (f == "SUM") { double s = 0; for (double x : Numbers(a)) s += x; return N(s); }
        if (f == "PRODUCT") { need(1, 99); double s = 1; for (double x : Numbers(a)) s *= x; return N(s); }
        if (f == "AVERAGE") { need(1, 99); auto v = Numbers(a); if (v.empty()) { DataFail("AVERAGE χωρίς αριθμούς"); return N(0); } double s = 0; for (double x : v) s += x; return N(s / v.size()); }
        if (f == "MIN" || f == "MAX") { need(1, 99); auto v = Numbers(a); if (v.empty()) return N(0); return N(f == "MIN" ? *std::min_element(v.begin(), v.end()) : *std::max_element(v.begin(), v.end())); }
        if (f == "MEDIAN") { need(1, 99); auto v = Numbers(a); if (v.empty()) { DataFail("MEDIAN χωρίς αριθμούς"); return N(0); } std::sort(v.begin(), v.end());
                             return N(v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2); }
        if (f == "STDEV") { need(1, 99); auto v = Numbers(a); if (v.size() < 2) { DataFail("STDEV θέλει τουλάχιστον 2 αριθμούς"); return N(0); }
                            double m = 0; for (double x : v) m += x; m /= v.size(); double s = 0; for (double x : v) s += (x - m) * (x - m); return N(std::sqrt(s / (v.size() - 1))); }
        if (f == "COUNT") { size_t n = 0; for (auto& v : a) { if (v.range) { for (auto& sv : *v.range) if (sv.isNum) n++; } else { double d; if (v.num || SheetNumber(v.s, d)) n++; } } return N((double)n); }
        if (f == "COUNTA" || f == "COUNTBLANK") { size_t n = 0, b = 0;
            for (auto& v : a) { if (v.range) { for (auto& sv : *v.range) (sv.isNum || !sv.text.empty() ? n : b)++; } else (v.num || !v.s.empty() ? n : b)++; }
            return N((double)(f == "COUNTA" ? n : b)); }
        if (f == "SUMPRODUCT") { need(1, 9);
            size_t len = 0; for (auto& v : a) if (v.range) len = std::max(len, v.range->size());
            if (!len) { double p = 1; for (size_t i = 0; i < a.size(); i++) p *= a[i].range ? 0 : num(i); return N(p); }
            double s = 0;
            for (size_t r = 0; r < len; r++) { double p = 1;
                for (auto& v : a) { if (v.range) { p *= r < v.range->size() && (*v.range)[r].isNum ? (*v.range)[r].num : 0; } else p *= Num(v); }
                s += p; }
            return N(s); }
        if (f == "LARGE" || f == "SMALL") { need(2, 2); auto v = Numbers({ a[0] }); const double k = std::round(num(1));
            if (k < 1 || k > (double)v.size()) { DataFail(f + ": δεν υπάρχει τόσο μεγάλη θέση"); return N(0); }
            std::sort(v.begin(), v.end()); return N(f == "SMALL" ? v[(size_t)k - 1] : v[v.size() - (size_t)k]); }
        if (f == "RANK") { need(2, 3); const double x = num(0); auto v = Numbers({ a[1] }); const bool asc = a.size() > 2 && num(2) != 0;
            size_t r = 1; for (double y : v) if (asc ? y < x : y > x) r++; return N((double)r); }
        if (f == "COUNTIF" || f == "SUMIF" || f == "AVERAGEIF") { need(2, f == "COUNTIF" ? 2 : 3);
            const auto& rg = RangeArg(a[0], f); const std::string crit = str(1);
            const std::vector<SheetVal>* sum = a.size() > 2 ? &RangeArg(a[2], f) : &rg;
            double s = 0; size_t n = 0;
            for (size_t r = 0; r < rg.size(); r++) if (Matches(rg[r], crit)) { n++; if (r < sum->size() && (*sum)[r].isNum) s += (*sum)[r].num; }
            if (f == "COUNTIF") return N((double)n);
            if (f == "SUMIF") return N(s);
            if (!n) { DataFail("AVERAGEIF: καμία γραμμή δεν ταιριάζει"); return N(0); }
            return N(s / n); }
        if (f == "ABS") { need(1, 1); return N(std::fabs(num(0))); }
        if (f == "SIGN") { need(1, 1); const double x = num(0); return N(x > 0 ? 1 : x < 0 ? -1 : 0); }
        if (f == "ROUND" || f == "ROUNDUP" || f == "ROUNDDOWN" || f == "TRUNC") { need(1, 2);
            const double k = std::pow(10.0, a.size() > 1 ? std::round(num(1)) : 0), x = num(0) * k;
            const double r = f == "ROUND" ? std::round(x) : f == "ROUNDUP" ? (x < 0 ? std::floor(x) : std::ceil(x)) : std::trunc(x);
            return N(r / k); }
        if (f == "INT") { need(1, 1); return N(std::floor(num(0))); }
        if (f == "CEILING" || f == "FLOOR") { need(1, 2); const double st = a.size() > 1 ? std::fabs(num(1)) : 1; if (st == 0) return N(0);
            return N((f == "CEILING" ? std::ceil(num(0) / st) : std::floor(num(0) / st)) * st); }
        if (f == "MOD") { need(2, 2); const double d = num(1); if (d == 0) { DataFail("διαίρεση με το 0"); return N(0); } const double x = num(0); return N(x - d * std::floor(x / d)); }
        if (f == "SQRT") { need(1, 1); const double x = num(0); if (x < 0) { DataFail("ρίζα αρνητικού"); return N(0); } return N(std::sqrt(x)); }
        if (f == "POWER") { need(2, 2); return N(std::pow(num(0), num(1))); }
        if (f == "EXP") { need(1, 1); return N(std::exp(num(0))); }
        if (f == "LN" || f == "LOG10" || f == "LOG") { need(1, f == "LOG" ? 2 : 1); const double x = num(0);
            if (x <= 0) { DataFail("λογάριθμος μη θετικού"); return N(0); }
            const double b = f == "LN" ? std::exp(1.0) : (a.size() > 1 ? num(1) : 10.0);
            if (b <= 0 || b == 1) { DataFail("λάθος βάση λογαρίθμου"); return N(0); }
            return N(std::log(x) / std::log(b)); }
        if (f == "PI") { need(0, 0); return N(3.14159265358979323846); }
        if (f == "VALUE") { need(1, 1); return N(num(0)); }
        // texts
        if (f == "LEN") { need(1, 1); return N((double)Chars(str(0)).size()); }
        if (f == "UPPER") { need(1, 1); return S(ChangeCase(str(0), true)); }
        if (f == "LOWER") { need(1, 1); return S(ChangeCase(str(0), false)); }
        if (f == "PROPER") { need(1, 1); return S(Proper(str(0))); }
        if (f == "TRIM") { need(1, 1); std::string s = str(0); const size_t x = s.find_first_not_of(" \t"), y = s.find_last_not_of(" \t"); return S(x == std::string::npos ? "" : s.substr(x, y - x + 1)); }
        if (f == "LEFT" || f == "RIGHT") { need(1, 2); auto ch = Chars(str(0)); const size_t n = (size_t)std::max(0.0, a.size() > 1 ? num(1) : 1);
                                           return S(f == "LEFT" ? Join(ch, 0, n) : Join(ch, ch.size() > n ? ch.size() - n : 0, n)); }
        if (f == "MID") { need(3, 3); auto ch = Chars(str(0)); const size_t st = (size_t)std::max(1.0, num(1)) - 1, n = (size_t)std::max(0.0, num(2)); return S(Join(ch, st, n)); }
        if (f == "FIND" || f == "SEARCH") { need(2, 2); std::string w = str(0), s = str(1); if (f == "SEARCH") { w = SheetFold(w); s = SheetFold(s); }
            const size_t at = s.find(w); return N(at == std::string::npos ? 0 : (double)Chars(s.substr(0, at)).size() + 1); }
        if (f == "SUBSTITUTE") { need(3, 3); std::string s = str(0); const std::string o = str(1), n = str(2); if (o.empty()) return S(s);
            for (size_t at = s.find(o); at != std::string::npos; at = s.find(o, at + n.size())) s.replace(at, o.size(), n); return S(s); }
        if (f == "REPLACE") { need(4, 4); auto ch = Chars(str(0)); const size_t st = (size_t)std::max(1.0, num(1)) - 1, n = (size_t)std::max(0.0, num(2));
            return S(Join(ch, 0, st) + str(3) + Join(ch, st + n, ch.size())); }
        if (f == "REPT") { need(2, 2); std::string s, t = str(0); const int n = (int)std::clamp(num(1), 0.0, 500.0); for (int i = 0; i < n; i++) s += t; return S(s); }
        if (f == "CONCAT") { std::string s; for (auto& v : a) { if (v.range) { for (auto& sv : *v.range) s += sv.text; } else s += Str(v); } return S(s); }
        if (f == "EXACT") { need(2, 2); return N(str(0) == str(1) ? 1 : 0); }
        if (f == "FIXED") { need(1, 2); const int d = a.size() > 1 ? (int)std::clamp(std::round(num(1)), 0.0, 10.0) : 2;
            char b[64]; std::snprintf(b, sizeof b, "%.*f", d, num(0)); std::string s = b; for (auto& ch : s) if (ch == '.') ch = ','; return S(s); }
        // logic
        if (f == "AND") { need(1, 99); bool r = true; for (auto& v : a) r = Truth(v) && r; return N(r ? 1 : 0); }
        if (f == "OR") { need(1, 99); bool r = false; for (auto& v : a) r = Truth(v) || r; return N(r ? 1 : 0); }
        if (f == "XOR") { need(1, 99); int n = 0; for (auto& v : a) n += Truth(v) ? 1 : 0; return N(n % 2); }
        if (f == "NOT") { need(1, 1); return N(Truth(a[0]) ? 0 : 1); }
        if (f == "CHOOSE") { need(2, 99); const int i = (int)std::round(num(0)); if (i < 1 || i >= (int)a.size()) { DataFail("CHOOSE: δεν υπάρχει τιμή " + std::to_string(i)); return S(""); } return a[i]; }
        if (f == "ISBLANK") { need(1, 1); return N(!a[0].num && a[0].s.empty() ? 1 : 0); }
        if (f == "ISNUMBER") { need(1, 1); double d; return N(a[0].num || SheetNumber(a[0].s, d) ? 1 : 0); }
        if (f == "ISTEXT") { need(1, 1); double d; return N(!a[0].num && !a[0].s.empty() && !SheetNumber(a[0].s, d) ? 1 : 0); }
        // dates
        if (f == "TODAY") { need(0, 0); const std::time_t t = std::time(nullptr); std::tm tm{};
#ifdef _WIN32
            localtime_s(&tm, &t);
#else
            localtime_r(&t, &tm);
#endif
            return S(DateText(DaysFrom(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday))); }
        if (f == "DATE") { need(3, 3); const int y = (int)num(0), m = (int)num(1), d = (int)num(2);
            const int mm = m - 1, y2 = y + (mm >= 0 ? mm / 12 : (mm - 11) / 12), m2 = ((mm % 12) + 12) % 12 + 1;
            return S(DateText(DaysFrom(y2, m2, 1) + d - 1)); }
        if (f == "YEAR" || f == "MONTH" || f == "DAY") { need(1, 1); int y, m, d; CivilFrom(date(0), y, m, d); return N(f == "YEAR" ? y : f == "MONTH" ? m : d); }
        if (f == "WEEKDAY") { need(1, 1); const long z = date(0); return N((double)(((z + 3) % 7 + 7) % 7 + 1)); }
        if (f == "DAYS") { need(2, 2); return N((double)(date(0) - date(1))); }
        throw Fail{ "δεν υπάρχει συνάρτηση " + f };
    }
};

SheetVal Work(const SheetRefs& refs, const std::vector<SheetCol>& cols, int k, SheetCalc* calc, size_t row) {
    SheetVal r;
    if (cols[k].expr.find_first_not_of(" \t\r\n=") == std::string::npos) return r;      // no formula yet: empty cells, not an error
    try {
        Eval e(refs, cols, k, calc, row, false);
        V v = e.Run(cols[k].expr);
        if (v.num) { if (!std::isfinite(v.n)) throw Fail{ "δεν βγαίνει αριθμός" }; r.isNum = true; r.num = v.n; r.text = SheetFormat(v.n, cols[k].fmt); }
        else r.text = v.s;
    } catch (const Fail& f) { r.err = f.why; r.text = "#ΣΦΑΛΜΑ"; }
    return r;
}
}

SheetVal SheetCellValue(const std::string& written, const SheetRefs& refs, const std::vector<SheetCol>& cols, const std::vector<std::vector<std::string>>& rows) {
    SheetVal r;
    const size_t a = written.find_first_not_of(" \t");
    if (a == std::string::npos) return r;
    if (written[a] != '=') { r.text = written; double d; if (SheetNumber(written, d)) { r.isNum = true; r.num = d; } return r; }
    try {
        SheetCalc calc(refs, cols, rows);
        Eval e(refs, cols, (int)cols.size(), &calc, kNoRow, false);
        V v = e.Run(written.substr(a));
        if (v.num) { if (!std::isfinite(v.n)) throw Fail{ "δεν βγαίνει αριθμός" }; r.isNum = true; r.num = v.n; r.text = SheetFormat(v.n, 0); }
        else r.text = v.s;
    } catch (const Fail& f) { r.err = f.why; r.text = "#ΣΦΑΛΜΑ"; }
    return r;
}

std::string SheetCheck(const std::string& expr, const SheetRefs& refs, const std::vector<SheetCol>& cols, int self) {
    try { Eval e(refs, cols, self, nullptr, 0, true); e.Run(expr); }
    catch (const Fail& f) { return f.why; }
    return std::string();
}

SheetCalc::SheetCalc(const SheetRefs& r, const std::vector<SheetCol>& c, const std::vector<std::vector<std::string>>& rw)
    : refs(r), cols(c), rows(rw), memo_(rw.size()) {}
const SheetVal& SheetCalc::Get(size_t i, int k) {
    while ((int)memo_[i].size() <= k) { SheetVal v = Work(refs, cols, (int)memo_[i].size(), this, i); memo_[i].push_back(std::move(v)); }
    return memo_[i][k];
}
const std::vector<SheetVal>& SheetCalc::Row(size_t i) { if (!cols.empty()) Get(i, (int)cols.size() - 1); return memo_[i]; }
const std::vector<SheetVal>& SheetCalc::Column(int idx) {
    auto it = ranges_.find(idx); if (it != ranges_.end()) return it->second;
    std::vector<SheetVal> out; out.reserve(rows.size());
    const int nb = (int)refs.logical.size();
    for (size_t i = 0; i < rows.size(); i++) {
        if (idx < nb) { SheetVal v; const int l = refs.logical[idx]; v.text = l < (int)rows[i].size() ? rows[i][l] : std::string();
                        double d; if (SheetNumber(v.text, d)) { v.isNum = true; v.num = d; } out.push_back(v); }
        else out.push_back(Get(i, idx - nb));
    }
    return ranges_[idx] = std::move(out);
}

const char* SheetHelp() {
    return "Στήλες: με το γράμμα τους (A, B, C...) ή με το όνομά τους σε αγκύλες: [Τιμή]. Ολόκληρη στήλη: C:C (π.χ. C / SUM(C:C))\n"
           "Πράξεις: + - * / ^ (δύναμη), % (ποσοστό), & (ένωση κειμένων), = <> < > <= >= (σύγκριση)\n"
           "Κείμενο σε εισαγωγικά: \"κάτι\". Δεκαδικά με τελεία ή κόμμα: 1,24. Ορίσματα με ; (ή ,)\n"
           "Ο τύπος κρατιέται με τα ονόματα των στηλών: αν μετακινήσετε μια στήλη αλλάζει μόνο το γράμμα της, όχι το αποτέλεσμα.";
}
