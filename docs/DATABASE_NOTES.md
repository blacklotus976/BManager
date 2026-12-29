# The database: where it stands

Written 29.12.2026. The tables themselves are explained in `DB_SCHEMA.md`.

## Now

- Version **75** (`PRAGMA user_version`), 61 tables. The next change is version 76.
- An older file is upgraded by itself when the app opens it. An upgrade cannot be taken back: keep a copy first.
- `config.ini` says which file opens (`db_path`).

| File (in `build/Release`) | Version on 29.12 |
|---|---|
| `small.db` | 75 |
| `empty.db` | 68 |
| `fruits.db` | 60 |
| `data.db` | 40 |

## Last versions

| Version | What |
|---|---|
| 71 | corrections of bills |
| 72 | products and store |
| 73 | three more tables in the history, for going back |
| 74 | clearances: a job is a charge and a partner, undo |
| 75 | clearances: a contract comes once, when it is over, by service and partner; products only suggested |

## Is it final? Not yet

The base is steady: charges, payments, allocations, contracts, buildings, history. What is still open:

1. **Clearances.** Fixed in versions 74 and 75 (`CLEARANCES.md`); to be tried with real work.
2. **Leftover tables.** `cleared_service_costs` and `cleared_cost_lines` only keep the old partner costs that an upgrade took off the books; no screen reads them. Look at what they hold in the real database before removing them. `residencies` and `service_users` look old too, but the code still uses them: they stay. 24 tables of `small.db` are empty, mostly features not used there.
3. **Real use.** About a week with real work before calling it final.

Final does not mean closed: new versions can still add things, and old files are upgraded.

## Open question

Is `small.db` only for tests, with the real database starting empty?
