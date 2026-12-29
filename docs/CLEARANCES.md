# Clearances with partners (Εκκαθαρίσεις): how they work now

Written 29.12.2026, after the fixes of the same day (database version 75). Checked by tests; not yet tried by hand with real data.

## The idea

A charge (or a contract) only **names** a partner. We owe them nothing from the charge itself. What they get comes later, from a clearance.

## The steps

1. **Charge.** The client is charged 100 € and the charge names a partner.
2. **It becomes a job waiting for clearance**, with the partner's % and ΦΠΑ suggested by the service. If the service has none: 0% and ΦΠΑ 24%. A service marked «Εκκαθαρισμένη υπηρεσία» is left out.
   - **Contract**: one job for each service and partner, not ready until the contract is over.
   - **Products from the store**: only suggested. Nothing is deducted by itself.
3. **The client pays in full.** Only then can the job be ticked.
4. **Partner card → «Εκκαθάριση δουλειών».** Change the %, the ΦΠΑ or the deductions of each job, tick the jobs, choose the date, «Εφαρμογή εκκαθάρισης».
5. **What we owe is written**: one cost line for each job.
6. **We pay it**: page of charges and payments → «Πληρωμές» → «Συνεργάτες (κόστη μας)» → «Πληρωμή», all or part.
7. **«Αναίρεση»** if it was wrong: what we owed leaves the books and the jobs wait again with the same terms. Not after paying the partner (even in part), not after closing.
8. **«Κλείσιμο οριστικά»** when everything is done.

## The numbers (100 €, ΦΠΑ 24%, partner 60%)

| | |
|---|---|
| The client paid | 100.00 |
| Net (100 / 1.24) | 80.65 |
| ΦΠΑ inside | 19.35 |
| Partner's share (60% of 80.65) | 48.39 |
| Partner's ΦΠΑ | 11.61 |
| **To the partner** | **60.00** |
| **To the state** (19.35 − 11.61) | **7.74** |
| **Ours**, before income tax | **32.26** |

60.00 + 7.74 + 32.26 = 100.00.

A deduction (materials, a worker) says where it is taken from:

| Where | Who carries it | 10 € in the example |
|---|---|---|
| before the split | both | partner's share 42.39, ours 28.26 |
| after the split | only us | partner's share 48.39, ours 22.26 |
| before ΦΠΑ | both, and it lowers the ΦΠΑ too | ask the accountant first |

The maths is one function, `ComputeSettle` in `src/Settle.h`, used by the screen and the database.

## Contracts

There is one rule for «ready»: the client paid and owes nothing. A service charged alone is ready when it is paid. The services of a contract wait and become ready **all together, when the contract is over**:

- all of it is paid, or
- it was cancelled and nothing is owed (something must have been paid).

Until then they are hidden, like every job that is not ready. «Και όσες δεν είναι έτοιμες» shows them as «Περιμένει τη σύμβαση». Each partner has one job for each service they did. Example: cleaning 3 times for 100 € (Α, Β, Α) and pest control 2 times for 200 € (Β, nobody):

| Job | Amount |
|---|---|
| Α, cleaning | 66.67 € |
| Β, cleaning | 33.33 € |
| Β, pest control | 100.00 € |
| ours (no partner) | 100.00 € |

- Each job has the % and the ΦΠΑ of its own service.
- Cancelled: the same shares, over what was really collected.
- The partner of a job is changed in the contract, not in the clearance.
- **Distributed later**: a contract with one price can be paid in full and given to services and partners afterwards. Its jobs are then ready at once.
- Distributed again before the clearance: the jobs follow. What was typed on a job that stays (%, deductions) stays.
- Once a job of it is cleared, all the charges of the contract are locked. To distribute it again, undo the clearance first.
- A contract that paid its partner the old way (with a cost line) is left out.

## Products from the store

- The app finds what the job took and shows a yellow triangle with «!» on «Κρατήσεις».
- In «Κρατήσεις» or «Όροι», the list «Προϊόντα που χρησιμοποιήθηκαν» has them ready (for example «Υγρό x 3»).
- Pick one and it becomes a deduction. The **amount is typed by hand**: products have no price here.
- The triangle goes when every product has a deduction. It is a reminder: the job can be cleared without it (the confirmation says how many).
- In a contract each partner sees the pieces of the times they did.

## What is locked

- A job is cleared once: one charge with one partner, or one service of a contract with one partner.
- After that its amount, client, service, %, ΦΠΑ and deductions do not change, and the charge is not deleted.
- The clearance and its lines never change. They leave only with «Αναίρεση».
- A job whose deductions are more than its amount is refused.
- «Κλείσιμο οριστικά» also freezes the clearance's own date and notes.

## What was fixed on 29.12.2026

| Problem | Now |
|---|---|
| the history of a clearance was empty | each job with its numbers and deductions |
| 420 € in one place, 290 € in the partner list | one number: what we owe. The list was counting what the *clients* owed |
| the message pointed to a hidden screen | points to «Πληρωμές» → «Συνεργάτες (κόστη μας)» |
| contracts with several partners never came | a job for each service and partner, when the contract is over. Contracts made directly with a partner did not come either; they do now |
| no way to undo | «Αναίρεση» |
| the products a job took were not shown | offered in a list, with a «!» |

Fixed on the way: a charge waiting for clearance could not be deleted, nor its contract cancelled. After going back in time, the history check could complain about later payments for no reason.

## Choices made, easy to change

- A picked product starts at **before the split**; it can be moved.
- Undo is allowed **until the first payment** to the partner.

## Still open

- The partner card's «Κινήσεις» and «Στατιστικά» count charges that name one partner. Contracts shared by several are only in «Εκκαθάριση δουλειών».
- A service with no suggested % starts at 0%: check it before clearing.

## Where it is in the code

| File | What |
|---|---|
| `src/Settle.h` | the maths |
| `src/SqliteConn.cpp` | `prepareSettleTerms`, `settleRows`, `applySettlement`, `undoSettlement`, `closeSettlement`, `settleTotals` |
| `src/ui/screens/Partners.cpp` | `DrawPartnerSettle`, `DrawSettlementHistory` |
| `src/ui/screens/Home.cpp` | «Εκκαθαρίσεις με συνεργάτες» |
| `tests/settle_test.cpp` | the test |

Tables: `service_split` (suggested %), `settle_terms`, `settle_costs` (per job), `settlements`, `settlement_lines` (what was cleared).
