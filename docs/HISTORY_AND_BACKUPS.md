# History, going back, backups, Excel

Written 29.12.2026. The first part exists in the code; **«Planned»** at the end is only discussed, nothing of it is built.

## 1. The history (audit log)

- Triggers write every insert, change and delete of the logged tables in `audit_log`: the row before and after, and when.
- Since database version 73 the log also covers `contract_service_split`, `service_partner`, `package_line_payout`.
- A migration that adds a column to a logged table must write a `BASELINE` row and call `ensureAuditTriggers()`.
- Screen: menu «Ιστορικό».

## 2. Going back (menu «Ιστορικό» → tab «Επιστροφή»)

Like git, but cheap: no copies are kept. The log already holds every row before and after, so «as it was after entry N» is worked out from it.

1. Choose a moment, or «before this action».
2. The app shows what changed since, in groups that do not depend on each other.
3. Tick the groups that go back. Everything else stays as it is now.
4. It is tried first without writing anything. If it cannot be done, it says why.
5. After the confirmation it is done all together or not at all.

Going back is itself written in the history, so it can be taken back the same way.

### The map: what goes with what

| Tied together | |
|---|---|
| allocation | its payment and its charge |
| fund move | its payment, charge, κοινόχρηστο |
| expense share | its fund move |
| monthly bill | its lines, payments, κοινόχρηστο and shares |
| charge | its contract |
| contract | its lines, products, cancellation |
| store move | its charge or contract |
| clearance | its lines, the charges it cleared, the cost lines it made |
| receipt | its payments and lines |

| Group | What is in it |
|---|---|
| a building | all of the above when a κοινόχρηστο, a month or a fund move is in it; its apartments and residents |
| a client | their charges, payments, contracts, offers |
| the store | products and moves |
| the partners | partners and clearances |
| the catalogue | services, packages |
| the notes | notes |

When two groups share something (one payment for two clients, for example) they go back together.

### Rules

- A shared record (service, partner, product, apartment) made since then **stays** if something that does not go back still uses it. The confirmation says so.
- Money records are never left half. If that would happen, going back is refused.
- Changes made by a program upgrade, and scheduled charges that became due with the date, do not count as changes.

### Limits

- It goes back only as far as the log goes.
- Attached files on the disk are not touched, only their records.

## 3. Backups

| File | When | Kept |
|---|---|---|
| `backups/<name>_YYYYMMDD.db` | by itself, the first time the app opens each day | the newest 14 |
| `backups/before_<name>_<time>.db` | before an old copy becomes the main database | all |

Settings → «Παλιά αντίγραφα…»: the list, and «Άλλο αρχείο…» for a copy somewhere else. «Να γίνει η κύρια»:

1. The copy is checked (`quick_check`).
2. The confirmation shows now and then: last change, clients, charges.
3. The current database is kept as `before_…`.
4. The copy is put in the place of the current one, and the app restarts. An older copy is upgraded when it opens.

This **replaces the content** of the current database. It does not make the app point to another file.

**Not in the backups: the `attachments/` folder.** The copies are also on the same disk as the database.

## 4. Everything in Excel

Settings → «Εξαγωγή όλων σε Excel»: one file, a contents sheet, a sheet for each table that has something, and «Ιστορικό αλλαγών». Greek names, real dates and money, names in place of ids for clients, services, partners, buildings, apartments, packages, products.

Still not readable enough: links to charges, payments and contracts are bare numbers, and there are many sheets (38 for `small.db`).

## 5. Where it is in the code

| File | What |
|---|---|
| `src/Rewind.inc` | going back, checking and restoring backups |
| `src/SqliteConn.cpp` `autoBackup` | the daily copy |
| `src/ui/screens/Story.cpp` | the history screen, `DrawGoBack` |
| `src/ui/screens/Backup.cpp` | the backups window, the Excel button |
| `src/ExportAll.h`, `src/DbWords.h`, `src/FlatJson.h` | the Excel, the Greek words, reading the log |
| `tests/rewind_test.cpp` | the test |
| `tools/dbcheck.cpp` | checks a temporary copy of a database; `dbcheck <db> excel <out.xlsx>` writes the Excel |

Checked on 24.12.2026: a building's two months go back while a client's charge and contract stay; undoing it gives exactly the same data; restore of a backup and forward again. On copies: `small.db` 54 returns one by one and 54 whole, none refused; `fruits.db` 4. The screens were not looked at, only the data.

## 6. Planned (not built)

**«Αντίγραφο σε φάκελο…»**: choose a folder in the Windows window and copy the database there.
- Before: the folder exists, it can be written, there is enough free space.
- Copy to a temporary name, check the copy, then give it its real name. A half copy never looks like a good one.
- Together with `attachments/`.

**«Επιλογή βάσης…»**: choose which database file the app opens, checked before it is accepted. Different from «Παλιά αντίγραφα…», which replaces the content of the current one. Today the path is typed by hand in the settings and is not checked.
- Folders with Greek names may fail today: `main.cpp` reads paths in the Windows code page, SQLite wants UTF-8. To be tried and fixed with it.

**Better Excel**: about 10 main sheets; a readable code for each record (ΧΡ-45, ΠΛ-21, ΣΥΜ-2) in place of the bare number; the codes are links that jump to the row. So the connections stay without showing database ids.

### Open questions

1. Backup to the chosen folder only with the button, or by itself every day too?
2. One clear Excel, or a second technical one with everything as well?
3. When the catalogue goes back, a service made since that is still used stays. Is that right?
