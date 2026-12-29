// Αξιολόγηση: every score in one place (the database counts, the screens only show). All are 0-100, more is better, -1 = nothing
// to rate yet.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace score {
constexpr double kGraceDays = 30, kZeroDays = 120;
// how late: up to 30 days 100, then falling to 0 at 120 days
inline double Days(double days) { return 100.0 - 100.0 * std::clamp((days - kGraceDays) / (kZeroDays - kGraceDays), 0.0, 1.0); }
// what part is NOT missing: owes nothing 100, owes all of it 0
inline double Clear(double missing, double whole) { return missing <= 0.005 ? 100.0 : whole <= 0.005 ? 0.0 : 100.0 * (1.0 - std::min(1.0, missing / whole)); }
inline double Median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end()); const size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}
// an amount or a count against the usual one: the usual 50, twice that 67, four times 80, nothing 0 (one huge value moves nobody else)
inline double Against(double v, double usual) { return v <= 0.005 || usual <= 0.005 ? 0.0 : 100.0 * v / (v + usual); }
// two scores as one: high only when both are
inline double Both(double a, double b) { return std::sqrt(std::max(0.0, a) * std::max(0.0, b)); }
}
