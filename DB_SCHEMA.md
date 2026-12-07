# How the database works

One SQLite file (`data.db`). It has about 46 tables in four groups:

1. **people and buildings**,
2. **money** (charges, payments and what links them),
3. **contracts and the catalogue**,
4. **building management** (κοινόχρηστα, the fund, monthly expenses).

Underneath all of them is the **audit log**: every insert, change and delete writes a row there, with the values before and after.

GitHub draws the diagrams below by itself. In VS Code, use a Mermaid preview extension.

---

## 1. The idea in one picture

```mermaid
flowchart LR
    U[users<br/>clients, residents, buildings-as-clients] -->|owes| C[charges<br/>what is owed]
    S[services] --> C
    C -->|paid by| A[allocations<br/>this much of that payment<br/>goes to this charge]
    P[payments<br/>money that moved] --> A
    P --> R[receipts]
    C -->|direction = out| PC[partner_costs<br/>our cost to a partner]
    PC --> PT[partners]
    C -.->|part of| K[contracts]
    C -.->|part of| J[joint_ops<br/>κοινόχρηστα]
    J --> F[fund_moves<br/>building fund]
    AL[(audit_log<br/>every change, before and after)]
```

**Three rules hold everything together:**

- **A charge is what is owed. A payment is money that moved.** They are separate records. An **allocation** says "this much of that payment pays that charge". So one transfer can pay several bills, and one bill can be paid in several goes.
- **The database keeps the sums itself.** Triggers recompute a charge's `amount_paid` from its allocations, and its `balance = amount_due − amount_paid`. The screens never write those two columns.
- **Direction.** `in` = a client owes us or paid us. `out` = we owe a partner or paid them (our cost). One service charge is usually two charges: the price to the client (`in`) and the cost to the partner (`out`), in the same `batch_id`. Profit = in − out.

---

## 2. Money

```mermaid
erDiagram
    users ||--o{ charges : "owes"
    services ||--o{ charges : "for"
    apartments ||--o{ charges : "at"
    payment_batches ||--o{ charges : "saved together"
    payment_batches ||--o{ payments : "saved together"
    payment_batches ||--o| payment_plans : "installments"
    users ||--o{ payments : "paid"
    payments ||--o{ allocations : "split into"
    charges ||--o{ allocations : "paid by"
    receipts ||--o{ payments : "covers"
    receipts ||--o{ receipt_lines : "lines"
    charges ||--o| partner_costs : "cost of"
    partners ||--o{ partner_costs : "is owed"
    partners ||--o{ partner_docs : "invoices"
    payments ||--o{ partner_docs : "paid with"
    offers ||--o{ offer_uses : "used on"

    charges {
        int id
        int user_id
        int service_id
        date charge_date
        money amount_due
        money amount_paid "kept by triggers"
        money balance "kept by triggers"
        text direction "in or out"
        text status "future, owed, ..."
        int batch_id
        int contract_id
    }
    payments {
        int id
        int user_id
        date pay_date
        money amount
        text direction
        text method
        int receipt_id
    }
    allocations {
        int payment_id
        int charge_id
        money amount
    }
```

What the database refuses, so the numbers can't drift:

- An allocation can't be larger than its payment.
- Money with an issued receipt can't change. Cancel the receipt first.
- A charge with payments can't be deleted, and nor can a payment with allocations.
- Receipts are never deleted, only cancelled with a reason.
- A charge's or a payment's batch is fixed when it is created.

---

## 3. Contracts and the catalogue

```mermaid
erDiagram
    users ||--o{ contracts : "signs"
    contracts ||--o{ contract_items : "services in it"
    contracts ||--o{ charges : "one per installment"
    contracts ||--o| contract_cancels : "ended"
    services ||--o{ contract_items : ""
    services ||--o| service_costs : "default cost"
    services ||--o{ service_users : "who uses it"
    master_services ||--o{ master_service_components : "package of"
    services ||--o{ master_service_components : ""
    store_items ||--o{ store_moves : "in / out"
    store_items ||--o{ service_items : "used by service"
```

- A contract is fixed once signed (the database refuses changes). Each month is a normal charge with `contract_id`, so it is collected, receipted and audited like any other charge.
- The store tables are kept up by the app's migrations (`SqliteConn.cpp`), not by `create_tables.sql`.

---

## 4. Building management

```mermaid
erDiagram
    buildings ||--o{ apartments : "has"
    buildings ||--o| managed_buildings : "we manage it"
    apartments ||--o{ residents : "who lives there"
    users ||--o{ residents : "as a client"
    buildings ||--o{ joint_ops : "κοινόχρηστα"
    joint_ops ||--o{ joint_shares : "each apartment's part"
    joint_ops ||--o{ charges : "residents' shares + our costs"
    buildings ||--o{ monthly_bills : "monthly expenses"
    monthly_bills ||--o{ monthly_bill_reasons : "what for"
    monthly_bills |o--|| joint_ops : "charged as"
    building_partners ||--o{ monthly_bill_reasons : "paid to"
    buildings ||--o{ building_partners : ""
    buildings ||--o{ fund_moves : "the fund (αποθεματικό)"
    fund_moves ||--o{ expense_shares : "whose part"
    buildings ||--o| deposit_limits : "minimum"
```

- **A κοινόχρηστο** (`joint_ops`) is split into **shares** (`joint_shares`). Each share becomes a charge to the resident (`in`), and the expense becomes our cost (`out`). Once made, the split is fixed.
- **The fund** is a running list of `fund_moves` (in and out). It is never edited or deleted: a mistake is fixed with a new correction move. When a resident pays a share, a trigger writes the fund move by itself.
- **Monthly expenses** (`monthly_bills`) are a month's reasons and amounts, charged on to the residents through a joint op.

---

## 5. The history (audit log)

```mermaid
flowchart LR
    X[any INSERT / UPDATE / DELETE<br/>on a business table] -->|trigger| L[(audit_log)]
    L --> S[Ιστορικό ενεργειών screen]
```

`audit_log` has these columns:

- `changed_at`, `actor`, `table_name`, `record_id`;
- `action_type`: INSERT, UPDATE or DELETE;
- `old_data` and `new_data`: the whole row as JSON;
- `reason`;
- `prev_hash` and `hash`: a chain, so a removed row shows.

The rules:

- Every save in the app is one transaction, so its rows share the same second. The «Ιστορικό ενεργειών» screen groups them back into one action.
- A correction made there (a new price, a new paid sum) is a new change with the reason «Διόρθωση: …». The old values stay in the log, so the history always shows how it was before.

---

## Where it lives in the code

| What | Where |
|---|---|
| Tables, triggers, migrations | `src/SqliteConn.cpp` (`createTables` and the migrations), `create_tables.sql` (the base) |
| Every read and write the app does | `src/DataConn.h` (the interface), `src/SqliteConn.cpp` (SQLite) |
| The screens | `src/ui/` (see `docs/UI_STRUCTURE.md`) |
