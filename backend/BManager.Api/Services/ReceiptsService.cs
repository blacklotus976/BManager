using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Data.Entities;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Services;

// Receipts that issue themselves. Port of SqliteConn::issueDueReceipts / issueChargeReceipt / issueReceipt.
//  * a client charge gets ONE receipt when it is paid in full, never for part payments;
//  * an installment plan gets one receipt for all its charges once the whole plan is paid;
//  * a resident's κοινόχρηστο share gets no receipt; payments to partners get none from us.
// Tx calls IssueDueReceipts before the outermost operation commits (the charges it paid in full are in temp.receipt_due).
public sealed class ReceiptsService(BManagerDb db, Clock clock, Tx tx)
{
    public string Error { get; private set; } = "";
    public ReceiptDto? Template { get; set; }          // how the money came in (receiptTemplate_), while an operation runs
    public List<int> IssuedNow { get; } = [];          // receipts issued by the running operation

    private static readonly string[] Methods = ["cash", "collector", "bank", "ebanking", "card", "iris", "other"];

    private sealed class DueInfo { public int Batch { get; set; } public int Paid { get; set; } public int Joint { get; set; } public int Receipted { get; set; } public int Plan { get; set; } }
    private sealed class PlanLine { public int Id { get; set; } public int Open { get; set; } }

    public async Task<bool> IssueDueReceipts()
    {
        var due = await db.Database.SqlQueryRaw<int>("SELECT charge_id AS \"Value\" FROM temp.receipt_due ORDER BY charge_id").ToListAsync();
        if (due.Count == 0) return true;
        await db.Database.ExecuteSqlRawAsync("DELETE FROM temp.receipt_due");
        var done = new HashSet<int>();
        foreach (var cid in due)
        {
            if (done.Contains(cid)) continue;
            var info = (await db.Database.SqlQueryRaw<DueInfo>(
                "SELECT COALESCE(c.batch_id,-1) AS \"Batch\", " +
                "  (c.direction = 'in' AND c.status != 'future' AND CAST(ROUND(c.balance*100) AS INTEGER) <= 0 AND CAST(ROUND(c.amount_due*100) AS INTEGER) > 0) AS \"Paid\", " +
                "  EXISTS (SELECT 1 FROM joint_ops o WHERE o.batch_id = c.batch_id) AS \"Joint\", " +
                "  EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = c.id AND r.status = 'issued') AS \"Receipted\", " +
                "  EXISTS (SELECT 1 FROM payment_plans pl WHERE pl.batch_id = c.batch_id) AS \"Plan\" " +
                "FROM charges c WHERE c.id = {0}", cid).ToListAsync()).FirstOrDefault();
            done.Add(cid);
            if (info is null || info.Paid == 0 || info.Joint != 0 || info.Receipted != 0) continue;
            var ids = new List<int> { cid };
            string notes = "";
            if (info.Plan != 0)
            {   // the whole plan, once its last installment is paid
                var lines = await db.Database.SqlQueryRaw<PlanLine>(
                    "SELECT c.id AS \"Id\", (c.status = 'future' OR CAST(ROUND(c.balance*100) AS INTEGER) > 0) AS \"Open\" FROM charges c WHERE c.batch_id = {0} AND c.direction = 'in' " +
                    "AND NOT EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = c.id AND r.status = 'issued') ORDER BY c.id", info.Batch).ToListAsync();
                ids.Clear();
                int open = 0;
                foreach (var l in lines) { done.Add(l.Id); if (l.Open != 0) open++; else ids.Add(l.Id); }
                if (open > 0 || ids.Count == 0) continue;
                var plan = await (from pl in db.PaymentPlans
                                  where pl.BatchId == info.Batch
                                  join b0 in db.PaymentBatches on pl.BatchId equals b0.Id into bj
                                  from b in bj.DefaultIfEmpty()
                                  select new { pl.Installments, Label = b.Label ?? "" }).FirstOrDefaultAsync();
                var label = plan?.Label ?? "";
                if (label.StartsWith("Δόσεις: ", StringComparison.Ordinal)) label = label["Δόσεις: ".Length..];
                notes = "Εξόφληση σε " + (plan?.Installments ?? 0) + " δόσεις — " + label;
            }
            if (await IssueChargeReceipt(ids, notes) < 0) return false;
        }
        return true;
    }

    private sealed class Totals { public long Total { get; set; } public int Users { get; set; } public int MinUser { get; set; } }
    private sealed class MethodRef { public string Method { get; set; } = ""; public string Reference { get; set; } = ""; }
    private sealed class LineSrc { public int Id { get; set; } public int ServiceId { get; set; } public string ChargeDate { get; set; } = ""; public string Label { get; set; } = ""; public long Cents { get; set; } }

    // One receipt for these fully paid charges, for exactly what they billed, dated today.
    private async Task<int> IssueChargeReceipt(List<int> chargeIds, string notes)
    {
        if (chargeIds.Count == 0) { Error = "Δεν υπάρχει εξοφλημένη χρέωση για απόδειξη."; return -1; }
        var list = "[" + string.Join(",", chargeIds) + "]";          // a JSON array parameter, read with json_each
        var t = (await db.Database.SqlQueryRaw<Totals>(
            "SELECT COALESCE(SUM(CAST(ROUND(amount_due*100) AS INTEGER)),0) AS \"Total\", COUNT(DISTINCT COALESCE(user_id,-1)) AS \"Users\", MIN(COALESCE(user_id,-1)) AS \"MinUser\" " +
            "FROM charges WHERE id IN (SELECT value FROM json_each({0}))", list).ToListAsync()).First();
        var paidWith = await db.Database.SqlQueryRaw<MethodRef>(
            "SELECT m.method AS \"Method\", COALESCE(m.reference,'') AS \"Reference\" FROM allocations a JOIN payments m ON m.id = a.payment_id " +
            "WHERE a.charge_id IN (SELECT value FROM json_each({0})) AND m.direction = 'in' ORDER BY m.pay_date DESC, m.id DESC", list).ToListAsync();
        string? method = null; string bankRef = "";
        foreach (var r0 in paidWith)
        {   // the payment that completed it (the latest) says how it was paid
            if (method is null && r0.Method != "" && r0.Method != "unspecified") method = r0.Method;
            if (bankRef == "") bankRef = r0.Reference;
        }
        if (t.Total <= 0) { Error = "Το σύνολο της απόδειξης πρέπει να είναι μεγαλύτερο από 0."; return -1; }

        var tpl = Template;
        var series = tpl is null || tpl.Series == "" ? "A" : tpl.Series;
        var m = tpl?.Method ?? "";
        if (tpl is null || m == "" || m == "unspecified") m = method ?? "cash";
        if (!Methods.Contains(m)) m = "other";
        var bank = tpl?.BankRef ?? ""; if (bank == "") bank = bankRef;
        var rnotes = notes != "" ? notes : tpl?.Notes ?? "";
        var paper = IssuedNow.Count == 0 ? tpl?.PaperRef ?? "" : "";        // a paper number belongs to one receipt only
        int number = await NextNumber(series);
        var row = new ReceiptRow
        {
            Series = series, Number = number, IssueDate = clock.Today, UserId = t.Users == 1 && t.MinUser > 0 ? t.MinUser : null,
            BuildingId = tpl is not null && tpl.BuildingId > 0 ? tpl.BuildingId : null, Total = t.Total / 100.0, Method = m,
            RfCode = Rf.Make(series + number.ToString("D7")), PaperRef = Opt(paper), BankRef = Opt(bank), Notes = Opt(rnotes),
        };
        try { db.Receipts.Add(row); await Save(); }
        catch (Exception ex) when (Tx.DbMessage(ex) is { } msg) { db.ChangeTracker.Clear(); Error = "Αποτυχία έκδοσης απόδειξης: " + msg; return -1; }
        try
        {
            var src = await db.Database.SqlQueryRaw<LineSrc>(
                "SELECT c.id AS \"Id\", c.service_id AS \"ServiceId\", c.charge_date AS \"ChargeDate\", COALESCE(c.notes,'') AS \"Label\", CAST(ROUND(c.amount_due*100) AS INTEGER) AS \"Cents\" " +
                "FROM charges c WHERE c.id IN (SELECT value FROM json_each({0})) ORDER BY c.id", list).ToListAsync();
            foreach (var l in src)
                db.ReceiptLines.Add(new ReceiptLineRow { ReceiptId = row.Id, ChargeId = l.Id, ServiceId = l.ServiceId, ChargeDate = l.ChargeDate, Label = l.Label, Amount = l.Cents / 100.0 });
            await Save();
        }
        catch (Exception ex) when (Tx.DbMessage(ex) is { } msg) { db.ChangeTracker.Clear(); Error = "Αποτυχία γραμμών απόδειξης: " + msg; return -1; }
        IssuedNow.Add(row.Id);
        return row.Id;
    }

    private async Task<int> NextNumber(string series) =>
        (await db.Receipts.Where(r => r.Series == series).MaxAsync(r => (int?)r.Number) ?? 0) + 1;

    private sealed class ChargeState { public string Status { get; set; } = ""; public string Direction { get; set; } = ""; }

    // Receipts for these charges: one per charge (one per plan), only for charges paid in full that have none.
    public async Task<int> IssueReceipt(ReceiptDto r, List<int> chargeIds)
    {
        foreach (var cid in chargeIds)
        {
            var c = (await db.Database.SqlQueryRaw<ChargeState>("SELECT status AS \"Status\", direction AS \"Direction\" FROM charges WHERE id = {0}", cid).ToListAsync()).FirstOrDefault();
            if (c is null) { Error = "Η πληρωμή #" + cid + " δεν υπάρχει."; return -1; }
            if (c.Status == "future") { Error = "Η πληρωμή #" + cid + " είναι μελλοντική - επιλύστε την πρώτα."; return -1; }
            if (c.Direction != "in") { Error = "Η πληρωμή #" + cid + " είναι πληρωμή προς τρίτους, όχι είσπραξη."; return -1; }
        }
        if (chargeIds.Count == 0) { Error = "Δεν υπάρχει χρέωση για απόδειξη."; return -1; }
        bool ok = await tx.Run("receipt", async () =>
        {
            foreach (var cid in chargeIds) await db.Database.ExecuteSqlRawAsync("INSERT OR IGNORE INTO temp.receipt_due (charge_id) VALUES ({0})", cid);
            Template = r; IssuedNow.Clear();
            bool issued = await IssueDueReceipts();
            Template = null;
            return issued;
        });
        if (!ok) { if (tx.Error != "") Error = tx.Error; return -1; }
        if (IssuedNow.Count == 0)
        {
            Error = "Απόδειξη εκδίδεται μόνο για χρέωση που έχει εξοφληθεί πλήρως και δεν έχει ήδη απόδειξη " +
                    "(τα κοινόχρηστα των ενοίκων δεν έχουν απόδειξη· οι δόσεις παίρνουν μία απόδειξη στο τέλος).";
            return -1;
        }
        return IssuedNow[0];
    }

    private static string? Opt(string s) => s == "" ? null : s;
    private async Task Save() { await db.SaveChangesAsync(); db.ChangeTracker.Clear(); }
}

// ISO 11649 creditor reference ("RF" code), as src/Rf.h makes it.
public static class Rf
{
    private static int Mod97(string s)
    {
        int m = 0;
        foreach (char c in s)
            m = char.IsAsciiDigit(c) ? (m * 10 + (c - '0')) % 97 : (m * 100 + (char.ToUpperInvariant(c) - 'A' + 10)) % 97;
        return m;
    }

    public static string Make(string reference)
    {
        var r = new string(reference.Where(char.IsAsciiLetterOrDigit).Select(char.ToUpperInvariant).ToArray());
        if (r == "" || r.Length > 21) return "";
        int check = 98 - Mod97(r + "RF00");
        return "RF" + check.ToString("D2") + r;
    }
}
