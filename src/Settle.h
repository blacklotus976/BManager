#pragma once
#include "Money.h"
#include <cmath>

// Εκκαθάριση: the numbers of one job done by a partner whose cost was not paid when it was charged («χωρίς κόστος τώρα»).
// One function, used by the screen (preview) and by SqliteConn (what is stored), so the two can never disagree.
//
// Deductions (κρατήσεις: products, our workers, fees...) apply at one of three places:
//   before_vat    off the amount charged, before the ΦΠΑ step
//   before_split  off the net amount, before it is split with the partner
//   after_split   off our part, after the split
//
//   gross            what the client was charged (ΦΠΑ included)
//   taxed            gross - deductions before ΦΠΑ
//   net              taxed / (1 + ΦΠΑ)                    the ΦΠΑ (taxed - net)
//   base             net - deductions before the split
//   partner share    base x partner %
//   partner ΦΠΑ      partner share x ΦΠΑ                  on his Τιμολόγιο; we deduct it from the ΦΠΑ we owe
//   payable          partner share + partner ΦΠΑ          what we pay him
//   our profit       base - partner share - deductions after the split    (before income tax, which is yearly)
//
// Example: 100 €, ΦΠΑ 24%, partner 60%, no deductions: net 80.65, ΦΠΑ 19.35, partner 48.39 + ΦΠΑ 11.61 = 60.00, ours 32.26;
// ΦΠΑ to the state 19.35 - 11.61 = 7.74.
struct SettleNumbers {
    long long gross = 0, taxed = 0, net = 0, vat = 0, base = 0, partnerShare = 0, partnerVat = 0, payable = 0, ourProfit = 0, vatToState = 0;   // cents
};

inline SettleNumbers ComputeSettle(double gross, double partnerPct, double vatRate, double beforeVat, double beforeSplit, double afterSplit,
                                   bool partnerChargesVat = true) {
    SettleNumbers s;
    s.gross = ToCents(gross);
    s.taxed = s.gross - ToCents(beforeVat);
    s.net = std::llround((double)s.taxed * 100.0 / (100.0 + vatRate));
    s.vat = s.taxed - s.net;
    s.base = s.net - ToCents(beforeSplit);
    s.partnerShare = std::llround((double)s.base * partnerPct / 100.0);
    s.partnerVat = partnerChargesVat ? std::llround((double)s.partnerShare * vatRate / 100.0) : 0;
    s.payable = s.partnerShare + s.partnerVat;
    s.ourProfit = s.base - s.partnerShare - ToCents(afterSplit);
    s.vatToState = s.vat - s.partnerVat;
    return s;
}
