// What a typed value must look like, the same everywhere a value is entered (the lists' first row, the dialogs).
// Each check takes the text as typed and returns "" when it is right (an empty text is always right here: whether a
// field must be filled is the form's decision), else why not, in Greek, short enough for a tooltip.
#pragma once
#include <string>

std::string VTrim(const std::string& s);
std::string CheckAfm(const std::string& s);          // free text, only a length limit
std::string CheckTk(const std::string& s);          // free text, only a length limit
std::string CheckPhone(const std::string& s);          // free text, only a length limit
std::string CheckEmail(const std::string& s);          // free text, only a length limit
std::string CheckIban(const std::string& s);          // free text, only a length limit
std::string CheckMoneyNonNeg(const std::string& s);  // an amount, 0 or more
std::string CheckLength(const std::string& s, size_t maxChars);   // not longer than maxChars letters
// the digits of a text ("210 123-4567" -> "2101234567")
std::string VDigits(const std::string& s);
