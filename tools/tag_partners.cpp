// Demo databases only: gives every service a suggested partner (one whose trade matches its name, else in turn), marks every
// other service «εκκαθαρισμένη», and names on each charge with no partner its service's one. Through the program's own code,
// so the audit log stays whole.   tag_partners <file.db> [more.db ...]
#include "SqliteConn.h"
#include <cstdio>
#include <string>
#include <vector>
#include <cctype>

static std::string Lower(std::string s) { for (auto& ch : s) ch = (char)std::tolower((unsigned char)ch); return s; }

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("tag_partners <file.db> [more.db ...]\n"); return 2; }
    for (int a = 1; a < argc; a++) {
        SqliteConn c(argv[a]);
        const auto parts = c.pagePartners("", false, SortSpec{}, 0, 1000000);
        if (parts.empty()) { std::printf("%s: no partners, nothing to do\n", argv[a]); continue; }
        int tagged = 0, k = 0;
        for (const Service& s : c.pageServices("", 0, 1000000, SortSpec{})) {
            if (s.partner_id <= 0) {
                int pick = -1;
                for (const Partner& p : parts) {           // a word of his trade (its first 5 letters) inside the service's name
                    std::string w, tr = p.trade + " ";
                    for (char ch : tr) { if (ch == ' ') { if (w.size() >= 5 && Lower(s.label).find(Lower(w.substr(0, 5))) != std::string::npos) pick = p.id; w.clear(); } else w += ch; }
                    if (pick > 0) break;
                }
                if (pick <= 0) pick = parts[k++ % parts.size()].id;
                if (c.setServicePartner(s.id, pick)) tagged++;
            }
            c.setServiceSettled(s.id, s.id % 2 == 1);
        }
        const int ch = c.tagChargesFromServices();
        std::printf("%s: %d services given a partner, %d charges named one\n", argv[a], tagged, ch);
    }
    return 0;
}
