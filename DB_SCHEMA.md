# How the database works

One SQLite file (`data.db`). This describes version **75** (`PRAGMA user_version`), with 61 tables, as of 29.12.2026. The main groups:

1. **people and buildings**,
2. **money** (charges, payments and what links them),
3. **contracts and the catalogue**,
4. **partners and clearances** (what we owe the people who do the jobs),
5. **building management** (κοινόχρηστα, the fund, monthly expenses).

Underneath all of them is the **audit log**: every insert, change and delete writes a row there, with the values before and after.

Every table with its columns is in section 8, and as a picture in `docs/db_schema.png`. GitHub draws the diagrams below by itself. In VS Code, use a Mermaid preview extension.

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
        text status "future, pending, paid"
        int batch_id
        int contract_id
        int partner_id "who does it (no debt by itself)"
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
    contracts ||--o{ contract_items : "charged as"
    contracts ||--o{ contract_lines : "each service, each time"
    partners ||--o{ contract_lines : "does it"
    contracts ||--o{ store_moves : "products used"
    contracts ||--o{ charges : "per service and installment"
    contracts ||--o| contract_cancels : "ended"
    services ||--o{ contract_items : ""
    services ||--o| service_costs : "default cost"
    services ||--o{ service_users : "who uses it"
    master_services ||--o{ master_service_components : "package of"
    services ||--o{ master_service_components : ""
    store_items ||--o{ store_moves : "in / out"
    store_items ||--o{ service_items : "used by service"
    master_services ||--o{ package_items : "its products"
    store_items ||--o{ package_items : ""
    services ||--o| service_partner : "usually done by"
```

- What was agreed (client, money, dates) never changes. Each installment is a normal charge with `contract_id`, so it is collected, receipted and audited like any other charge.
- `contract_lines` says who does each service each time, and for how much. A contract with one final price has `to_be_distributed = 1` until it is given to services. That can happen later, even after it is paid.
- The store tables are kept up by the app's migrations (`SqliteConn.cpp`), not by `create_tables.sql`.

---

## 4. Partners and clearances

```mermaid
erDiagram
    charges ||--o{ settle_terms : "a job"
    contracts ||--o{ settle_terms : "one per service and partner"
    partners ||--o{ settle_terms : "did it"
    services ||--o| service_split : "suggested %"
    settle_terms ||--o{ settle_costs : "deductions"
    store_items ||--o{ settle_costs : "product (optional)"
    settle_terms ||--o| settlement_lines : "cleared once"
    settlements ||--o{ settlement_lines : "jobs in it"
    partners ||--o{ settlements : "with"
    charges ||--o| settlement_lines : "what we owe for it"
```

- A **job** (`settle_terms`) is one of two things:
  - a plain charge that names a partner. The job has the same id as the charge;
  - one service of a contract with one partner: `contract_id`, `service_id` and `part` (their amount). `charge_id` is then the last installment. These ids start above 1,000,000,000.
- **Ready** is not a column. It is worked out: the client paid and owes nothing. For a contract, the whole contract must be over.
- A clearance writes an `out` charge for each job: `settlement_lines.cost_charge_id`.
- Once cleared, the job, its deductions and its charges are locked. Undo is possible until the partner is paid or the clearance is closed.

More in `docs/CLEARANCES.md`.

---

## 5. Building management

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

## 6. The history (audit log)

```mermaid
flowchart LR
    X[any INSERT / UPDATE / DELETE<br/>on a business table] -->|trigger| L[(audit_log)]
    L --> S[Ιστορικό ενεργειών screen]
```

`audit_log` has these columns:

- `changed_at`, `actor`, `table_name`, `record_id`;
- `action_type`: INSERT, UPDATE or DELETE, and BASELINE when an upgrade reshapes a table;
- `old_data` and `new_data`: the whole row as JSON;
- `reason`;
- `prev_hash` and `hash`: a chain, so a removed row shows.

The rules:

- Every save in the app is one transaction, so its rows share the same second. The «Ιστορικό ενεργειών» screen groups them back into one action.
- SQLite runs the newest trigger of a table first, and the log must write first. So after making another trigger on a logged table, call `renewAuditTriggers()`.
- A correction made there (a new price, a new paid sum) is a new change with the reason «Διόρθωση: …». The old values stay in the log, so the history always shows how it was before.

---

## 7. Where it lives in the code

| What | Where |
|---|---|
| Tables, triggers, migrations | `src/SqliteConn.cpp` (`createTables` and the migrations), `create_tables.sql` (the base) |
| Every read and write the app does | `src/DataConn.h` (the interface), `src/SqliteConn.cpp` (SQLite) |
| The screens | `src/ui/` (see `docs/UI_STRUCTURE.md`) |

---

## 8. Every table (version 75: 61 tables, 101 links)

**Bold** = the key. `→` = points to that table.

### People and buildings

| Table | What | Columns |
|---|---|---|
| `users` | clients, residents and buildings-as-clients | **id**, full_name, phone, created_at, special_code, apartment_id → apartments, kind, email, afm, client_building_id → buildings, resident, code, extra_json, manager_name, own_address, own_area, own_postal_code |
| `user_deletions` | clients hidden from the lists | **user_id** → users, deleted_at, note |
| `buildings` | the buildings | **id**, address, area, postal_code, afm, created_at |
| `apartments` | their apartments | **id**, building_id → buildings, label, extra_json |
| `residents` | who lives in each apartment, from when to when | **id**, user_id → users, apartment_id → apartments, full_name, phone, email, start_date, end_date, note, created_at, legacy_user_id → users, exit_owed |
| `residencies` | older record of a client's apartments, still used for their history | **id**, user_id, apartment_id, from_date, to_date |

### Money

| Table | What | Columns |
|---|---|---|
| `charges` | what is owed (`in`: by a client, `out`: by us) | **id**, service_id → services, user_id → users, apartment_id → apartments, charge_date, amount_due, amount_paid, balance, status, direction, notes, resolution_date, resolved_at, created_at, batch_id → payment_batches, contract_id → contracts, completed_on, partner_id → partners |
| `payments` | money that moved | **id**, user_id → users, pay_date, amount, direction, method, reference, notes, receipt_id → receipts, batch_id → payment_batches, legacy_line, created_at |
| `allocations` | how much of a payment goes to which charge | **id**, payment_id → payments, charge_id → charges, amount, created_at |
| `payment_batches` | charges and payments saved together | **id**, label, created_at |
| `payment_plans` | installment plans | **id**, batch_id → payment_batches, installments, every, receipt_mode, total, created_at |
| `receipts` | receipts, cancelled but never deleted | **id**, series, number, issue_date, user_id → users, building_id → buildings, total, method, rf_code, paper_ref, bank_ref, notes, status, void_reason, voided_at, created_at |
| `receipt_lines` | their lines | **id**, receipt_id → receipts, charge_id, service_id, charge_date, label, amount |
| `partner_costs` | which partner an `out` charge is owed to | **charge_id** → charges, partner_id → partners |
| `partner_docs` | the partners' invoices | **id**, payment_id → payments, charge_id → charges, partner_id → partners, doc_type, number, doc_date, amount, notes, created_at |

### Partners and clearances

| Table | What | Columns |
|---|---|---|
| `partners` | the people who do jobs | **id**, name, trade, phone, email, afm, notes, active, created_at, iban, extra_json |
| `service_split` | suggested partner % and ΦΠΑ of a service | **service_id** → services, partner_pct, vat_rate |
| `settle_terms` | **one job to clear**: a charge, or one service of a contract, with one partner | **id**, charge_id → charges, partner_id → partners, partner_pct, vat_rate, contract_id → contracts, service_id → services, part, created_at |
| `settle_costs` | deductions of a job | **id**, job_id → settle_terms, reason, amount, stage, item_id → store_items |
| `settlements` | a clearance | **id**, partner_id → partners, settle_date, cutoff_rule, status, notes, created_at, closed_at |
| `settlement_lines` | the jobs in it, with their final numbers | **id**, settlement_id → settlements, job_id → settle_terms, charge_id → charges, partner_id → partners, cutoff_date, partner_pct, vat_rate, gross, net, vat, ded_before_vat, ded_before_split, ded_after_split, partner_share, partner_vat, payable, our_profit, cost_charge_id → charges |

### Services, packages, offers

| Table | What | Columns |
|---|---|---|
| `services` | the catalogue | **id**, label, extra_notes, created_at, suggested_price, code, partner_id → partners, settled |
| `service_costs` | what a service costs us by default | **service_id** → services, cost |
| `service_partner` | who usually does it | **service_id** → services, partner_id → partners |
| `service_users` | services tied to particular clients | **service_id** → services, **user_id** → users |
| `service_items` | products a service uses | **service_id** → services, **item_id** → store_items, qty |
| `master_services` | packages | **id**, label, created_at, active, retired_at, fixed_price, code, special_code |
| `master_service_components` | the services in a package | **master_service_id** → master_services, **service_id** → services, removed_at, qty, unit_price, line_price, items_set |
| `package_items` | products of a service inside a package | **master_service_id** → master_services, **service_id** → services, **item_id** → store_items, qty, final_qty |
| `package_line_partners` | who does each copy of a service in a package | **master_service_id** → master_services, **service_id**, **copy_no**, partner_id → partners |
| `package_line_payout` | how that partner is paid (now, later, clearance) | **master_service_id** → master_services, **service_id**, mode, cost, pay_now, pct, vat |
| `offers` | offers | **id**, name, kind, value, user_id → users, target_type, target_id, valid_from, valid_to, status, note, cancel_reason, created_at |
| `offer_uses` | where an offer was used | **id**, offer_id → offers, charge_id, list_price, discount, created_at |

### Contracts

| Table | What | Columns |
|---|---|---|
| `contracts` | what was agreed: client, total, installments | **id**, user_id → users, source_type, source_id, label, start_date, end_date, total, cost, installments, partner_id, notes, created_at, to_be_distributed |
| `contract_items` | what was charged when it was made | **id**, contract_id → contracts, service_id, label, amount, cost |
| `contract_lines` | each service, each time: price and partner | **contract_id** → contracts, **service_id** → services, **copy_no**, amount, partner_id → partners |
| `contract_service_split` | each service's share of a final price | **contract_id** → contracts, **service_id** → services, amount, partner_id |
| `contract_cancels` | cancelled contracts and why | **contract_id** → contracts, cancelled_on, reason |

### Store

| Table | What | Columns |
|---|---|---|
| `store_items` | products | **id**, name, code, suggested_cost, notes, active, created_at, min_stock |
| `store_moves` | bought (`in`) and used (`use`), by a charge or a contract | **id**, item_id → store_items, kind, qty, unit_cost, total, partner_id → partners, charge_id → charges, move_date, notes, created_at, contract_id → contracts, service_id → services |
| `store_item_partners` | who sells them | **item_id** → store_items, **partner_id** → partners |

### Building management

| Table | What | Columns |
|---|---|---|
| `managed_buildings` | the buildings we manage | **building_id** → buildings, active, started_at, ended_at, note |
| `building_partners` | a building's own partners | **id**, building_id → buildings, name, trade, address, phone, email, afm, iban, notes, source_partner_id → partners, active, created_at, extra_json |
| `joint_services` | kinds of κοινόχρηστα | **id**, service_id → services, kind, active, created_at |
| `joint_ops` | one κοινόχρηστο | **id**, building_id → buildings, source_type, source_id, kind, label, total, op_date, params_json, note, batch_id → payment_batches, created_at |
| `joint_shares` | each apartment's part | **id**, op_id → joint_ops, apartment_id → apartments, user_id → users, amount, included, exclude_reason |
| `monthly_bills` | a building's month | **id**, building_id → buildings, ym, op_id → joint_ops, total, status, resolved_date, covered, note, created_at, whole |
| `monthly_bill_reasons` | its lines | **id**, bill_id → monthly_bills, reason, amount, partner_id → building_partners, is_fee |
| `bill_line_pays` | which lines were paid, and when | **id**, bill_id → monthly_bills, reason_id, pay_date, amount, from_fund, created_at |
| `bill_whole_paid` | who paid what, for a month logged on the whole building | **bill_id** → monthly_bills, **apartment_id**, **user_id**, share, paid, created_at |
| `fund_moves` | the Αποθεματικό, in and out | **id**, building_id → buildings, move_date, direction, amount, kind, description, user_id → users, apartment_id, partner_id → partners, payee, payment_id → payments, charge_id → charges, joint_op_id → joint_ops, allocation_id, created_at, note |
| `expense_shares` | whose part of a fund move | **id**, move_id → fund_moves, apartment_id → apartments, user_id → users, amount, created_at |
| `deposit_limits` | the level the Αποθεματικό should stay above | **building_id** → buildings, min_amount |
| `building_expense_shortcuts` | ready expenses of a building | **id**, building_id → buildings, label, amount, partner_id → building_partners, sort, uses, last_used, created_at, common_id → common_cost_shortcuts |
| `common_cost_shortcuts` | ready expenses for every building | **id**, label, amount, sort, active, created_at |

### Everything else

| Table | What | Columns |
|---|---|---|
| `notes` | notes and reminders | **id**, title, content, created_at, remind_on |
| `attachments` | attached files (the files are in `attachments/`) | **id**, entity, entity_id, sha256, file_name, kind, size_bytes, stored_path, note, created_at, removed_at, removed_reason |
| `record_deletions` | copies of deleted records | **id**, entity, record_id, label, deleted_at, hidden, restored_at, snapshot_json |
| `audit_log` | the history: every change, before and after | **id**, changed_at, actor, table_name, record_id, action_type, old_data, new_data, reason, category, prev_hash, hash |
| `cleared_service_costs` | leftover of an old upgrade, no screen reads it | **service_id**, cost, cleared_at |
| `cleared_cost_lines` | leftover of an old upgrade, no screen reads it | id, service_id, user_id, apartment_id, charge_date, amount_due, amount_paid, balance, status, direction, notes, resolution_date, resolved_at, created_at, batch_id, contract_id, completed_on, partner_id, cost_partner_id, cleared_at |
