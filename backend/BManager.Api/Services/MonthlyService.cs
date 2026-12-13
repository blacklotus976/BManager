using BManager.Api.Contracts;
using BManager.Api.Data;
using Microsoft.Data.Sqlite;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Services;

// Διαχείριση: the buildings we manage (their list) and their monthly expenses (Μηνιαία έξοδα). Port of SqliteConn's
// "ΜΗΝΙΑΙΑ ΕΞΟΔΑ" section and pageManagedBuildings / countManagedBuildings, statement for statement, so the audit log is
// the same. A month is one joint charge (joint_ops kind 'monthly'): its lines (monthly_bill_reasons, one of them our fee),
// one charge per resident's or apartment's share, and the monthly_bills row. One active month per building at a time.
//
// The SQL is the C++ app's own text with parameters (raw ADO through EF's connection), so values, order and the columns
// each INSERT / UPDATE names are exactly the C++ ones. Charges, money and allocations go through MoneyService's steps.
public sealed class MonthlyService(BManagerDb db, Tx tx, Clock clock, MoneyService money, ServicesService services)
{
    public string Error { get; private set; } = "";

    // ---------------- the buildings we manage ----------------
    private const string ManagedFrom =
        " FROM managed_buildings m JOIN buildings b ON b.id = m.building_id LEFT JOIN users u ON u.client_building_id = b.id WHERE m.active = 1 " +
        "AND (@p0 = '' OR instr(fold(b.address || ' ' || COALESCE(b.afm,'') || ' ' || COALESCE(u.phone,'') || ' ' || COALESCE(u.email,'') || ' ' || " +
        "                           COALESCE(u.special_code,'') || ' ' || COALESCE(u.id,'')), fold(@p0)) > 0) ";

    private sealed class ManagedSql
    {
        public int Bid { get; set; } public int Uid { get; set; } public string Address { get; set; } = ""; public string Afm { get; set; } = "";
        public string Phone { get; set; } = ""; public string Email { get; set; } = ""; public string Code { get; set; } = ""; public int Apts { get; set; }
        public long Fundc { get; set; } public long Owedc { get; set; } public long Openc { get; set; } public long Feec { get; set; }
    }

    public async Task<List<ManagedRowDto>> PageManagedBuildings(string text, List<SortKey> sort, int offset, int limit)
    {
        var sql =
            "SELECT b.id AS \"Bid\", COALESCE(u.id,-1) AS \"Uid\", b.address AS \"Address\", COALESCE(b.afm,'') AS \"Afm\", COALESCE(u.phone,'') AS \"Phone\", " +
            "COALESCE(u.email,'') AS \"Email\", COALESCE(u.special_code,'') AS \"Code\", " +
            "(SELECT COUNT(*) FROM apartments WHERE building_id = b.id) AS \"Apts\", " +
            "(SELECT COALESCE(SUM(CASE WHEN direction = 'in' THEN CAST(ROUND(amount*100) AS INTEGER) ELSE -CAST(ROUND(amount*100) AS INTEGER) END), 0) FROM fund_moves WHERE building_id = b.id) AS \"Fundc\", " +
            "(SELECT COALESCE(SUM(CAST(ROUND(c.balance*100) AS INTEGER)), 0) FROM charges c WHERE c.direction = 'in' AND c.balance > 0.005 " +
            "   AND c.batch_id IN (SELECT batch_id FROM joint_ops WHERE building_id = b.id AND kind <> 'fee')) AS \"Owedc\", " +
            "(SELECT COALESCE(SUM(CASE WHEN direction = 'in' THEN CAST(ROUND(amount*100) AS INTEGER) ELSE -CAST(ROUND(amount*100) AS INTEGER) END), 0) FROM fund_moves WHERE building_id = b.id AND kind = 'opening') AS \"Openc\", " +
            "COALESCE((SELECT CAST(ROUND(r.amount*100) AS INTEGER) FROM monthly_bill_reasons r JOIN monthly_bills mb ON mb.id = r.bill_id " +
            "          WHERE mb.building_id = b.id AND r.is_fee = 1 ORDER BY mb.ym DESC, mb.id DESC LIMIT 1), -100) AS \"Feec\"" + ManagedFrom +
            OrderBy(sort, ["u.id", "fold(b.address)", "b.afm", "u.phone", "u.email", "u.special_code", "\"Apts\"", "\"Fundc\"", "\"Owedc\""], "fold(b.address)") + " LIMIT @p1 OFFSET @p2";
        var rows = await Query<ManagedSql>(sql, text, limit, offset);
        return rows.Select(r => new ManagedRowDto
        {
            BuildingId = r.Bid, UserId = r.Uid, Address = r.Address, Afm = r.Afm, Phone = r.Phone, Email = r.Email, SpecialCode = r.Code,
            Apartments = r.Apts, Fund = r.Fundc / 100.0, Owed = r.Owedc / 100.0, InitialFund = r.Openc / 100.0, Fee = r.Feec / 100.0,
        }).ToList();
    }

    public async Task<int> CountManagedBuildings(string text) =>
        (int)(await Query<long>("SELECT COUNT(*) AS \"Value\"" + ManagedFrom, text)).FirstOrDefault();

    private static string OrderBy(List<SortKey> sort, string[] names, string fallback)
    {
        var o = "";
        foreach (var k in sort)
        {
            if (k.Col < 0 || k.Col >= names.Length) continue;
            o += (o == "" ? " ORDER BY " : ", ") + names[k.Col] + (k.Asc ? " ASC" : " DESC");
        }
        return o + (o == "" ? " ORDER BY " : ", ") + fallback;
    }

    // ---------------- the months ----------------
    public async Task<int> BuildingClientId(int buildingId) =>
        (int)((await Query<long?>("SELECT id AS \"Value\" FROM users WHERE client_building_id = @p0", buildingId)).FirstOrDefault() ?? -1);

    // The lines of a month: each with a reason, more than 0 (our fee may be 0), a partner of this building; one fee line at most.
    private async Task<long?> CheckBillReasons(int buildingId, List<BillReasonDto> reasons)
    {
        long total = 0; int fees = 0;
        foreach (var r in reasons)
        {
            if (r.Reason.Trim(' ', '\t') == "") return Refuse("Κάθε έξοδο χρειάζεται αιτία.");
            if (r.IsFee)
            {
                if (++fees > 1) return Refuse("Η αμοιβή μας μπαίνει μία φορά τον μήνα.");
                if (Cents(r.Amount) < 0) return Refuse("Η αμοιβή μας δεν μπορεί να είναι αρνητική.");
                if (r.PartnerId > 0) return Refuse("Η αμοιβή μας δεν έχει συνεργάτη.");
            }
            else if (Cents(r.Amount) <= 0) return Refuse("Κάθε έξοδο πρέπει να είναι μεγαλύτερο από 0.");
            if (r.PartnerId > 0)
            {
                var bp = (await Query<PartnerSql>("SELECT p.building_id AS \"Bid\", p.active AS \"Active\" FROM building_partners p WHERE p.id = @p0", r.PartnerId)).FirstOrDefault();
                if (bp is null || bp.Bid != buildingId || bp.Active == 0) return Refuse("Ο συνεργάτης «" + r.Partner + "» δεν είναι συνεργάτης αυτής της πολυκατοικίας.");
            }
            total += Cents(r.Amount);
        }
        if (total <= 0) return Refuse("Δεν γράφτηκε κανένα έξοδο.");
        return total;
    }
    private sealed class PartnerSql { public int Bid { get; set; } public int Active { get; set; } }
    private long? Refuse(string why) { Error = why; return null; }

    private async Task InsertBillReasons(int billId, List<BillReasonDto> reasons)
    {
        foreach (var r in reasons)
            await Exec("INSERT INTO monthly_bill_reasons (bill_id, reason, amount, partner_id, is_fee) VALUES (@p0,@p1,@p2,@p3,@p4)",
                       billId, r.Reason, RoundMoney(r.Amount), r.PartnerId > 0 ? r.PartnerId : null, r.IsFee ? 1 : 0);
    }

    public async Task<int> AddMonthlyBill(int buildingId, string ym, string note, List<BillReasonDto> reasons, List<JointShareDto> shares)
    {
        Error = "";
        if (!await db.Buildings.AnyAsync(b => b.Id == buildingId)) { Error = "Η πολυκατοικία δεν υπάρχει."; return -1; }
        if (!ValidYm(ym)) { Error = "Μη έγκυρος μήνας."; return -1; }
        var total = await CheckBillReasons(buildingId, reasons);
        if (total is null) return -1;
        if ((await Query<long>("SELECT COUNT(*) AS \"Value\" FROM monthly_bills WHERE building_id = @p0 AND status = 'open'", buildingId)).FirstOrDefault() > 0)
        { Error = "Η πολυκατοικία έχει ήδη ενεργά έξοδα μήνα. Πληρώστε (ή διορθώστε) τα ενεργά πριν καταχωρίσετε νέα."; return -1; }
        // charged on the month's last day, or today while the month is still running: the residents owe at once
        var date = (await Query<string?>("SELECT date(@p0 || '-01', '+1 month', '-1 day') AS \"Value\"", ym)).FirstOrDefault() ?? "";
        if (string.CompareOrdinal(date, clock.Today) > 0) date = clock.Today;
        int id = -1;
        bool ok = await tx.Run("mbill", async () =>
        {
            int svc = await MonthlyServiceId();
            if (svc <= 0) return false;
            bool whole = shares.Count == 0;
            var sh = new List<JointShareDto>(shares);
            if (whole)
            {   // the whole building as one: one share, the building's own client, no apartment
                int wu = await BuildingClientId(buildingId);
                if (wu <= 0) { Error = "Η πολυκατοικία δεν έχει δική της καρτέλα πελάτη."; return false; }
                sh.Add(new JointShareDto { UserId = wu, ApartmentId = 0, Amount = total.Value / 100.0 });
            }
            int opId = await ChargeJoint(buildingId, svc, "Έξοδα " + ym, total.Value, date, sh);
            if (opId <= 0) return false;
            await Exec("INSERT INTO monthly_bills (building_id, ym, op_id, total, note, whole) VALUES (@p0,@p1,@p2,@p3,@p4,@p5)",
                       buildingId, ym, opId, total.Value / 100.0, note, whole ? 1 : 0);
            id = (int)await LastId();
            await InsertBillReasons(id, reasons);
            return true;
        });
        if (!ok) { if (tx.Error != "") Error = tx.Error; return -1; }
        return id;
    }

    // the «Μηνιαία έξοδα» joint service (getJointCatalog(true), by label), made the first time it is needed
    private async Task<int> MonthlyServiceId()
    {
        var cat = await Query<CatSql>("SELECT s.id AS \"Sid\", s.label AS \"Label\" FROM joint_services j JOIN services s ON s.id = j.service_id ORDER BY s.label");
        int svc = -1;
        foreach (var j in cat) if (j.Label == "Μηνιαία έξοδα") svc = j.Sid;
        if (svc > 0) return svc;
        // addJointService: the service (price hint 0.01) and its joint_services row, all or nothing
        int sid = -1;
        bool ok = await tx.Run("joint_svc", async () =>
        {
            sid = await services.AddService(-1, new ServiceDto { Label = "Μηνιαία έξοδα", ExtraNotes = "Τα έξοδα του μήνα μιας πολυκατοικίας, ανά ένοικο.", SuggestedPrice = 0.01 });
            if (sid < 0) { Error = services.Error; return false; }
            await Exec("INSERT INTO joint_services (service_id, kind) VALUES (@p0, @p1)", sid, "equal");
            return true;
        });
        return ok ? sid : -1;
    }
    private sealed class CatSql { public int Sid { get; set; } public string Label { get; set; } = ""; }

    // SqliteConn::chargeJoint for a month: one line (the month's service), no cost of ours, no receipt.
    private async Task<int> ChargeJoint(int buildingId, int svc, string label, long total, string opDate, List<JointShareDto> shares)
    {
        long sharesSum = 0; int nIncluded = 0;
        var seen = new HashSet<(int, int)>();
        int wholeUser = buildingId > 0 ? await BuildingClientId(buildingId) : -1;
        bool IsWhole(JointShareDto s) => s.ApartmentId <= 0 && wholeUser > 0 && s.UserId == wholeUser;
        int Fail(string why) { Error = why; return -1; }
        foreach (var sh in shares)
        {
            if (sh.ApartmentId <= 0 && !IsWhole(sh)) return Fail("Κάθε μερίδιο χρειάζεται διαμέρισμα.");
            if (!seen.Add((sh.ApartmentId, sh.UserId))) return Fail("Το ίδιο διαμέρισμα/ένοικος εμφανίζεται δύο φορές.");
            if (sh.Included)
            {
                if (sh.UserId <= 0) return Fail("Μερίδιο χωρίς ένοικο δεν μπορεί να χρεωθεί.");
                if (Cents(sh.Amount) <= 0) return Fail("Κάθε μερίδιο που χρεώνεται πρέπει να είναι μεγαλύτερο από 0.");
                if (Cents(sh.Paid) < 0 || Cents(sh.Paid) > Cents(sh.Amount)) return Fail("Το ποσό που πληρώθηκε δεν μπορεί να ξεπερνά το μερίδιο.");
                sharesSum += Cents(sh.Amount); nIncluded++;
            }
            else if (sh.ExcludeReason.Trim(' ', '\t') == "") return Fail("Κάθε εξαίρεση χρειάζεται αιτιολογία.");
        }
        if (nIncluded == 0) return Fail("Δεν επιλέχθηκε κανένα διαμέρισμα για χρέωση.");
        if (sharesSum != total)
            return Fail("Τα μερίδια αθροίζουν " + FormatMoney(sharesSum / 100.0) + " € αντί για " + FormatMoney(total / 100.0) +
                        " €. Το κοινόχρηστο μοιράζεται, δεν πολλαπλασιάζεται.");
        int opId = -1;
        bool ok = await tx.Run("joint_charge", async () =>
        {
            await Exec("INSERT INTO payment_batches (label) VALUES (@p0)", "Κοινόχρηστο: " + label);
            int batchId = (int)await LastId();
            await Exec("INSERT INTO joint_ops (building_id, source_type, source_id, kind, label, total, op_date, params_json, note, batch_id) " +
                       "VALUES (@p0,@p1,@p2,@p3,@p4,@p5,@p6,@p7,@p8,@p9)",
                       buildingId > 0 ? buildingId : null, "service", svc, "monthly", label, total / 100.0, opDate, "{}", null, batchId);
            opId = (int)await LastId();
            int y = int.Parse(opDate[..4]), m = int.Parse(opDate.Substring(5, 2)), d = int.Parse(opDate.Substring(8, 2));
            foreach (var sh in shares)
            {
                if (!IsWhole(sh))
                    await Exec("INSERT INTO joint_shares (op_id, apartment_id, user_id, amount, included, exclude_reason) VALUES (@p0,@p1,@p2,@p3,@p4,@p5)",
                               opId, sh.ApartmentId, sh.UserId > 0 ? sh.UserId : null, sh.Included ? RoundMoney(sh.Amount) : 0.0, sh.Included ? 1 : 0,
                               sh.Included || sh.ExcludeReason == "" ? null : sh.ExcludeReason);
                if (!sh.Included) continue;
                long shareC = Cents(sh.Amount);
                var pct = (total > 0 ? 100.0 * shareC / total : 0.0).ToString("0.0", System.Globalization.CultureInfo.InvariantCulture);
                int cid = await money.InsertCharge(new PaymentDto
                {
                    ServiceId = svc, UserId = sh.UserId, ApartmentId = sh.ApartmentId, Year = y, Month = m, Day = d, AmountDue = shareC / 100.0,
                    AmountPaid = 0, Status = "pending", Direction = "in",
                    Notes = "Κοινόχρηστο: " + label + " · μερίδιο " + FormatMoney(sh.Amount) + " από " + FormatMoney(total / 100.0) + " (" + pct + "%)",
                }, batchId);
                if (cid < 0) return false;
                long paidC = Cents(sh.Paid);
                if (paidC > 0)
                {   // what this resident already paid: one payment
                    int mid = await money.InsertMoney(new MoneyDto { UserId = sh.UserId, Direction = "in", Amount = paidC / 100.0, BatchId = batchId, PayDate = opDate });
                    if (mid < 0) { Error = money.Error; return false; }
                    await money.Allocate(mid, cid, paidC / 100.0);
                    if (paidC == shareC) await Exec("UPDATE charges SET status = 'paid' WHERE id = @p0", cid);
                }
            }
            return true;
        });
        if (!ok) { Error = "Δεν αποθηκεύτηκε τίποτα: " + (tx.Error != "" ? tx.Error : Error); return -1; }
        return opId;
    }

    private sealed class BillSql
    {
        public int Id { get; set; } public int BuildingId { get; set; } public string Ym { get; set; } = ""; public int OpId { get; set; }
        public string Status { get; set; } = ""; public string ResolvedDate { get; set; } = ""; public string Note { get; set; } = "";
        public double Total { get; set; } public double Covered { get; set; } public long Collected { get; set; } public long Owed { get; set; }
        public string? CreatedAt { get; set; } public long Whole { get; set; }
    }

    // ym "" = every month; openOnly: not resolved, or resolved with residents still owing
    public async Task<List<MonthlyBillDto>> GetMonthlyBills(int buildingId, string ym, bool openOnly)
    {
        var sql =
            "SELECT * FROM (SELECT b.id AS \"Id\", b.building_id AS \"BuildingId\", b.ym AS \"Ym\", b.op_id AS \"OpId\", b.status AS \"Status\", COALESCE(b.resolved_date,'') AS \"ResolvedDate\", " +
            "  COALESCE(b.note,'') AS \"Note\", b.total AS \"Total\", b.covered AS \"Covered\", " +
            "  COALESCE((SELECT SUM(CASE c.direction WHEN 'in' THEN 1 ELSE -1 END * CAST(ROUND(c.amount_paid*100) AS INTEGER)) FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.id = b.op_id),0) AS \"Collected\", " +
            "  COALESCE((SELECT SUM(CAST(ROUND(c.balance*100) AS INTEGER)) FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.id = b.op_id AND c.direction = 'in'),0) AS \"Owed\", " +
            "  b.created_at AS \"CreatedAt\", COALESCE(b.whole,0) AS \"Whole\" " +
            "  FROM monthly_bills b WHERE b.building_id = @p0) t WHERE (@p1 = '' OR t.\"Ym\" = @p1)";
        if (openOnly) sql += " AND (t.\"Status\" = 'open' OR t.\"Owed\" > 0)";
        sql += " ORDER BY t.\"Id\" DESC";
        var rows = await Query<BillSql>(sql, buildingId, ym);
        return rows.Select(r => new MonthlyBillDto
        {
            Id = r.Id, BuildingId = r.BuildingId, Ym = r.Ym, OpId = r.OpId, Status = r.Status, ResolvedDate = r.ResolvedDate, Note = r.Note,
            Total = RoundMoney(r.Total), Covered = RoundMoney(r.Covered), Collected = r.Collected / 100.0, Owed = r.Owed / 100.0,
            CreatedAt = clock.LocalFromUtc(r.CreatedAt), Whole = r.Whole != 0,
        }).ToList();
    }

    private sealed class ReasonSql { public string Reason { get; set; } = ""; public double Amount { get; set; } public int PartnerId { get; set; } public string Partner { get; set; } = ""; public long IsFee { get; set; } }

    public async Task<List<BillReasonDto>> GetBillReasons(int billId) =>
        (await Query<ReasonSql>("SELECT r.reason AS \"Reason\", r.amount AS \"Amount\", COALESCE(r.partner_id,-1) AS \"PartnerId\", COALESCE(p.name,'') AS \"Partner\", r.is_fee AS \"IsFee\" " +
                                "FROM monthly_bill_reasons r LEFT JOIN building_partners p ON p.id = r.partner_id WHERE r.bill_id = @p0 ORDER BY r.id", billId))
        .Select(r => new BillReasonDto { Reason = r.Reason, Amount = RoundMoney(r.Amount), PartnerId = r.PartnerId, Partner = r.Partner, IsFee = r.IsFee != 0 }).ToList();

    private sealed class ShareSql
    {
        public int? UserId { get; set; } public int? AptId { get; set; } public string Name { get; set; } = ""; public string Apt { get; set; } = "";
        public int Cid { get; set; } public long Due { get; set; } public long Paid { get; set; } public long Bal { get; set; } public long IsOut { get; set; }
    }

    public async Task<List<BillShareDto>> GetBillShares(int billId)
    {
        var rows = await Query<ShareSql>(
            "SELECT c.user_id AS \"UserId\", c.apartment_id AS \"AptId\", COALESCE((SELECT r.full_name FROM residents r WHERE r.user_id = c.user_id ORDER BY r.start_date DESC LIMIT 1), u.full_name, '') AS \"Name\", " +
            "CASE WHEN a.id IS NULL AND u.client_building_id IS NOT NULL THEN 'Όλη η πολυκατοικία' ELSE COALESCE(a.label,'') END AS \"Apt\", c.id AS \"Cid\", " +
            "CAST(ROUND(c.amount_due*100) AS INTEGER) AS \"Due\", CAST(ROUND(c.amount_paid*100) AS INTEGER) AS \"Paid\", CAST(ROUND(c.balance*100) AS INTEGER) AS \"Bal\", " +
            "c.direction = 'out' AS \"IsOut\" " +
            "FROM monthly_bills b JOIN joint_ops o ON o.id = b.op_id JOIN charges c ON c.batch_id = o.batch_id " +
            "LEFT JOIN users u ON u.id = c.user_id LEFT JOIN apartments a ON a.id = c.apartment_id WHERE b.id = @p0 ORDER BY a.label, c.user_id, c.id", billId);
        var outList = new List<BillShareDto>();
        foreach (var r in rows)
        {
            int uid = r.UserId ?? 0, apt = r.AptId ?? 0;                      // sqlite3_column_int of NULL = 0
            if (outList.Count == 0 || outList[^1].UserId != uid || outList[^1].ApartmentId != apt)
                outList.Add(new BillShareDto { UserId = uid, ApartmentId = apt, Name = r.Name, Apartment = r.Apt });
            var s = outList[^1];
            if (r.IsOut != 0)
            {   // money given back after a correction: off what the share is and what it paid
                s.Amount = (Cents(s.Amount) - r.Due) / 100.0; s.Paid = (Cents(s.Paid) - r.Paid) / 100.0; continue;
            }
            s.Charges.Add(r.Cid);
            s.Amount = (Cents(s.Amount) + r.Due) / 100.0; s.Paid = (Cents(s.Paid) + r.Paid) / 100.0; s.Balance = (Cents(s.Balance) + r.Bal) / 100.0;
        }
        return outList;
    }

    private async Task<MonthlyBillDto?> FindBill(int billId)
    {
        var at = (await Query<BidSql>("SELECT building_id AS \"Bid\", ym AS \"Ym\" FROM monthly_bills WHERE id = @p0", billId)).FirstOrDefault();
        if (at is null) return null;
        return (await GetMonthlyBills(at.Bid, at.Ym, false)).LastOrDefault(x => x.Id == billId);
    }
    private sealed class BidSql { public int Bid { get; set; } public string Ym { get; set; } = ""; }

    // a logged mistake: only while nothing was collected and it is not paid; it leaves no debts
    public async Task<bool> CancelMonthlyBill(int billId)
    {
        Error = "";
        var b = await FindBill(billId);
        if (b is null) { Error = "Τα έξοδα δεν υπάρχουν."; return false; }
        if (b.Status != "open") { Error = "Το κόστος έχει ήδη πληρωθεί και δεν ακυρώνεται."; return false; }
        if (Cents(b.Collected) > 0) { Error = "Έχουν γίνει εισπράξεις για αυτό το κόστος και δεν ακυρώνεται."; return false; }
        bool ok = await tx.Run("mcancel", async () =>
        {
            var snap = "{\"bill\":" + await Snapshots.RowsJson(db, "monthly_bills", "id = {0}", billId) +
                       ",\"reasons\":" + await Snapshots.RowsJson(db, "monthly_bill_reasons", "bill_id = {0}", billId) +
                       ",\"shares\":" + await Snapshots.RowsJson(db, "joint_shares", "op_id = {0}", b.OpId) +
                       ",\"charges\":" + await Snapshots.RowsJson(db, "charges", "batch_id = (SELECT batch_id FROM joint_ops WHERE id = {0})", b.OpId) + "}";
            await Exec("DELETE FROM monthly_bill_reasons WHERE bill_id = @p0", billId);
            await Exec("DELETE FROM monthly_bills WHERE id = @p0", billId);
            await Exec("DELETE FROM charges WHERE batch_id = (SELECT batch_id FROM joint_ops WHERE id = @p0)", b.OpId);
            await Exec("DELETE FROM joint_shares WHERE op_id = @p0", b.OpId);
            await Exec("DELETE FROM joint_ops WHERE id = @p0", b.OpId);
            await BuildingsService.ArchiveDeletion(db, "charge", b.OpId, "Μηνιαία έξοδα " + b.Ym + " · " + FormatMoney(b.Total) + " €", false, snap);
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    public async Task<double> LastBillFee(int buildingId) =>
        (await Query<double?>("SELECT r.amount AS \"Value\" FROM monthly_bill_reasons r JOIN monthly_bills b ON b.id = r.bill_id " +
                              "WHERE b.building_id = @p0 AND r.is_fee = 1 ORDER BY b.ym DESC, b.id DESC LIMIT 1", buildingId)).FirstOrDefault() is double v ? RoundMoney(v) : -1;

    private sealed class OpSql { public int Batch { get; set; } public int Svc { get; set; } public string Date { get; set; } = ""; }
    private sealed class ChSql { public int Id { get; set; } public int User { get; set; } public int Apt { get; set; } public long Due { get; set; } public long Paid { get; set; } public long Locked { get; set; } public string Dir { get; set; } = ""; }
    private sealed record Ch(int Id, long Due, long Paid, bool Locked);

    // Corrects the active month (SqliteConn::editMonthlyBill). Per person and apartment the share goes from D (P of it paid)
    // to its new amount T: more = one more charge; less = what is still owed comes off first (never on a receipted charge),
    // what was paid beyond T is that person's surplus: it pays what they still owe in this month, the rest is given back.
    public async Task<(bool ok, double returned)> EditMonthlyBill(int billId, string note, List<BillReasonDto> reasons, List<JointShareDto> sharesIn)
    {
        Error = "";
        var b = await FindBill(billId);
        if (b is null) { Error = "Τα έξοδα δεν υπάρχουν."; return (false, 0); }
        if (b.Status != "open") { Error = "Τα έξοδα έχουν ήδη πληρωθεί και δεν διορθώνονται."; return (false, 0); }
        int bid = b.BuildingId;
        var totalN = await CheckBillReasons(bid, reasons);
        if (totalN is null) return (false, 0);
        long total = totalN.Value;
        var shares = new List<JointShareDto>(sharesIn);
        int wholeUser = await BuildingClientId(bid);
        if (shares.Count == 0)
        {
            if (wholeUser <= 0) { Error = "Η πολυκατοικία δεν έχει δική της καρτέλα πελάτη."; return (false, 0); }
            shares.Add(new JointShareDto { UserId = wholeUser, ApartmentId = 0, Amount = total / 100.0 });
        }
        long sum = 0; var target = new SortedDictionary<(int, int), long>();
        foreach (var sh in shares)
        {
            if (sh.UserId <= 0) { Error = "Μερίδιο χωρίς ένοικο δεν μπορεί να χρεωθεί."; return (false, 0); }
            if (sh.ApartmentId <= 0 && sh.UserId != wholeUser) { Error = "Κάθε μερίδιο χρειάζεται διαμέρισμα."; return (false, 0); }
            if (Cents(sh.Amount) <= 0) { Error = "Κάθε μερίδιο που χρεώνεται πρέπει να είναι μεγαλύτερο από 0."; return (false, 0); }
            var k = (sh.UserId, Math.Max(sh.ApartmentId, 0));
            if (target.ContainsKey(k)) { Error = "Το ίδιο διαμέρισμα/ένοικος εμφανίζεται δύο φορές."; return (false, 0); }
            target[k] = Cents(sh.Amount); sum += Cents(sh.Amount);
        }
        if (sum != total) { Error = "Τα μερίδια αθροίζουν " + FormatMoney(sum / 100.0) + " € αντί για " + FormatMoney(total / 100.0) + " €."; return (false, 0); }

        // the month's charges now, per person and apartment
        var op = (await Query<OpSql>("SELECT o.batch_id AS \"Batch\", o.source_id AS \"Svc\", o.op_date AS \"Date\" FROM joint_ops o WHERE o.id = @p0", b.OpId)).FirstOrDefault();
        int batch = op?.Batch ?? -1, svc = op?.Svc ?? -1; string date = op?.Date ?? "";
        var now = new SortedDictionary<(int, int), List<Ch>>();
        foreach (var c in await Query<ChSql>(
            "SELECT c.id AS \"Id\", COALESCE(c.user_id,0) AS \"User\", COALESCE(c.apartment_id,0) AS \"Apt\", CAST(ROUND(c.amount_due*100) AS INTEGER) AS \"Due\", CAST(ROUND(c.amount_paid*100) AS INTEGER) AS \"Paid\", " +
            "  EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = c.id AND r.status = 'issued') " +
            "  OR EXISTS (SELECT 1 FROM allocations a JOIN payments p ON p.id = a.payment_id JOIN receipts r ON r.id = p.receipt_id WHERE a.charge_id = c.id AND r.status = 'issued') AS \"Locked\", " +
            "  c.direction AS \"Dir\" FROM charges c WHERE c.batch_id = @p0 ORDER BY c.id", batch))
        {
            var k = (c.User, c.Apt);
            if (!now.TryGetValue(k, out var list)) now[k] = list = [];
            if (c.Dir == "out") list.Add(new Ch(-c.Id, c.Due, c.Paid, true));      // a return: counted, never changed
            else list.Add(new Ch(c.Id, c.Due, c.Paid, c.Locked != 0));
        }
        if (batch <= 0 || svc <= 0) { Error = "Δεν βρέθηκαν οι χρεώσεις του μήνα."; return (false, 0); }

        long back = 0;
        bool ok = await tx.Run("mbedit", async () =>
        {
            async Task<int> NewCharge(int user, int apt, long cents, string dir, string notes) =>
                await money.InsertCharge(new PaymentDto
                {
                    UserId = user, ApartmentId = apt, ServiceId = svc, AmountDue = cents / 100.0, Status = "pending", Direction = dir, Notes = notes,
                    Year = int.Parse(date[..4]), Month = int.Parse(date.Substring(5, 2)), Day = int.Parse(date.Substring(8, 2)),
                }, batch);
            var surplus = new SortedDictionary<int, long>();
            var surplusAt = new Dictionary<int, List<(int apt, long part)>>();
            var keys = new SortedSet<(int, int)>(now.Keys.Concat(target.Keys));
            foreach (var k in keys)
            {
                var list = now.TryGetValue(k, out var l) ? l : [];
                long D = 0, P = 0;
                foreach (var c in list) { if (c.Id < 0) { D -= c.Due; P -= c.Paid; } else { D += c.Due; P += c.Paid; } }
                long T = target.TryGetValue(k, out var t) ? t : 0;
                if (T > D) { if (await NewCharge(k.Item1, k.Item2, T - D, "in", "Διόρθωση εξόδων " + b.Ym) < 0) return false; continue; }
                long need = D - T;
                for (int i = list.Count - 1; i >= 0 && need > 0; i--)
                {   // what is still owed comes off, newest first
                    var c = list[i];
                    if (c.Id < 0 || c.Locked) continue;
                    long cut = Math.Min(need, c.Due - c.Paid);
                    if (cut <= 0) continue;
                    if (c.Due - cut == 0 && c.Paid == 0) await Exec("DELETE FROM charges WHERE id = @p0", c.Id);
                    else await Exec("UPDATE charges SET amount_due = @p1 WHERE id = @p0", c.Id, (c.Due - cut) / 100.0);
                    need -= cut;
                }
                if (need <= 0) continue;
                long over = Math.Max(0, P - T);
                if (need > over)
                {
                    Error = "Το μερίδιο " + (k.Item2 > 0 ? "του διαμερίσματος" : "της πολυκατοικίας") + " έχει απόδειξη και δεν μειώνεται χωρίς να ακυρωθεί πρώτα η απόδειξη.";
                    return false;
                }
                surplus[k.Item1] = surplus.GetValueOrDefault(k.Item1) + need;
                if (!surplusAt.TryGetValue(k.Item1, out var at)) surplusAt[k.Item1] = at = [];
                at.Add((k.Item2, need));
            }
            // the surplus pays what the same person still owes in this month; the rest goes back to them
            var today = clock.Today;
            foreach (var (user, extra) in surplus)
            {
                long left = extra;
                var al = new List<(int cid, long amt)>();
                foreach (var o in await Query<OwedSql>("SELECT id AS \"Id\", CAST(ROUND(balance*100) AS INTEGER) AS \"Bal\" FROM charges WHERE batch_id = @p0 AND user_id = @p1 AND direction = 'in' AND balance > 0.005 ORDER BY id", batch, user))
                {
                    if (left <= 0) break;
                    long x = Math.Min(left, o.Bal); al.Add((o.Id, x)); left -= x;
                }
                // the whole surplus is given back first (so the share and what it paid go down), then what pays the rest comes in again
                foreach (var (apt, part) in surplusAt[user])
                {
                    int cid = await NewCharge(user, apt, part, "out", "Επιστροφή από διόρθωση εξόδων " + b.Ym);
                    if (cid < 0) return false;
                    int mid = await money.InsertMoney(new MoneyDto { UserId = user, Direction = "out", Amount = part / 100.0, PayDate = today, BatchId = batch, Notes = "Επιστροφή από διόρθωση εξόδων " + b.Ym });
                    if (mid < 0 || !await money.Allocate(mid, cid, part / 100.0)) { Error = money.Error; return false; }
                }
                if (al.Count > 0)
                {
                    int mid = await money.InsertMoney(new MoneyDto { UserId = user, Direction = "in", Amount = (extra - left) / 100.0, PayDate = today, BatchId = batch, Notes = "Μεταφορά από διόρθωση εξόδων " + b.Ym });
                    if (mid < 0) { Error = money.Error; return false; }
                    foreach (var a in al) if (!await money.Allocate(mid, a.cid, a.amt / 100.0)) return false;
                }
                back += left;
            }
            // the lines, the shares and the month's total
            await Exec("DELETE FROM monthly_bill_reasons WHERE bill_id = @p0", billId);
            await InsertBillReasons(billId, reasons);
            await Exec("DELETE FROM joint_shares WHERE op_id = @p0", b.OpId);
            foreach (var sh in shares)
            {
                if (sh.ApartmentId <= 0) continue;              // the building as one has no joint_shares row
                await Exec("INSERT INTO joint_shares (op_id, apartment_id, user_id, amount, included) VALUES (@p0,@p1,@p2,@p3,1)", b.OpId, sh.ApartmentId, sh.UserId, RoundMoney(sh.Amount));
            }
            await Exec("UPDATE monthly_bills SET total = @p0, note = @p1, whole = @p2 WHERE id = @p3", total / 100.0, note, sharesIn.Count == 0 ? 1 : 0, billId);
            return true;
        });
        if (!ok) { if (tx.Error != "") Error = tx.Error; return (false, 0); }
        return (true, back / 100.0);
    }
    private sealed class OwedSql { public int Id { get; set; } public long Bal { get; set; } }

    // The cost got paid: what was not collected comes out of the Αποθεματικό, and the month is closed.
    public async Task<bool> ResolveMonthlyBill(int billId, string date)
    {
        Error = "";
        var b = await FindBill(billId);
        if (b is null) { Error = "Τα έξοδα δεν υπάρχουν."; return false; }
        if (b.Status == "resolved") { Error = "Τα έξοδα έχουν ήδη πληρωθεί."; return false; }
        long fund = (await Query<long>("SELECT COALESCE(SUM(CASE WHEN direction = 'in' THEN CAST(ROUND(amount*100) AS INTEGER) ELSE -CAST(ROUND(amount*100) AS INTEGER) END), 0) AS \"Value\" " +
                                       "FROM fund_moves WHERE building_id = @p0", b.BuildingId)).FirstOrDefault();
        // nothing missing: the fund is not needed, even when it is below zero
        if (Cents(b.Owed) > 0 && Cents(b.Owed) > fund) { Error = "Το αποθεματικό δεν φτάνει για να καλύψει τα " + FormatMoney(b.Owed) + " € που λείπουν."; return false; }
        bool ok = await tx.Run("mresolve", async () =>
        {
            if (Cents(b.Owed) > 0)
            {   // SqliteConn::fundExpense
                if (!System.Text.RegularExpressions.Regex.IsMatch(date, @"^\d+-\d+-\d+") || System.Text.Encoding.UTF8.GetByteCount(date) != 10) { Error = "Μη έγκυρη ημερομηνία."; return false; }
                var desc = "Κάλυψη κόστους " + b.Ym + ": συνολικό κόστος " + FormatMoney(b.Total) + " €, εισπράχθηκαν " + FormatMoney(b.Collected) + " €";
                await Exec("INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, partner_id, payee, note, joint_op_id) " +
                           "VALUES (@p0,@p1,'out',@p2,'expense',@p3,@p4,@p5,@p6,@p7)", b.BuildingId, date, RoundMoney(b.Owed), desc, null, null, null, null);
            }
            await Exec("UPDATE monthly_bills SET status = 'resolved', resolved_date = @p0, covered = @p1 WHERE id = @p2", date, b.Owed, billId);
            return true;
        });
        if (!ok && tx.Error != "") Error = tx.Error;
        return ok;
    }

    // ---------------- helpers ----------------
    private static bool ValidYm(string ym)
    {   // sscanf("%d-%d") on 7 characters, month 1..12
        if (ym.Length != 7) return false;
        var m = System.Text.RegularExpressions.Regex.Match(ym, @"^\s*([+-]?\d+)-\s*([+-]?\d+)");
        return m.Success && int.TryParse(m.Groups[2].Value, out var mo) && mo >= 1 && mo <= 12;
    }

    private static SqliteParameter[] Params(object?[] a) =>
        a.Select((v, i) => new SqliteParameter("@p" + i, v ?? DBNull.Value)).ToArray();

    private async Task Exec(string sql, params object?[] a)
    {
        await db.Database.OpenConnectionAsync();
        await db.Database.ExecuteSqlRawAsync(sql, Params(a));
    }

    private async Task<List<T>> Query<T>(string sql, params object?[] a)
    {
        await db.Database.OpenConnectionAsync();
        return await db.Database.SqlQueryRaw<T>(sql, Params(a)).ToListAsync();
    }

    private async Task<long> LastId() => (await Query<long>("SELECT last_insert_rowid() AS \"Value\"")).First();

    private static long Cents(double eur) => (long)Math.Round(eur * 100.0, MidpointRounding.AwayFromZero);
    private static double RoundMoney(double eur) => Cents(eur) / 100.0;
    private static string FormatMoney(double eur)
    {
        long c = Cents(eur);
        return (c < 0 ? "-" : "") + (Math.Abs(c) / 100) + "." + (Math.Abs(c) % 100).ToString("D2");
    }
}
