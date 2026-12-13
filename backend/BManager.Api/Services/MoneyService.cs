using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Data.Entities;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Services;

// Charges (what is owed: a "Payment" line in the app), money that moved (payments), and allocations (which money pays
// which charge). Port of SqliteConn's "PAYMENTS" and "BILLS (charges) AND MONEY" sections, statement for statement:
// the database's triggers keep amount_paid / balance / status, refuse changes to receipted money, and the receipts
// that become due are issued before the operation commits (Tx -> ReceiptsService).
//
// Writes go through EF entities. The reads use one fixed SQL text (kPaymentCols / kMoneyCols of the C++ app) through
// EF's raw query with parameters, so every value comes back formatted exactly as SQLite formats it; nothing a caller
// sends is ever part of the SQL text.
public sealed class MoneyService(BManagerDb db, Tx tx, Clock clock, ResidentsService residents, ReceiptsService receipts)
{
    public string Error { get; private set; } = "";

    // ---------------- reads ----------------
    private sealed class PRow
    {
        public int Id { get; set; }
        public int ServiceId { get; set; }
        public int? UserId { get; set; }
        public int? ApartmentId { get; set; }
        public string ChargeDate { get; set; } = "";
        public double AmountDue { get; set; }
        public double AmountPaid { get; set; }
        public double Balance { get; set; }
        public string? Status { get; set; }
        public string? Direction { get; set; }
        public string? Notes { get; set; }
        public string ResolutionDate { get; set; } = "";
        public string? ResolvedAt { get; set; }
        public string? CreatedAt { get; set; }
        public int ReceiptId { get; set; }
        public int BatchId { get; set; }
        public int JointOpId { get; set; }
        public int? OfferId { get; set; }
        public string? OfferName { get; set; }
        public double? OfferList { get; set; }
        public double? OfferDiscount { get; set; }
        public int ContractId { get; set; }
    }

    private const string PaymentSelect =
        "SELECT p.id AS \"Id\", p.service_id AS \"ServiceId\", p.user_id AS \"UserId\", p.apartment_id AS \"ApartmentId\", p.charge_date AS \"ChargeDate\", " +
        "p.amount_due AS \"AmountDue\", p.amount_paid AS \"AmountPaid\", p.balance AS \"Balance\", p.status AS \"Status\", p.direction AS \"Direction\", " +
        "p.notes AS \"Notes\", COALESCE(p.resolution_date,'') AS \"ResolutionDate\", p.resolved_at AS \"ResolvedAt\", p.created_at AS \"CreatedAt\", " +
        // the receipt covering the money paid on this charge (an issued one first), -1 = none
        "COALESCE((SELECT rl.receipt_id FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id " +
        "          WHERE rl.charge_id = p.id ORDER BY (r.status = 'issued') DESC, rl.receipt_id DESC LIMIT 1), -1) AS \"ReceiptId\", " +
        "COALESCE(p.batch_id,-1) AS \"BatchId\", " +
        "COALESCE((SELECT o.id FROM joint_ops o WHERE o.batch_id = p.batch_id), -1) AS \"JointOpId\", " +
        "(SELECT u.offer_id FROM offer_uses u JOIN offers o ON o.id = u.offer_id WHERE u.charge_id = p.id LIMIT 1) AS \"OfferId\", " +
        "(SELECT o.name FROM offer_uses u JOIN offers o ON o.id = u.offer_id WHERE u.charge_id = p.id LIMIT 1) AS \"OfferName\", " +
        "(SELECT u.list_price FROM offer_uses u JOIN offers o ON o.id = u.offer_id WHERE u.charge_id = p.id LIMIT 1) AS \"OfferList\", " +
        "(SELECT u.discount FROM offer_uses u JOIN offers o ON o.id = u.offer_id WHERE u.charge_id = p.id LIMIT 1) AS \"OfferDiscount\", " +
        "COALESCE(p.contract_id, -1) AS \"ContractId\" FROM charges p ";

    // `tail` is fixed text from this file (WHERE / ORDER BY with {0}, {1}... placeholders); args are the values.
    private async Task<List<PaymentDto>> Payments(string tail, params object[] args)
    {
        var rows = await db.Database.SqlQueryRaw<PRow>(PaymentSelect + tail, args).ToListAsync();
        return rows.Select(ToDto).ToList();
    }

    private PaymentDto ToDto(PRow r)
    {
        var d = new PaymentDto
        {
            Id = r.Id, ServiceId = r.ServiceId, UserId = r.UserId ?? -1, ApartmentId = r.ApartmentId ?? -1,
            AmountDue = r.AmountDue, AmountPaid = r.AmountPaid, Balance = r.Balance, Status = r.Status ?? "",
            Direction = r.Direction is null || r.Direction == "comment" ? "in" : r.Direction, Notes = r.Notes ?? "",
            ResolutionDate = r.ResolutionDate, ResolvedAt = clock.LocalFromUtc(r.ResolvedAt), CreatedAt = clock.LocalFromUtc(r.CreatedAt),
            ReceiptId = r.ReceiptId, BatchId = r.BatchId, JointOpId = r.JointOpId, ContractId = r.ContractId,
        };
        var parts = r.ChargeDate.Split('-');                  // sscanf("%d-%d-%d")
        if (parts.Length > 0 && int.TryParse(parts[0], out var y)) d.Year = y;
        if (parts.Length > 1 && int.TryParse(parts[1], out var m)) d.Month = m;
        if (parts.Length > 2 && int.TryParse(parts[2], out var dd)) d.Day = dd;
        if (r.OfferId is not null && r.OfferName is not null && r.OfferList is not null && r.OfferDiscount is not null)
        { d.UsedOfferId = r.OfferId.Value; d.UsedOfferName = r.OfferName; d.UsedListPrice = r.OfferList.Value; d.UsedDiscount = r.OfferDiscount.Value; }
        return d;
    }

    public async Task<PaymentDto> GetPaymentById(int id) => (await Payments("WHERE p.id = {0}", id)).FirstOrDefault() ?? new PaymentDto();
    public Task<List<PaymentDto>> GetPaymentsForService(int serviceId) => Payments("WHERE p.service_id = {0} ORDER BY p.charge_date, p.id", serviceId);
    public Task<List<PaymentDto>> GetPaymentsForUser(int userId) => Payments("WHERE p.user_id = {0} ORDER BY p.charge_date, p.id", userId);
    public Task<List<PaymentDto>> GetPaymentsForApartment(int aptId) => Payments("WHERE p.apartment_id = {0} ORDER BY p.charge_date, p.id", aptId);
    public Task<List<PaymentDto>> GetRecentPayments(int limit) => Payments("WHERE p.status != 'future' ORDER BY p.charge_date DESC, p.id DESC LIMIT {0}", limit);
    public Task<List<PaymentDto>> GetAllPayments() => Payments("ORDER BY p.charge_date, p.id");
    public Task<List<PaymentDto>> GetFuturePayments() => Payments("WHERE p.status = 'future' ORDER BY p.charge_date, p.id");
    // open bills, plus the not-yet-due installments of payment plans (they can be paid early)
    public Task<List<PaymentDto>> GetOpenCharges(int userId) => Payments("WHERE p.user_id = {0} AND p.balance > 0.005 ORDER BY p.charge_date, p.id", userId);

    // Every field a substring of the stringified column (LOWER ... LIKE), empty = not filtered.
    public Task<List<PaymentDto>> AdvancedSearchPayments(PaymentSearchBody q)
    {
        var tail = "LEFT JOIN users u ON u.id = p.user_id LEFT JOIN services s ON s.id = p.service_id WHERE 1=1";
        var args = new List<object>();
        void Add(string colExpr, string value)
        {
            if (value == "") return;
            tail += $" AND LOWER({colExpr}) LIKE '%' || LOWER({{{args.Count}}}) || '%'";
            args.Add(value);
        }
        Add("CAST(p.id AS TEXT)", q.IdQuery);
        Add("CAST(CAST(strftime('%Y', p.charge_date) AS INTEGER) AS TEXT)", q.Year);
        Add("CAST(CAST(strftime('%m', p.charge_date) AS INTEGER) AS TEXT)", q.Month);
        Add("CAST(CAST(strftime('%d', p.charge_date) AS INTEGER) AS TEXT)", q.Day);
        Add("CAST(p.amount_due AS TEXT)", q.AmountDueQuery);
        Add("CAST(p.amount_paid AS TEXT)", q.AmountPaidQuery);
        Add("p.status", q.Status);
        Add("p.direction", q.Direction);
        Add("p.notes", q.Notes);
        Add("p.resolution_date", q.ResolutionDate);
        Add("u.full_name", q.UserName);
        Add("s.label", q.ServiceLabel);
        Add("CAST(p.service_id AS TEXT)", q.ServiceIdQuery);
        Add("CAST(p.user_id AS TEXT)", q.UserIdQuery);
        return Payments(tail + " ORDER BY p.charge_date DESC, p.id DESC LIMIT 2000", args.ToArray());
    }

    private sealed class MRow
    {
        public int Id { get; set; }
        public int UserId { get; set; }
        public string PayDate { get; set; } = "";
        public double Amount { get; set; }
        public string Direction { get; set; } = "";
        public string Method { get; set; } = "";
        public string Reference { get; set; } = "";
        public string Notes { get; set; } = "";
        public int ReceiptId { get; set; }
        public int BatchId { get; set; }
        public string? CreatedAt { get; set; }
        public double Allocated { get; set; }
    }

    private const string MoneySelect =
        "SELECT m.id AS \"Id\", COALESCE(m.user_id,-1) AS \"UserId\", m.pay_date AS \"PayDate\", m.amount AS \"Amount\", m.direction AS \"Direction\", " +
        "m.method AS \"Method\", COALESCE(m.reference,'') AS \"Reference\", COALESCE(m.notes,'') AS \"Notes\", " +
        "COALESCE(m.receipt_id, (SELECT rl.receipt_id FROM allocations ra JOIN receipt_lines rl ON rl.charge_id = ra.charge_id JOIN receipts rr ON rr.id = rl.receipt_id " +
        "  WHERE ra.payment_id = m.id ORDER BY (rr.status = 'issued') DESC, rl.receipt_id DESC LIMIT 1), -1) AS \"ReceiptId\", " +
        "COALESCE(m.batch_id,-1) AS \"BatchId\", m.created_at AS \"CreatedAt\", ";
    private const string AllocatedSum = "COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER)) FROM allocations a WHERE a.payment_id = m.id), 0) / 100.0 AS \"Allocated\" ";

    private async Task<List<MoneyDto>> Money(string sql, params object[] args) =>
        (await db.Database.SqlQueryRaw<MRow>(MoneySelect + sql, args).ToListAsync()).Select(r => new MoneyDto
        {
            Id = r.Id, UserId = r.UserId, PayDate = r.PayDate, Amount = RoundMoney(r.Amount), Direction = r.Direction, Method = r.Method,
            Reference = r.Reference, Notes = r.Notes, ReceiptId = r.ReceiptId, BatchId = r.BatchId, CreatedAt = clock.LocalFromUtc(r.CreatedAt),
            Allocated = RoundMoney(r.Allocated),
        }).ToList();

    public Task<List<MoneyDto>> GetMoneyForUser(int userId) =>
        Money(AllocatedSum + "FROM payments m WHERE m.user_id = {0} ORDER BY m.pay_date DESC, m.id DESC", userId);
    public Task<List<MoneyDto>> GetRecentMoney(int limit) =>
        Money(AllocatedSum + "FROM payments m ORDER BY m.pay_date DESC, m.created_at DESC, m.id DESC LIMIT {0}", limit);
    public Task<List<MoneyDto>> GetMoneyForCharge(int chargeId) =>
        Money("a.amount AS \"Allocated\" FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = {0} ORDER BY m.pay_date, m.id", chargeId);

    public async Task<List<AllocationDto>> GetAllocationsForMoney(int paymentId) =>
        (await db.Allocations.AsNoTracking().Where(a => a.PaymentId == paymentId).OrderBy(a => a.ChargeId).ToListAsync())
            .Select(a => new AllocationDto { PaymentId = a.PaymentId, ChargeId = a.ChargeId, Amount = RoundMoney(a.Amount) }).ToList();

    // money in not yet allocated to charges
    public async Task<double> GetClientCredit(int userId) =>
        (await db.Database.SqlQueryRaw<long>(
            "SELECT COALESCE(SUM(CAST(ROUND(m.amount*100) AS INTEGER) - " +
            "  COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER)) FROM allocations a WHERE a.payment_id = m.id), 0)), 0) AS \"Value\" " +
            "FROM payments m WHERE m.user_id = {0} AND m.direction = 'in'", userId).ToListAsync()).First() / 100.0;

    // ---------------- writes ----------------
    public async Task<bool> AddPayment(PaymentDto p) => await AddPaymentsWithReceipt([p], "", null) > 0;

    // The batch id, 0 for a single line, -1 on failure.
    public async Task<int> AddPaymentBatch(List<PaymentDto> lines, string label)
    {
        if (await AddPaymentsWithReceipt(lines, label, null) < 0) return -1;
        if (lines.Count < 2) return 0;
        return await db.PaymentBatches.MaxAsync(b => (int?)b.Id) ?? -1;
    }

    // Charges (one, or several as one batch) + the money paid now as ONE payment per client & direction, allocated per
    // charge. All or nothing. The first charge's id, or -1.
    private async Task<int> AddPaymentsWithReceipt(List<PaymentDto> lines, string batchLabel, ReceiptDto? receipt)
    {
        if (lines.Count == 0) { Error = "Δεν υπάρχουν πληρωμές για καταχώριση."; return -1; }
        var charges = new List<int>();
        Error = "";
        bool ok = await tx.Run("add_lines", async () =>
        {
            int batchId = -1;
            if (lines.Count > 1)
            {
                var b = new PaymentBatchRow { Label = batchLabel };
                db.PaymentBatches.Add(b); await Save();
                batchId = b.Id;
            }
            var paidNow = new SortedDictionary<(int user, string dir), List<(int cid, PaymentDto p)>>();
            foreach (var p in lines)
            {
                int cid = await InsertCharge(p, batchId);
                if (cid < 0) return false;
                charges.Add(cid);
                if (p.Status != "future" && Cents(p.AmountPaid) > 0)
                {
                    var key = (p.UserId, p.Direction == "" ? "in" : p.Direction);
                    if (!paidNow.TryGetValue(key, out var g)) paidNow[key] = g = [];
                    g.Add((cid, p));
                }
            }
            foreach (var (key, group) in paidNow)
            {
                long total = group.Sum(x => Cents(x.p.AmountPaid));
                var m = new MoneyDto { UserId = key.user, Direction = key.dir, Amount = total / 100.0, BatchId = batchId, PayDate = PayDate(group[0].p) };
                if (receipt is not null) { m.Method = receipt.Method; m.Reference = receipt.BankRef; }
                int mid = await InsertMoney(m);
                if (mid < 0) return false;
                foreach (var (cid, p) in group)
                    if (!await Allocate(mid, cid, Math.Min(RoundMoney(p.AmountPaid), RoundMoney(p.AmountDue)))) return false;
            }
            receipts.Template = receipt; receipts.IssuedNow.Clear();      // each line now paid in full gets its receipt on commit
            return true;
        });
        receipts.Template = null;
        if (!ok) { Error = "Δεν αποθηκεύτηκε τίποτα: " + (tx.Error != "" ? tx.Error : Error); return -1; }
        return charges[0];
    }

    public async Task<bool> EditPayment(int id, PaymentDto p)
    {
        Error = "";
        p.AmountDue = RoundMoney(p.AmountDue);
        var old = await GetPaymentById(id);
        if (old.ContractId > 0 && Cents(old.AmountDue) != Cents(p.AmountDue)) { Error = "Το ποσό δόσης σύμβασης δεν αλλάζει."; return false; }
        if (await IsMonthlyShare(id) && (Cents(old.AmountDue) != Cents(p.AmountDue) || old.UserId != p.UserId))
        { Error = "Το μερίδιο μηνιαίων εξόδων δεν αλλάζει: ακυρώστε όλη την καταχώριση."; return false; }
        if (old.UserId != p.UserId)
        {   // money that also paid other charges can't follow this one to someone else
            bool shared = await db.Allocations.AnyAsync(a => a.ChargeId == id && db.Allocations.Any(x => x.PaymentId == a.PaymentId && x.ChargeId != id));
            if (shared) { Error = "Η πληρωμή αυτής της χρέωσης εξοφλεί κι άλλες χρεώσεις: ο πελάτης δεν αλλάζει."; return false; }
        }
        int aptId = p.ApartmentId;
        if (aptId < 0)
        {
            bool moved = old.UserId != p.UserId || old.Year != p.Year || old.Month != p.Month || old.Day != p.Day;
            aptId = moved ? await residents.ApartmentAt(p.UserId, p.Year, p.Month, p.Day) : old.ApartmentId;
        }
        bool ok = await tx.Run("edit_line", async () =>
        {
            var row = await db.Charges.FirstOrDefaultAsync(c => c.Id == id);
            if (row is not null)
            {
                row.ChargeDate = PayDate(p); row.AmountDue = p.AmountDue; row.Status = p.Status; row.Notes = p.Notes;
                row.UserId = p.UserId > 0 ? p.UserId : null; row.Direction = p.Direction == "" ? "in" : p.Direction;
                row.ResolutionDate = p.ResolutionDate == "" ? null : p.ResolutionDate; row.ResolvedAt = clock.UtcFromLocal(p.ResolvedAt);
                row.ApartmentId = aptId > 0 ? aptId : null;
                db.MarkChanged(row, nameof(row.ChargeDate), nameof(row.AmountDue), nameof(row.Status), nameof(row.Notes), nameof(row.UserId),
                               nameof(row.Direction), nameof(row.ResolutionDate), nameof(row.ResolvedAt), nameof(row.ApartmentId));
                await Save();
            }
            // money paid only for this line follows the line's client / direction (as the old single-row model did)
            await db.Database.ExecuteSqlRawAsync(
                "UPDATE payments SET user_id = (SELECT user_id FROM charges WHERE id = {0}), " +
                "direction = (SELECT direction FROM charges WHERE id = {0}) " +
                "WHERE id IN (SELECT a.payment_id FROM allocations a WHERE a.charge_id = {0}) " +
                "AND (SELECT COUNT(*) FROM allocations x WHERE x.payment_id = payments.id) = 1 " +
                "AND (receipt_id IS NULL OR (SELECT status FROM receipts r WHERE r.id = payments.receipt_id) = 'void') " +
                "AND (user_id IS NOT (SELECT user_id FROM charges WHERE id = {0}) " +
                "  OR direction IS NOT (SELECT direction FROM charges WHERE id = {0}))", id);
            if (!await ReconcilePaid(id, p.Status == "future" ? 0.0 : p.AmountPaid)) return false;
            var now = await GetPaymentById(id);
            if (Cents(now.AmountPaid) > Cents(now.AmountDue))
            { Error = "Το ποσό της χρέωσης δεν μπορεί να είναι μικρότερο από όσα έχουν πληρωθεί (" + FormatMoney(now.AmountPaid) + " €)."; return false; }
            await ClosePlanIfPaid(old.BatchId);
            return true;
        });
        if (!ok && tx.Error != "") Error = tx.Error;
        return ok;
    }

    // We pay (part of) what we owe on a paid-out cost line.
    public async Task<bool> PayOutCharge(int chargeId, double amount, string payDate)
    {
        Error = "";
        var c = await GetPaymentById(chargeId);
        if (c.Id <= 0 || c.Direction != "out") { Error = "Η γραμμή δεν είναι κόστος που πληρώνουμε."; return false; }
        long a = Cents(amount), bal = Cents(c.Balance);
        if (a <= 0) { Error = "Το ποσό πρέπει να είναι μεγαλύτερο από 0."; return false; }
        if (a > bal) { Error = "Το ποσό ξεπερνά αυτό που οφείλουμε (" + FormatMoney(c.Balance) + " €)."; return false; }
        if (Utf8Length(payDate) != 10) { Error = "Μη έγκυρη ημερομηνία."; return false; }
        bool ok = await tx.Run("pay_out", async () =>
        {
            int mid = await InsertMoney(new MoneyDto { UserId = -1, Direction = "out", Amount = a / 100.0, BatchId = c.BatchId, PayDate = payDate });
            if (mid < 0 || !await Allocate(mid, chargeId, a / 100.0)) return false;
            if (a == bal) await db.Charges.Where(x => x.Id == chargeId).ExecuteUpdateAsync(u => u.SetProperty(x => x.Status, "paid"));
            return true;
        });
        if (!ok && tx.Error != "") Error = tx.Error;
        return ok;
    }

    public async Task<bool> RemovePayment(int id)
    {
        Error = "";
        var old = await GetPaymentById(id);
        if (old.ContractId > 0) { Error = "Η δόση σύμβασης δεν διαγράφεται."; return false; }
        if (await IsMonthlyShare(id)) { Error = "Το μερίδιο μηνιαίων εξόδων δεν διαγράφεται μόνο του: ακυρώστε όλη την καταχώριση."; return false; }
        // on an issued receipt (its own, or one over the money that paid it): void the receipt first (the triggers refuse it too)
        bool receipted = await db.ReceiptLines.AnyAsync(rl => rl.ChargeId == id && db.Receipts.Any(r => r.Id == rl.ReceiptId && r.Status == "issued")) ||
                         await (from a in db.Allocations join p in db.Money on a.PaymentId equals p.Id join r in db.Receipts on p.ReceiptId equals (int?)r.Id
                                where a.ChargeId == id && r.Status == "issued" select a.Id).AnyAsync();
        if (receipted) { Error = "Η χρέωση έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να τη διαγράψετε."; return false; }
        bool ok = await tx.Run("remove_line", async () =>
        {
            var snap = "{\"charge\":" + await Snapshots.RowsJson(db, "charges", "id = {0}", id) +
                       ",\"allocations\":" + await Snapshots.RowsJson(db, "allocations", "charge_id = {0}", id) +
                       ",\"payments\":" + await Snapshots.RowsJson(db, "payments", "id IN (SELECT a.payment_id FROM allocations a WHERE a.charge_id = {0} AND (SELECT COUNT(*) FROM allocations x WHERE x.payment_id = a.payment_id) = 1)", id) + "}";
            // the money that paid only this line goes with it; money on an issued receipt is refused by the triggers
            var gone = await db.Allocations.Where(a => a.ChargeId == id && db.Allocations.Count(x => x.PaymentId == a.PaymentId) == 1)
                                           .Select(a => a.PaymentId).ToListAsync();
            await db.Allocations.Where(a => a.ChargeId == id).ExecuteDeleteAsync();
            await db.Money.Where(m => gone.Contains(m.Id)).ExecuteDeleteAsync();
            await db.Charges.Where(c => c.Id == id).ExecuteDeleteAsync();
            // removing the last open installment can complete a plan -> its one receipt
            await ClosePlanIfPaid(old.BatchId);
            var label = await db.Services.Where(s => s.Id == old.ServiceId).Select(s => s.Label).FirstOrDefaultAsync() ?? "";
            await BuildingsService.ArchiveDeletion(db, "payment", id, "Χρέωση #" + id + " · " + label + " · " + PayDate(old) + " · " + FormatMoney(old.AmountDue) + " €", false, snap);
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    // Money and what it settles, all-or-nothing; the charges it completes get their receipts. The new money id or -1.
    public async Task<int> RecordPayment(MoneyDto money, List<AllocationDto> allocations, ReceiptDto? receipt)
    {
        Error = "";
        int mid = -1;
        bool ok = await tx.Run("record_money", async () =>
        {
            var m = money;
            if (receipt is not null) { m.Method = receipt.Method; if (m.Reference == "") m.Reference = receipt.BankRef; }
            if (m.BatchId <= 0 && allocations.Count > 0)
            {   // money that pays only one batch's bills belongs to that batch
                var batches = new HashSet<int>();
                foreach (var a in allocations) batches.Add((await GetPaymentById(a.ChargeId)).BatchId);
                if (batches.Count == 1 && batches.First() > 0) m.BatchId = batches.First();
            }
            mid = await InsertMoney(m);
            if (mid < 0) return false;
            foreach (var a in allocations)
                if (!await Allocate(mid, a.ChargeId, a.Amount)) return false;
            receipts.Template = receipt; receipts.IssuedNow.Clear();
            return true;
        });
        receipts.Template = null;
        if (!ok) { Error = "Δεν αποθηκεύτηκε τίποτα: " + (tx.Error != "" ? tx.Error : Error); return -1; }
        return mid;
    }

    // Receipts for the charges this money paid (only charges paid in full that have none get one).
    public async Task<int> IssueReceiptForMoney(ReceiptDto r, List<int> moneyIds)
    {
        var charges = new SortedSet<int>();
        foreach (var mid in moneyIds)
            foreach (var cid in await db.Allocations.Where(a => a.PaymentId == mid).Select(a => a.ChargeId).ToListAsync()) charges.Add(cid);
        int id = await receipts.IssueReceipt(r, charges.ToList());
        Error = id < 0 ? receipts.Error : "";
        return id;
    }

    // ---------------- the steps (inside an operation) ----------------
    internal async Task<int> InsertCharge(PaymentDto p, int batchId)
    {
        double due = RoundMoney(p.AmountDue);
        int aptId = p.ApartmentId >= 0 ? p.ApartmentId : await residents.ApartmentAt(p.UserId, p.Year, p.Month, p.Day);
        var row = new ChargeRow
        {
            ServiceId = p.ServiceId, UserId = p.UserId > 0 ? p.UserId : null, ApartmentId = aptId > 0 ? aptId : null, ChargeDate = PayDate(p),
            AmountDue = due, AmountPaid = 0, Balance = due, Status = p.Status == "" ? "paid" : p.Status, Direction = p.Direction == "" ? "in" : p.Direction,
            Notes = p.Notes, ResolutionDate = p.ResolutionDate == "" ? null : p.ResolutionDate, ResolvedAt = clock.UtcFromLocal(p.ResolvedAt),
            CreatedAt = clock.UtcFromLocal(p.CreatedAt) ?? clock.UtcNow, BatchId = batchId > 0 ? batchId : null,
        };
        db.Charges.Add(row); await Save();
        int cid = row.Id;
        if (p.PartnerId > 0 && p.Direction == "out") { db.PartnerCosts.Add(new PartnerCostRow { ChargeId = cid, PartnerId = p.PartnerId }); await Save(); }
        if (p.OfferId > 0)
        {   // the claimed offer: list price and discount, next to the charge
            double list = RoundMoney(p.ListPrice);
            long disc = Cents(list) - Cents(due);
            if (disc > 0) { db.OfferUses.Add(new OfferUseRow { OfferId = p.OfferId, ChargeId = cid, ListPrice = list, Discount = disc / 100.0 }); await Save(); }
        }
        return cid;
    }

    internal async Task<int> InsertMoney(MoneyDto m)
    {
        double amount = RoundMoney(m.Amount);
        if (Cents(amount) <= 0) { Error = "Το ποσό της πληρωμής πρέπει να είναι μεγαλύτερο από 0."; return -1; }
        var row = new MoneyRow
        {
            UserId = m.UserId > 0 ? m.UserId : null, PayDate = m.PayDate, Amount = amount, Direction = m.Direction == "" ? "in" : m.Direction,
            Method = m.Method == "" ? "unspecified" : m.Method, Reference = m.Reference == "" ? null : m.Reference, Notes = m.Notes == "" ? null : m.Notes,
            BatchId = m.BatchId > 0 ? m.BatchId : null, CreatedAt = clock.UtcFromLocal(m.CreatedAt) ?? clock.UtcNow,
        };
        db.Money.Add(row); await Save();
        return row.Id;
    }

    // INSERT ... ON CONFLICT(payment_id, charge_id) DO UPDATE SET amount = old + new (in cents)
    internal async Task<bool> Allocate(int paymentId, int chargeId, double amount)
    {
        amount = RoundMoney(amount);
        if (Cents(amount) <= 0) return true;
        var row = await db.Allocations.FirstOrDefaultAsync(a => a.PaymentId == paymentId && a.ChargeId == chargeId);
        if (row is null) db.Allocations.Add(new AllocationRow { PaymentId = paymentId, ChargeId = chargeId, Amount = amount });
        else { row.Amount = (Cents(row.Amount) + Cents(amount)) / 100.0; db.MarkChanged(row, nameof(row.Amount)); }
        await Save();
        return true;
    }

    private sealed class PaidRow { public int AllocId { get; set; } public int PayId { get; set; } public long Alloc { get; set; } public long Money { get; set; } public long NAlloc { get; set; } public string RStatus { get; set; } = ""; }

    // Moves the money paid on a charge to `desiredPaid`: more -> a new payment; less -> trims payments that pay only this
    // charge and have no issued receipt (newest first); anything else is refused.
    private async Task<bool> ReconcilePaid(int chargeId, double desiredPaid)
    {
        var c = await GetPaymentById(chargeId);
        long want = Cents(desiredPaid), have = Cents(c.AmountPaid), due = Cents(c.AmountDue);
        if (want == have) return true;
        if (want > have)
        {
            long addMoney = want - have, addAlloc = Math.Min(want, Math.Max(due, 0)) - have;
            int mid = await InsertMoney(new MoneyDto { UserId = c.UserId, Direction = c.Direction, BatchId = c.BatchId, PayDate = PayDate(c), Amount = addMoney / 100.0 });
            if (mid < 0) return false;
            return addAlloc <= 0 || await Allocate(mid, chargeId, addAlloc / 100.0);
        }
        long toRemove = have - want;
        var rows = await db.Database.SqlQueryRaw<PaidRow>(
            "SELECT a.id AS \"AllocId\", a.payment_id AS \"PayId\", CAST(ROUND(a.amount*100) AS INTEGER) AS \"Alloc\", CAST(ROUND(m.amount*100) AS INTEGER) AS \"Money\", " +
            "       (SELECT COUNT(*) FROM allocations x WHERE x.payment_id = a.payment_id) AS \"NAlloc\", " +
            "       COALESCE((SELECT status FROM receipts r WHERE r.id = m.receipt_id), '') AS \"RStatus\" " +
            "FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = {0} ORDER BY a.payment_id DESC", chargeId).ToListAsync();
        foreach (var r in rows)
        {
            if (toRemove <= 0) break;
            if (r.RStatus == "issued" || r.NAlloc != 1) continue;
            long cut = Math.Min(toRemove, r.Alloc), newAlloc = r.Alloc - cut, newMoney = r.Money - cut;
            if (newAlloc > 0) await db.Allocations.Where(a => a.Id == r.AllocId).ExecuteUpdateAsync(u => u.SetProperty(a => a.Amount, newAlloc / 100.0));
            else await db.Allocations.Where(a => a.Id == r.AllocId).ExecuteDeleteAsync();
            if (newMoney > 0) await db.Money.Where(m => m.Id == r.PayId).ExecuteUpdateAsync(u => u.SetProperty(m => m.Amount, newMoney / 100.0));
            else await db.Money.Where(m => m.Id == r.PayId).ExecuteDeleteAsync();
            toRemove -= cut;
        }
        if (toRemove > 0)
        {
            Error = "Η μείωση του πληρωμένου ποσού αφορά πληρωμή με απόδειξη ή πληρωμή που εξοφλεί κι άλλες χρεώσεις. " +
                    "Ακυρώστε την απόδειξη ή διορθώστε την πληρωμή από την καρτέλα του πελάτη.";
            return false;
        }
        return true;
    }

    // A plan whose last open installment was paid or removed: its paid ones are handed to the receipt check.
    private async Task ClosePlanIfPaid(int batchId)
    {
        if (batchId <= 0 || !await db.PaymentPlans.AnyAsync(p => p.BatchId == batchId)) return;
        await db.Database.ExecuteSqlRawAsync(
            "INSERT OR IGNORE INTO temp.receipt_due (charge_id) SELECT id FROM charges WHERE batch_id = {0} " +
            "AND direction = 'in' AND status != 'future' AND CAST(ROUND(balance*100) AS INTEGER) <= 0", batchId);
    }

    private async Task<bool> IsMonthlyShare(int chargeId) =>
        await (from c in db.Charges join o in db.JointOps on c.BatchId equals (int?)o.BatchId where c.Id == chargeId && o.Kind == "monthly" select c.Id).AnyAsync();

    // ---------------- money helpers (src/Money.h) ----------------
    private static long Cents(double eur) => (long)Math.Round(eur * 100.0, MidpointRounding.AwayFromZero);     // llround
    private static double RoundMoney(double eur) => Cents(eur) / 100.0;
    private static string FormatMoney(double eur)
    {
        long c = Cents(eur);
        return (c < 0 ? "-" : "") + (Math.Abs(c) / 100) + "." + (Math.Abs(c) % 100).ToString("D2");
    }
    private static string PayDate(PaymentDto p) => $"{p.Year:0000}-{p.Month:00}-{p.Day:00}";
    private static int Utf8Length(string s) => System.Text.Encoding.UTF8.GetByteCount(s);

    private async Task Save() { await db.SaveChangesAsync(); db.ChangeTracker.Clear(); }
}
