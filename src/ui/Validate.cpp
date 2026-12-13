// What a typed value must look like. See Validate.h.
#include "Validate.h"
#include "../Money.h"
#include <cctype>

std::string VTrim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
std::string VDigits(const std::string& s) { std::string d; for (char c : s) if (c >= '0' && c <= '9') d += c; return d; }
static size_t Letters(const std::string& s) { size_t n = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++; return n; }

// Phone, email, IBAN, ΑΦΜ, Τ.Κ.: written freely (any format, any country); only kept to a sensible length.
static std::string FreeText(const std::string& s0, size_t maxLen, const char* what) {
    const std::string s = VTrim(s0); if (s.empty()) return "";
    size_t n = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
    return n > maxLen ? std::string(what) + ": ως " + std::to_string(maxLen) + " χαρακτήρες." : std::string();
}
std::string CheckAfm(const std::string& s) { return FreeText(s, 40, "ΑΦΜ"); }
std::string CheckTk(const std::string& s) { return FreeText(s, 20, "Τ.Κ."); }
std::string CheckPhone(const std::string& s) { return FreeText(s, 60, "Τηλέφωνο"); }
std::string CheckEmail(const std::string& s) { return FreeText(s, 160, "Email"); }
std::string CheckIban(const std::string& s) { return FreeText(s, 60, "IBAN"); }
std::string CheckMoneyNonNeg(const std::string& s0) {
    const std::string s = VTrim(s0); if (s.empty()) return "";
    double v; if (!ParseMoney(s, v)) return "Γράψτε ποσό, π.χ. 25 ή 12,50.";
    if (v < 0) return "Το ποσό δεν μπορεί να είναι αρνητικό.";
    return "";
}
std::string CheckLength(const std::string& s, size_t maxChars) {
    return Letters(s) > maxChars ? "Πολύ μεγάλο (ως " + std::to_string(maxChars) + " χαρακτήρες)." : "";
}
