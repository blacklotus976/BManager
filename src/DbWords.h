// The database's tables, columns and codes in the words the screens use (the history page, the Excel of everything).
#pragma once
#include <map>
#include <string>

inline const char* DbTableWord(const std::string& t) {                     // one record
    static const std::map<std::string, const char*> m = {
        {"charges", "Χρέωση"}, {"payments", "Πληρωμή"}, {"allocations", "Εξόφληση χρέωσης"}, {"receipts", "Απόδειξη"}, {"receipt_lines", "Γραμμή απόδειξης"},
        {"users", "Πελάτης"}, {"services", "Υπηρεσία"}, {"service_users", "Υπηρεσία πελάτη"}, {"master_services", "Πακέτο"},
        {"master_service_components", "Υπηρεσία πακέτου"}, {"payment_batches", "Ομάδα χρεώσεων"}, {"payment_plans", "Δόσεις"},
        {"joint_services", "Κοινόχρηστη υπηρεσία"}, {"joint_ops", "Κοινόχρηστη χρέωση"}, {"joint_shares", "Μερίδιο ενοίκου"},
        {"partners", "Συνεργάτης"}, {"partner_costs", "Κόστος συνεργάτη"}, {"partner_docs", "Παραστατικό συνεργάτη"},
        {"service_costs", "Κόστος υπηρεσίας"}, {"offers", "Προσφορά"}, {"offer_uses", "Χρήση προσφοράς"}, {"notes", "Σημείωση"},
        {"attachments", "Συνημμένο"}, {"buildings", "Πολυκατοικία"}, {"apartments", "Διαμέρισμα"}, {"residencies", "Κατοικία"},
        {"residents", "Ένοικος"}, {"managed_buildings", "Διαχείριση πολυκατοικίας"}, {"fund_moves", "Κίνηση αποθεματικού"},
        {"expense_shares", "Μερίδιο εξόδου"}, {"contracts", "Σύμβαση"}, {"contract_items", "Γραμμή σύμβασης"}, {"contract_cancels", "Ακύρωση σύμβασης"},
        {"contract_lines", "Συνεργάτης σύμβασης"}, {"contract_service_split", "Μοίρασμα σύμβασης"},
        {"monthly_bills", "Μηνιαία έξοδα"}, {"monthly_bill_reasons", "Αιτία εξόδου"}, {"bill_line_pays", "Πληρωμή εξόδου"}, {"bill_whole_paid", "Πληρωμένο μερίδιο μήνα"},
        {"deposit_limits", "Όριο αποθεματικού"}, {"building_partners", "Συνεργάτης πολυκατοικίας"}, {"building_expense_shortcuts", "Συντόμευση εξόδου"}, {"common_cost_shortcuts", "Κοινή συντόμευση εξόδου"},
        {"store_items", "Προϊόν αποθήκης"}, {"store_item_partners", "Προμηθευτής προϊόντος"}, {"store_moves", "Κίνηση αποθήκης"},
        {"service_items", "Προϊόν υπηρεσίας"}, {"package_items", "Προϊόν πακέτου"}, {"package_line_partners", "Συνεργάτης πακέτου"}, {"package_line_payout", "Κόστος πακέτου"},
        {"service_split", "Μοίρασμα υπηρεσίας"}, {"service_partner", "Συνεργάτης υπηρεσίας"}, {"settle_terms", "Όρος εκκαθάρισης"}, {"settle_costs", "Έξοδο εκκαθάρισης"},
        {"settlements", "Εκκαθάριση"}, {"settlement_lines", "Γραμμή εκκαθάρισης"}, {"user_deletions", "Διαγραφή πελάτη"}, {"record_deletions", "Διαγραφή εγγραφής"} };
    auto it = m.find(t); return it == m.end() ? "Εγγραφή" : it->second;
}

// a column's name in Greek (the database's own name when there is none)
inline std::string DbFieldWord(const std::string& k) {
    static const std::map<std::string, const char*> m = {
        {"id", "Κωδ."}, {"user_id", "Πελάτης"}, {"service_id", "Υπηρεσία"}, {"partner_id", "Συνεργάτης"}, {"apartment_id", "Διαμέρισμα"}, {"building_id", "Πολυκατοικία"},
        {"charge_date", "Ημ/νία"}, {"pay_date", "Ημ/νία πληρωμής"}, {"issue_date", "Ημ/νία έκδοσης"}, {"op_date", "Ημ/νία"}, {"date", "Ημ/νία"}, {"move_date", "Ημ/νία"}, {"doc_date", "Ημ/νία"},
        {"amount_due", "Ποσό"}, {"amount_paid", "Πληρώθηκε"}, {"balance", "Υπόλοιπο"}, {"amount", "Ποσό"}, {"total", "Σύνολο"},
        {"status", "Κατάσταση"}, {"direction", "Είδος (in: από πελάτη · out: κόστος μας)"}, {"notes", "Σημειώσεις"}, {"note", "Σημείωση"}, {"extra_notes", "Σημειώσεις"},
        {"label", "Όνομα"}, {"name", "Όνομα"}, {"full_name", "Όνομα"}, {"phone", "Τηλέφωνο"}, {"email", "Email"}, {"method", "Τρόπος"},
        {"charge_id", "Χρέωση"}, {"receipt_id", "Απόδειξη"}, {"contract_id", "Σύμβαση"}, {"joint_op_id", "Κοινόχρηστη χρέωση"}, {"op_id", "Κοινόχρηστη χρέωση"},
        {"payment_id", "Πληρωμή"}, {"batch_id", "Ομάδα χρεώσεων"}, {"bill_id", "Μηνιαία έξοδα"}, {"move_id", "Κίνηση αποθεματικού"}, {"allocation_id", "Εξόφληση"}, {"settlement_id", "Εκκαθάριση"}, {"offer_id", "Προσφορά"},
        {"master_service_id", "Πακέτο"}, {"reason_id", "Αιτία εξόδου"}, {"common_id", "Κοινή συντόμευση"}, {"cost_charge_id", "Χρέωση κόστους"}, {"source_partner_id", "Από συνεργάτη"}, {"client_building_id", "Κτίριο του πελάτη"},
        {"resolution_date", "Πότε οφείλεται"}, {"resolved_at", "Εξοφλήθηκε"}, {"resolved_date", "Έκλεισε"}, {"completed_on", "Ολοκληρώθηκε"},
        {"qty", "Ποσότητα"}, {"final_qty", "Τελική ποσότητα"}, {"min_stock", "Όριο"}, {"item_id", "Προϊόν"}, {"kind", "Είδος"}, {"ym", "Μήνας"}, {"unit_cost", "Κόστος μονάδας"}, {"suggested_cost", "Προτεινόμενο κόστος"},
        {"address", "Διεύθυνση"}, {"area", "Περιοχή"}, {"postal_code", "ΤΚ"}, {"afm", "ΑΦΜ"}, {"iban", "IBAN"}, {"trade", "Ειδικότητα"}, {"manager_name", "Διαχειριστής"},
        {"own_address", "Διεύθυνση"}, {"own_area", "Περιοχή"}, {"own_postal_code", "ΤΚ"}, {"code", "Κωδικός"}, {"special_code", "Ειδ. κωδικός"}, {"resident", "Ένοικος"}, {"extra_json", "Επιπλέον στοιχεία"},
        {"suggested_price", "Τιμή"}, {"fixed_price", "Τελική τιμή"}, {"unit_price", "Τιμή μονάδας"}, {"line_price", "Τιμή γραμμής"}, {"list_price", "Αρχική τιμή"}, {"discount", "Έκπτωση"}, {"cost", "Κόστος"},
        {"active", "Ενεργό"}, {"settled", "Με εκκαθάριση"}, {"items_set", "Δικά του προϊόντα"}, {"copy_no", "Φορά"}, {"mode", "Τρόπος"}, {"pay_now", "Πληρώνεται αμέσως"}, {"pct", "Ποσοστό"}, {"vat", "ΦΠΑ"}, {"vat_rate", "ΦΠΑ %"},
        {"created_at", "Καταχωρήθηκε"}, {"retired_at", "Αποσύρθηκε"}, {"removed_at", "Αφαιρέθηκε"}, {"removed_reason", "Αιτία αφαίρεσης"}, {"deleted_at", "Διαγράφηκε"}, {"restored_at", "Επαναφέρθηκε"}, {"closed_at", "Έκλεισε"},
        {"title", "Τίτλος"}, {"content", "Κείμενο"}, {"remind_on", "Υπενθύμιση"}, {"description", "Περιγραφή"}, {"payee", "Σε ποιον"}, {"reference", "Αναφορά"}, {"reason", "Αιτία"},
        {"start_date", "Αρχή"}, {"end_date", "Τέλος"}, {"from_date", "Από"}, {"to_date", "Έως"}, {"valid_from", "Ισχύει από"}, {"valid_to", "Ισχύει έως"}, {"started_at", "Αρχή"}, {"ended_at", "Τέλος"}, {"cancelled_on", "Ακυρώθηκε"},
        {"installments", "Δόσεις"}, {"every", "Συχνότητα"}, {"source_type", "Από"}, {"source_id", "Πακέτο / υπηρεσία"}, {"to_be_distributed", "Να μοιραστεί"}, {"included", "Μετέχει"}, {"exclude_reason", "Γιατί όχι"},
        {"covered", "Από το αποθεματικό"}, {"whole", "Σε όλη την πολυκατοικία"}, {"is_fee", "Αμοιβή μας"}, {"from_fund", "Από το αποθεματικό"}, {"share", "Μερίδιο"}, {"paid", "Πληρώθηκε"}, {"min_amount", "Ελάχιστο"},
        {"sort", "Σειρά"}, {"uses", "Φορές"}, {"last_used", "Τελευταία φορά"}, {"exit_owed", "Οφειλή στην αποχώρηση"}, {"legacy_user_id", "Παλιά καρτέλα"},
        {"series", "Σειρά"}, {"number", "Αριθμός"}, {"rf_code", "Κωδ. RF"}, {"paper_ref", "Αρ. χάρτινης"}, {"bank_ref", "Τραπ. αναφορά"}, {"void_reason", "Αιτία ακύρωσης"}, {"voided_at", "Ακυρώθηκε στις"}, {"receipt_mode", "Αποδείξεις"},
        {"cancel_reason", "Αιτία ακύρωσης"}, {"target_type", "Για"}, {"target_id", "Για (κωδ.)"}, {"value", "Τιμή"}, {"doc_type", "Παραστατικό"}, {"legacy_line", "Παλιά γραμμή"}, {"params_json", "Ρυθμίσεις"},
        {"entity", "Είδος"}, {"entity_id", "Κωδ. εγγραφής"}, {"record_id", "Κωδ. εγγραφής"}, {"hidden", "Κρυμμένο"}, {"snapshot_json", "Όπως ήταν"}, {"file_name", "Αρχείο"}, {"stored_path", "Θέση"}, {"size_bytes", "Μέγεθος"}, {"sha256", "Αποτύπωμα"},
        {"settle_date", "Ημ/νία"}, {"cutoff_date", "Έως"}, {"cutoff_rule", "Κανόνας"}, {"partner_pct", "Ποσοστό συνεργάτη"}, {"gross", "Μεικτό"}, {"net", "Καθαρό"}, {"stage", "Στάδιο"}, {"ded_before_vat", "Κρατήσεις πριν τον ΦΠΑ"},
        {"ded_before_split", "Κρατήσεις πριν το μοίρασμα"}, {"ded_after_split", "Κρατήσεις μετά το μοίρασμα"}, {"costs_partner", "Έξοδα συνεργάτη"}, {"part", "Μέρος της χρέωσης"}, {"job_id", "Δουλειά"}, {"partner_share", "Μερίδιο συνεργάτη"}, {"partner_vat", "ΦΠΑ συνεργάτη"}, {"payable", "Πληρωτέο"}, {"our_profit", "Κέρδος μας"},
        {"cleared_at", "Αφαιρέθηκε"}, {"cost_partner_id", "Συνεργάτης κόστους"} };
    auto it = m.find(k); return it == m.end() ? k : it->second;
}
// a code's word in that column ("" = it has none: shown as it is)
inline std::string DbValueWord(const std::string& table, const std::string& col, const std::string& v) {
    if (col == "direction") return v == "in" ? (table == "fund_moves" ? "μπήκε" : "είσπραξη") : v == "out" ? (table == "fund_moves" ? "βγήκε" : "δικό μας κόστος") : "";
    if (table == "store_moves" && col == "kind") return v == "in" ? "αγορά" : v == "use" ? "χρήση" : v == "adjust" ? "διόρθωση" : "";
    static const std::map<std::string, std::map<std::string, const char*>> m = {
        { "status", { {"paid", "πληρωμένη"}, {"pending", "οφείλεται"}, {"future", "μελλοντική"}, {"open", "ανοιχτή"}, {"resolved", "κλειστή"}, {"closed", "κλειστή"}, {"issued", "εκδόθηκε"}, {"void", "ακυρωμένη"}, {"active", "ενεργή"}, {"cancelled", "ακυρωμένη"} } },
        { "kind", { {"person", "άτομο"}, {"business", "επιχείρηση"}, {"building", "κτίριο"}, {"monthly", "μηνιαία έξοδα"}, {"opening", "αρχικό υπόλοιπο"}, {"correction", "διόρθωση"}, {"expense", "έξοδο"}, {"contribution", "εισφορά"},
                    {"fee", "αμοιβή διαχείρισης"}, {"recharge", "έξοδο σε ενοίκους"}, {"equal", "ίσα μερίδια"}, {"percent", "ποσοστό"}, {"amount", "ποσό"} } },
        { "method", { {"cash", "Μετρητά"}, {"collector", "Εισπράκτορας"}, {"bank", "Κατάθεση σε τράπεζα"}, {"ebanking", "e-banking"}, {"card", "Κάρτα"}, {"iris", "IRIS"}, {"other", "Άλλο"}, {"unspecified", "—"} } },
        { "source_type", { {"package", "πακέτο"}, {"service", "υπηρεσία"} } }, { "target_type", { {"package", "πακέτο"}, {"service", "υπηρεσία"} } },
        { "entity", { {"client", "πελάτης"}, {"user", "πελάτης"}, {"charge", "χρέωση"}, {"payment", "πληρωμή"}, {"receipt", "απόδειξη"}, {"service", "υπηρεσία"}, {"building", "πολυκατοικία"}, {"apartment", "διαμέρισμα"}, {"partner", "συνεργάτης"}, {"note", "σημείωση"} } },
        { "mode", { {"cost", "σταθερό κόστος"}, {"settle", "με εκκαθάριση"} } } };
    auto c = m.find(col); if (c == m.end()) return ""; auto w = c->second.find(v); return w == c->second.end() ? "" : w->second;
}
