#pragma once
#include <string>

struct Service {
    int id = -1;
    std::string label;
    std::string code;                // ΚΩΔ: the office's own service code, free to edit (id is only the database's)
    std::string extra_notes;
    std::string created_at;
    double suggested_price = 0.0;   // catalog price hint; packages sum their components'
    double cost_price = 0.0;
    int qty = 1;                    // in a package: how many times it is included (suggested_price is then the line's total)
    double unit_price = 0.0;        // in a package: the price of one (its own, or the service's; scaled to a fixed package price)
    int partner_id = -1;            // the suggested partner who does it (a charge can name another); -1 none
    std::string partner_name;
    bool settled = false;           // «εκκαθαρισμένη»: a service settled with its partner (for the Εκκαθάριση logic later)
    double own_price = -1.0;        // in a package: the line's own price of one as stored (-1 = the service's price)        // what the service costs US by default (0 = not set); a charge can override it
};
