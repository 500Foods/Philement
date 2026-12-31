# Acuranzo Database Design

This folder contains the migrations (aka database DDL and SQL) for creating a new instance of an Acuranzo database. Current supported engines include PostgreSQL 15+ (primary target via YugabyteDB), MySQL/MariaDB, SQLite, IBM DB2, Firebird 4, and SQL Server 2022.

All active development and AI-assisted migration work targets PostgreSQL 15 semantics (exercised primarily through YugabyteDB — see Hydrogen `test_38_yugabytedb_migrations.sh`). See the authoritative guidance in `/docs/He/GUIDE.md` (section "For AI / LLM Migration Generation") and `/docs/He/MIGRATION_ANATOMY.md`.

 The [migration_index.sh](../scripts/migration_index.sh) script can be used to automatically update the Migrations table below - [helium_update.sh](../scripts/helium_update.sh) will update all schema documents as well as perform other repository housekeeping tasks.

This is a summary of the migrations included. Details about individual migrations should be supplied
in the migrations themselves so that they get populated in the database directly.

## Design Notes

1. Some tables do not have a primary key, such as "sessions".  This is deliberate.
1. Scripts assume that working Base64 Decode funtionality is present across all engines.
1. Scripts assume that working JSON_INGEST functionality is present across all engines.
1. Database engines currently supported use the labels 'postgresql', 'mysql', 'sqlite', 'db2', 'firebird', and 'mssql'.
1. Each Lua migration script is focused on one element, and contains both FORWARD and REVERSE migrations.
1. **One migration = one logical change.** There are never per-engine migration files — one file covers all engines via macros. There is never more than one `query_ref` (QueryRef) added or modified in a single migration file. See `docs/He/GUIDE.md` → "One Migration = One Logical Change".
1. Migrations that change the schema also include a DIAGRAM migration.
1. Query and Subquery delimiters are required, particularly for DB2.
1. Migrations are processed as individual transactions. Any errors at all rollback and stop the migration process.
1. Migrations are loaded into the Hydrogen Payload, so it should be updated after changes are made.
1. The Stmts count reflects the number of queries and subqueries included in each migration.

## Database Files

Macro scripts are shared. They live in [`/elements/002-helium/helium/`](/elements/002-helium/helium/): `database.lua` and one `database_<engine>.lua` for PostgreSQL, MySQL, MariaDB, SQLite, DB2, Firebird, and SQL Server. This design does not keep a copy.

The 500 Courses migrations now live in [`/elements/002-helium/courses/`](/elements/002-helium/courses/). The retired numbers, and the QueryRefs that moved with them, are the inventory in [`/docs/He/COURSES_MIGRATION.md`](/docs/He/COURSES_MIGRATION.md). `Orchestrators.Orchestrator` stays here: `acuranzo_1210.lua`, and the courses-era patches 1289, 1299, 1343, and 1364. File 1289 also inserts the first `Provision.EnsureCanvasUser`. Later bodies of that script are in the Courses pack.

## Migrations

| M# | Table | Version | Updated | Stmts | Diagram | Description |
| ---- | ------- | --------- | --------- | ------- | --------- | ------------- |
| [1000](/elements/002-helium/acuranzo/migrations/acuranzo_1000.lua) | queries | 5.6.0 | 2026-09-30 | 26 | ✓ | Bootstraps the migration system by creating the queries table and supporting user-defined functions |
| [1001](/elements/002-helium/acuranzo/migrations/acuranzo_1001.lua) | lookups | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the lookups table |
| [1002](/elements/002-helium/acuranzo/migrations/acuranzo_1002.lua) | account_access | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the account_access table |
| [1003](/elements/002-helium/acuranzo/migrations/acuranzo_1003.lua) | account_contacts | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the account_contacts table |
| [1004](/elements/002-helium/acuranzo/migrations/acuranzo_1004.lua) | account_roles | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the account_roles table |
| [1005](/elements/002-helium/acuranzo/migrations/acuranzo_1005.lua) | accounts | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the accounts table |
| [1006](/elements/002-helium/acuranzo/migrations/acuranzo_1006.lua) | actions | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the actions table |
| [1007](/elements/002-helium/acuranzo/migrations/acuranzo_1007.lua) | connections | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the connections table |
| [1008](/elements/002-helium/acuranzo/migrations/acuranzo_1008.lua) | convos | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the convos table |
| [1009](/elements/002-helium/acuranzo/migrations/acuranzo_1009.lua) | dictionaries | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the dictionaries table |
| [1010](/elements/002-helium/acuranzo/migrations/acuranzo_1010.lua) | documents | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the documents table |
| [1011](/elements/002-helium/acuranzo/migrations/acuranzo_1011.lua) | languages | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the languages table |
| [1012](/elements/002-helium/acuranzo/migrations/acuranzo_1012.lua) | licenses | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the licenses table |
| [1013](/elements/002-helium/acuranzo/migrations/acuranzo_1013.lua) | lists | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the lists table |
| [1014](/elements/002-helium/acuranzo/migrations/acuranzo_1014.lua) | notes | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the notes table |
| [1015](/elements/002-helium/acuranzo/migrations/acuranzo_1015.lua) | reports | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the reports table |
| [1016](/elements/002-helium/acuranzo/migrations/acuranzo_1016.lua) | roles | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the roles table |
| [1017](/elements/002-helium/acuranzo/migrations/acuranzo_1017.lua) | rules | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the rules table |
| [1018](/elements/002-helium/acuranzo/migrations/acuranzo_1018.lua) | sessions | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the sessions table |
| [1019](/elements/002-helium/acuranzo/migrations/acuranzo_1019.lua) | systems | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the systems table |
| [1020](/elements/002-helium/acuranzo/migrations/acuranzo_1020.lua) | templates | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the templates table |
| [1021](/elements/002-helium/acuranzo/migrations/acuranzo_1021.lua) | tokens | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the tokens table |
| [1022](/elements/002-helium/acuranzo/migrations/acuranzo_1022.lua) | workflow_steps | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the workflow_steps table |
| [1023](/elements/002-helium/acuranzo/migrations/acuranzo_1023.lua) | workflows | 3.1.0 | 2025-11-23 | 6 | ✓ | Creates the workflows table |
| [1024](/elements/002-helium/acuranzo/migrations/acuranzo_1024.lua) | accounts | 1.0.0 | 2025-11-11 | 4 | ✗ | Creates administrator account |
| [1025](/elements/002-helium/acuranzo/migrations/acuranzo_1025.lua) | lookups | 1.0.0 | 2025-11-20 | 4 | ✗ | Defaults for Lookup 000 - Lookup Items |
| [1026](/elements/002-helium/acuranzo/migrations/acuranzo_1026.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 001 - Lookup Status |
| [1027](/elements/002-helium/acuranzo/migrations/acuranzo_1027.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 002 - Language Status |
| [1028](/elements/002-helium/acuranzo/migrations/acuranzo_1028.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 003 - Dictionary Status |
| [1029](/elements/002-helium/acuranzo/migrations/acuranzo_1029.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 004 - Connection Type |
| [1030](/elements/002-helium/acuranzo/migrations/acuranzo_1030.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 005 - Connected Status |
| [1031](/elements/002-helium/acuranzo/migrations/acuranzo_1031.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 006 - Connection Status |
| [1032](/elements/002-helium/acuranzo/migrations/acuranzo_1032.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 007 - Rule Status |
| [1033](/elements/002-helium/acuranzo/migrations/acuranzo_1033.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 008 - Note Status |
| [1034](/elements/002-helium/acuranzo/migrations/acuranzo_1034.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 009 - Entity Type |
| [1035](/elements/002-helium/acuranzo/migrations/acuranzo_1035.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 010 - Workflow Status |
| [1036](/elements/002-helium/acuranzo/migrations/acuranzo_1036.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 011 - Workflow Step Status |
| [1037](/elements/002-helium/acuranzo/migrations/acuranzo_1037.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 012 - Template Status |
| [1038](/elements/002-helium/acuranzo/migrations/acuranzo_1038.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 013 - License Status |
| [1039](/elements/002-helium/acuranzo/migrations/acuranzo_1039.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 014 - System Status |
| [1040](/elements/002-helium/acuranzo/migrations/acuranzo_1040.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 015 - System Access Type |
| [1041](/elements/002-helium/acuranzo/migrations/acuranzo_1041.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 016 - Account Access Type |
| [1042](/elements/002-helium/acuranzo/migrations/acuranzo_1042.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 017 - IANA Timezone |
| [1043](/elements/002-helium/acuranzo/migrations/acuranzo_1043.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 018 - Contact Type |
| [1044](/elements/002-helium/acuranzo/migrations/acuranzo_1044.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 019 - Authenticate |
| [1045](/elements/002-helium/acuranzo/migrations/acuranzo_1045.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 020 - Contact Status |
| [1046](/elements/002-helium/acuranzo/migrations/acuranzo_1046.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 021 - Feature |
| [1047](/elements/002-helium/acuranzo/migrations/acuranzo_1047.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 022 - Access Type |
| [1048](/elements/002-helium/acuranzo/migrations/acuranzo_1048.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 023 - Access Status |
| [1049](/elements/002-helium/acuranzo/migrations/acuranzo_1049.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 024 - Action Type |
| [1050](/elements/002-helium/acuranzo/migrations/acuranzo_1050.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 025 - Session Status |
| [1051](/elements/002-helium/acuranzo/migrations/acuranzo_1051.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 026 - Session Flag |
| [1052](/elements/002-helium/acuranzo/migrations/acuranzo_1052.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 027 - Query Status |
| [1053](/elements/002-helium/acuranzo/migrations/acuranzo_1053.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 028 - Query Type |
| [1054](/elements/002-helium/acuranzo/migrations/acuranzo_1054.lua) | lookups | 1.0.0 | 2025-11-22 | 6 | ✗ | Defaults for Lookup 029 - Query Quadrant |
| [1055](/elements/002-helium/acuranzo/migrations/acuranzo_1055.lua) | lookups | 1.1.0 | 2026-04-09 | 6 | ✗ | Defaults for Lookup 030 - Query Dialect |
| [1056](/elements/002-helium/acuranzo/migrations/acuranzo_1056.lua) | lookups | 1.0.0 | 2025-11-24 | 6 | ✗ | Defaults for Lookup 031 - List Types |
| [1057](/elements/002-helium/acuranzo/migrations/acuranzo_1057.lua) | lookups | 1.0.0 | 2025-11-24 | 6 | ✗ | Defaults for Lookup 032 - List Status |
| [1058](/elements/002-helium/acuranzo/migrations/acuranzo_1058.lua) | lookups | 1.0.0 | 2025-11-24 | 6 | ✗ | Defaults for Lookup 033 - Login Controls |
| [1059](/elements/002-helium/acuranzo/migrations/acuranzo_1059.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 034 - Role Status |
| [1060](/elements/002-helium/acuranzo/migrations/acuranzo_1060.lua) | lookups | 1.0.0 | 2025-11-24 | 6 | ✗ | Defaults for Lookup 035 - Role Scope |
| [1061](/elements/002-helium/acuranzo/migrations/acuranzo_1061.lua) | lookups | 1.0.0 | 2025-11-24 | 6 | ✗ | Defaults for Lookup 036 - Role Type |
| [1062](/elements/002-helium/acuranzo/migrations/acuranzo_1062.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 037 - Access Status |
| [1063](/elements/002-helium/acuranzo/migrations/acuranzo_1063.lua) | lookups | 1.0.2 | 2026-03-20 | 6 | ✗ | Defaults for Lookup 038 - AI Chat Engines |
| [1064](/elements/002-helium/acuranzo/migrations/acuranzo_1064.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 039 - AI Auditor Engines |
| [1065](/elements/002-helium/acuranzo/migrations/acuranzo_1065.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 040 - Icons |
| [1066](/elements/002-helium/acuranzo/migrations/acuranzo_1066.lua) | lookups | 1.0.0 | 2025-11-26 | 4 | ✗ | Defaults for Lookup 041 - Themes |
| [1067](/elements/002-helium/acuranzo/migrations/acuranzo_1067.lua) | lookups | 1.0.1 | 2025-11-28 | 4 | ✗ | Theme - Default |
| [1068](/elements/002-helium/acuranzo/migrations/acuranzo_1068.lua) | lookups | 1.0.0 | 2025-11-26 | 4 | ✗ | Theme - Bluish |
| [1069](/elements/002-helium/acuranzo/migrations/acuranzo_1069.lua) | lookups | 1.0.0 | 2025-12-04 | 4 | ✗ | Theme - Whiteout |
| [1070](/elements/002-helium/acuranzo/migrations/acuranzo_1070.lua) | lookups | 1.0.0 | 2025-12-16 | 4 | ✗ | Theme - Mustafar |
| [1071](/elements/002-helium/acuranzo/migrations/acuranzo_1071.lua) | lookups | 1.0.0 | 2025-12-17 | 4 | ✗ | Theme - 1977 |
| [1072](/elements/002-helium/acuranzo/migrations/acuranzo_1072.lua) | lookups | 1.0.0 | 2025-12-18 | 4 | ✗ | Theme - Lanboss |
| [1073](/elements/002-helium/acuranzo/migrations/acuranzo_1073.lua) | lookups | 1.0.0 | 2025-12-18 | 4 | ✗ | Theme - Bland |
| [1074](/elements/002-helium/acuranzo/migrations/acuranzo_1074.lua) | lookups | 1.0.0 | 2025-12-18 | 4 | ✗ | Theme - Stormy |
| [1075](/elements/002-helium/acuranzo/migrations/acuranzo_1075.lua) | lookups | 1.0.2 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 042 - Modules |
| [1076](/elements/002-helium/acuranzo/migrations/acuranzo_1076.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 043 - Tours |
| [1077](/elements/002-helium/acuranzo/migrations/acuranzo_1077.lua) | lookups | 1.0.0 | 2025-12-22 | 6 | ✗ | Defaults for Lookup 044 - Server Version History |
| [1078](/elements/002-helium/acuranzo/migrations/acuranzo_1078.lua) | lookups | 1.0.0 | 2025-12-22 | 6 | ✗ | Defaults for Lookup 045 - Client Version History |
| [1079](/elements/002-helium/acuranzo/migrations/acuranzo_1079.lua) | lookups | 1.0.0 | 2025-12-24 | 6 | ✗ | Defaults for Lookup 046 - Macro Expansion |
| [1080](/elements/002-helium/acuranzo/migrations/acuranzo_1080.lua) | lookups | 1.0.0 | 2025-12-24 | 6 | ✗ | Defaults for Lookup 047 - Translations |
| [1081](/elements/002-helium/acuranzo/migrations/acuranzo_1081.lua) | lookups | 1.0.0 | 2025-12-25 | 6 | ✗ | Defaults for Lookup 048 - Module Groups |
| [1082](/elements/002-helium/acuranzo/migrations/acuranzo_1082.lua) | lookups | 1.0.0 | 2025-12-25 | 6 | ✗ | Defaults for Lookup 049 - Document Libraries |
| [1083](/elements/002-helium/acuranzo/migrations/acuranzo_1083.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 050 - Document Status |
| [1084](/elements/002-helium/acuranzo/migrations/acuranzo_1084.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 051 - Document Types |
| [1085](/elements/002-helium/acuranzo/migrations/acuranzo_1085.lua) | lookups | 1.0.2 | 2026-03-20 | 6 | ✗ | Defaults for Lookup 052 - AI Summary Engines |
| [1086](/elements/002-helium/acuranzo/migrations/acuranzo_1086.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 053 - Report Object Types |
| [1087](/elements/002-helium/acuranzo/migrations/acuranzo_1087.lua) | lookups | 1.0.0 | 2025-12-25 | 6 | ✗ | Defaults for Lookup 054 - Report Object Attributes |
| [1089](/elements/002-helium/acuranzo/migrations/acuranzo_1089.lua) | lookups | 1.0.1 | 2026-03-18 | 6 | ✗ | Defaults for Lookup 056 - Acuranzo Systems |
| [1090](/elements/002-helium/acuranzo/migrations/acuranzo_1090.lua) | lookups | 1.0.0 | 2025-12-26 | 6 | ✗ | Defaults for Lookup 057 - Report Page Sizes |
| [1091](/elements/002-helium/acuranzo/migrations/acuranzo_1091.lua) | lookups | 1.0.0 | 2025-12-26 | 6 | ✗ | Defaults for Lookup 058 - Query Queues |
| [1092](/elements/002-helium/acuranzo/migrations/acuranzo_1092.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #001 - Get System Information |
| [1093](/elements/002-helium/acuranzo/migrations/acuranzo_1093.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #002 - Get IP Whitelist |
| [1094](/elements/002-helium/acuranzo/migrations/acuranzo_1094.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #003 - Get IP Blacklist |
| [1095](/elements/002-helium/acuranzo/migrations/acuranzo_1095.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #004 - Log Login Attempt |
| [1096](/elements/002-helium/acuranzo/migrations/acuranzo_1096.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #005 - Get Login Attempt Count |
| [1097](/elements/002-helium/acuranzo/migrations/acuranzo_1097.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #006 - Mark Repeated Login Failures |
| [1098](/elements/002-helium/acuranzo/migrations/acuranzo_1098.lua) | queries | 1.1.0 | 2026-07-04 | 4 | ✗ | QueryRef #007 - Block IP Address Temporarily |
| [1099](/elements/002-helium/acuranzo/migrations/acuranzo_1099.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #008 - Get Account ID |
| [1100](/elements/002-helium/acuranzo/migrations/acuranzo_1100.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #009 - Check Login Authorization |
| [1101](/elements/002-helium/acuranzo/migrations/acuranzo_1101.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #010 - Check Account Authorization |
| [1102](/elements/002-helium/acuranzo/migrations/acuranzo_1102.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #011 - Get Login E-Mail |
| [1103](/elements/002-helium/acuranzo/migrations/acuranzo_1103.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #012 - Check Passwoord |
| [1104](/elements/002-helium/acuranzo/migrations/acuranzo_1104.lua) | queries | 1.1.0 | 2026-07-04 | 4 | ✗ | QueryRef #013 - Store JWT |
| [1105](/elements/002-helium/acuranzo/migrations/acuranzo_1105.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #014 - Log the Login |
| [1106](/elements/002-helium/acuranzo/migrations/acuranzo_1106.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #015 - Cleanup Login Records |
| [1107](/elements/002-helium/acuranzo/migrations/acuranzo_1107.lua) | queries | 1.0.0 | 2025-12-28 | 4 | ✗ | QueryRef #016 - Log Endpoint Access |
| [1108](/elements/002-helium/acuranzo/migrations/acuranzo_1108.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #017 - Get User Roles |
| [1109](/elements/002-helium/acuranzo/migrations/acuranzo_1109.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #018 - Validate JWT |
| [1110](/elements/002-helium/acuranzo/migrations/acuranzo_1110.lua) | queries | 1.0.0 | 2025-12-29 | 4 | ✗ | QueryRef #019 - Delete JWT |
| [1111](/elements/002-helium/acuranzo/migrations/acuranzo_1111.lua) | queries | 1.0.0 | 2025-12-29 | 4 | ✗ | QueryRef #020 - Delete Account JWTs |
| [1112](/elements/002-helium/acuranzo/migrations/acuranzo_1112.lua) | queries | 1.0.0 | 2025-12-29 | 4 | ✗ | QueryRef #021 - Store Session Log |
| [1113](/elements/002-helium/acuranzo/migrations/acuranzo_1113.lua) | queries | 1.0.0 | 2025-12-29 | 4 | ✗ | QueryRef #022 - Delete Session Log |
| [1114](/elements/002-helium/acuranzo/migrations/acuranzo_1114.lua) | queries | 1.0.0 | 2025-12-29 | 4 | ✗ | QueryRef #023 - Get Session Logs List |
| [1115](/elements/002-helium/acuranzo/migrations/acuranzo_1115.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #024 - Get Session Log |
| [1116](/elements/002-helium/acuranzo/migrations/acuranzo_1116.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #025 - Get Queries List |
| [1117](/elements/002-helium/acuranzo/migrations/acuranzo_1117.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #026 - Get Lookup |
| [1118](/elements/002-helium/acuranzo/migrations/acuranzo_1118.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #027 - Get System Query |
| [1119](/elements/002-helium/acuranzo/migrations/acuranzo_1119.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #028 - Update System Query |
| [1120](/elements/002-helium/acuranzo/migrations/acuranzo_1120.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #029 - Create System Query |
| [1121](/elements/002-helium/acuranzo/migrations/acuranzo_1121.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #030 - Get Lookups List |
| [1122](/elements/002-helium/acuranzo/migrations/acuranzo_1122.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #031 - Get Lookups List + Search |
| [1123](/elements/002-helium/acuranzo/migrations/acuranzo_1123.lua) | queries | 1.0.0 | 2025-12-30 | 4 | ✗ | QueryRef #032 - Get Queries List + Search |
| [1124](/elements/002-helium/acuranzo/migrations/acuranzo_1124.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #033 - Get Session Logs List + Search |
| [1125](/elements/002-helium/acuranzo/migrations/acuranzo_1125.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #034 - Get Lookup List |
| [1126](/elements/002-helium/acuranzo/migrations/acuranzo_1126.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #035 - Get Lookup Key |
| [1127](/elements/002-helium/acuranzo/migrations/acuranzo_1127.lua) | queries | 1.0.1 | 2026-09-30 | 4 | ✗ | QueryRef #036 (OBSOLETE) - Store Chat |
| [1128](/elements/002-helium/acuranzo/migrations/acuranzo_1128.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #037 - Chats Missing Icon+Keywords |
| [1129](/elements/002-helium/acuranzo/migrations/acuranzo_1129.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #038 - Update Chat Icon+Keywords |
| [1130](/elements/002-helium/acuranzo/migrations/acuranzo_1130.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #039 (OBSOLETE) - Get Chats List |
| [1131](/elements/002-helium/acuranzo/migrations/acuranzo_1131.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #040 - Get Chats Lis + Search |
| [1132](/elements/002-helium/acuranzo/migrations/acuranzo_1132.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #041 (OBSOLETE) - Get Chat |
| [1133](/elements/002-helium/acuranzo/migrations/acuranzo_1133.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #042 - Create Lookup Key |
| [1134](/elements/002-helium/acuranzo/migrations/acuranzo_1134.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #043 - Update Lookup Key |
| [1135](/elements/002-helium/acuranzo/migrations/acuranzo_1135.lua) | queries | 1.5.0 | 2026-09-29 | 16 | ✗ | QueryRef #044 - Get Filtered Lookup: AI Models |
| [1136](/elements/002-helium/acuranzo/migrations/acuranzo_1136.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #045 - Get Version History |
| [1137](/elements/002-helium/acuranzo/migrations/acuranzo_1137.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #046 - Get Main Menu |
| [1138](/elements/002-helium/acuranzo/migrations/acuranzo_1138.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #047 - Get Documents |
| [1139](/elements/002-helium/acuranzo/migrations/acuranzo_1139.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #048 - Create Document |
| [1140](/elements/002-helium/acuranzo/migrations/acuranzo_1140.lua) | queries | 1.0.0 | 2025-12-31 | 4 | ✗ | QueryRef #049 - Get Document |
| [1141](/elements/002-helium/acuranzo/migrations/acuranzo_1141.lua) | queries | 1.0.0 | 2026-01-08 | 4 | ✗ | QueryRef #050 - Check Username/E-Mail Availability |
| [1142](/elements/002-helium/acuranzo/migrations/acuranzo_1142.lua) | queries | 1.0.0 | 2026-01-08 | 4 | ✗ | QueryRef #051 - Create New Account |
| [1143](/elements/002-helium/acuranzo/migrations/acuranzo_1143.lua) | queries | 1.0.0 | 2026-01-08 | 4 | ✗ | QueryRef #052 - Hash and Store Password |
| [1144](/elements/002-helium/acuranzo/migrations/acuranzo_1144.lua) | queries | 1.1.0 | 2026-01-10 | 6 | ✗ | Create Auth Test Accounts |
| [1145](/elements/002-helium/acuranzo/migrations/acuranzo_1145.lua) | queries | 1.4.0 | 2026-01-11 | 7 | ✗ | Test Data - Auth Test API Keys |
| [1146](/elements/002-helium/acuranzo/migrations/acuranzo_1146.lua) | queries | 1.0.0 | 2026-01-13 | 4 | ✗ | QueryRef #053 - Get Themes |
| [1147](/elements/002-helium/acuranzo/migrations/acuranzo_1147.lua) | numbers | 1.1.0 | 2026-09-26 | 9 | ✓ | Creates and populates the numbers table |
| [1148](/elements/002-helium/acuranzo/migrations/acuranzo_1148.lua) | queries | 1.0.0 | 2026-01-17 | 4 | ✗ | QueryRef #054 - Get Icons |
| [1149](/elements/002-helium/acuranzo/migrations/acuranzo_1149.lua) | queries | 1.0.0 | 2026-01-19 | 4 | ✗ | QueryRef #055 - Get Number Range |
| [1150](/elements/002-helium/acuranzo/migrations/acuranzo_1150.lua) | queries | 1.0.0 | 2026-01-20 | 4 | ✗ | QueryRef #056 - Query Error Handling |
| [1151](/elements/002-helium/acuranzo/migrations/acuranzo_1151.lua) | queries | 1.7.0 | 2026-10-01 | 10 | ✗ | QueryRef #057 - Query Params Test |
| [1152](/elements/002-helium/acuranzo/migrations/acuranzo_1152.lua) | lookups | 1.0.1 | 2026-04-11 | 4 | ✗ | Lookup 059 - Table Definitions |
| [1153](/elements/002-helium/acuranzo/migrations/acuranzo_1153.lua) | lookups | 1.0.2 | 2026-04-19 | 4 | ✗ | LithiumTable Column Types (lookup_id 059, key_idx 0) |
| [1154](/elements/002-helium/acuranzo/migrations/acuranzo_1154.lua) | lookups | 1.5.0 | 2026-07-02 | 4 | ✗ | LithiumTable JSON Schema (lookup_id 059, key_idx 1) |
| [1155](/elements/002-helium/acuranzo/migrations/acuranzo_1155.lua) | queries | 1.0.0 | 2026-03-15 | 4 | ✗ | QueryRef #060 - Get Tabulator Schemas |
| [1156](/elements/002-helium/acuranzo/migrations/acuranzo_1156.lua) | lookups | 1.3.0 | 2026-04-12 | 4 | ✗ | LithiumTable style-manager-base-vars (lookup_id 59 key_idx 11) |
| [1157](/elements/002-helium/acuranzo/migrations/acuranzo_1157.lua) | lookups | 1.2.0 | 2026-04-11 | 4 | ✗ | LithiumTable style-manager-semantic-vars (lookup_id 59 key_idx 12) |
| [1158](/elements/002-helium/acuranzo/migrations/acuranzo_1158.lua) | queries | 1.0.1 | 2026-03-20 | 4 | ✗ | QueryRef #061 - Internal: Get AI Chat Engines with API Keys |
| [1159](/elements/002-helium/acuranzo/migrations/acuranzo_1159.lua) | convo_segs | 1.0.0 | 2026-03-22 | 8 | ✓ | Creates the convo_segs table for Phase 6: Conversation History with Content-Addressable Storage + Brotli |
| [1160](/elements/002-helium/acuranzo/migrations/acuranzo_1160.lua) | convos | 1.0.0 | 2026-03-22 | 31 | ✓ | Extend convos table with segment_refs and usage tracking columns for Phase 6 |
| [1161](/elements/002-helium/acuranzo/migrations/acuranzo_1161.lua) | lookups | 1.0.0 | 2026-03-22 | 4 | ✗ | Additions to Lookup 042 - Modules |
| [1162](/elements/002-helium/acuranzo/migrations/acuranzo_1162.lua) | queries | 1.0.0 | 2026-03-22 | 4 | ✗ | QueryRef #062: Get Conversation Segments by Hash (batch retrieval) |
| [1163](/elements/002-helium/acuranzo/migrations/acuranzo_1163.lua) | queries | 1.0.0 | 2026-03-22 | 4 | ✗ | QueryRef #063: Store Conversation Segment (with deduplication) |
| [1164](/elements/002-helium/acuranzo/migrations/acuranzo_1164.lua) | queries | 1.0.0 | 2026-03-22 | 4 | ✗ | QueryRef #064: Reconstruct Conversation (get hashes + metadata) |
| [1165](/elements/002-helium/acuranzo/migrations/acuranzo_1165.lua) | queries | 1.0.0 | 2026-03-22 | 4 | ✗ | QueryRef #065: Find Conversations by Segment Content (audit) |
| [1166](/elements/002-helium/acuranzo/migrations/acuranzo_1166.lua) | queries | 1.0.0 | 2026-03-22 | 4 | ✗ | QueryRef #066: Get Conversation Storage Statistics |
| [1167](/elements/002-helium/acuranzo/migrations/acuranzo_1167.lua) | queries | 1.0.1 | 2026-09-30 | 4 | ✗ | QueryRef #067: Store Chat (with hash-based content-addressable storage) |
| [1168](/elements/002-helium/acuranzo/migrations/acuranzo_1168.lua) | queries | 1.1.0 | 2026-09-29 | 6 | ✗ | QueryRef #068: Get Chat (reconstruct from hash-based storage) |
| [1169](/elements/002-helium/acuranzo/migrations/acuranzo_1169.lua) | queries | 1.0.0 | 2026-03-22 | 4 | ✗ | QueryRef #069: Get Chats List (with segment count and storage metrics) |
| [1170](/elements/002-helium/acuranzo/migrations/acuranzo_1170.lua) | queries | 1.0.0 | 2026-03-23 | 4 | ✗ | QueryRef #070: Get Conversation Segments by Hash (BATCH retrieval) |
| [1171](/elements/002-helium/acuranzo/migrations/acuranzo_1171.lua) | media_assets | 1.0.0 | 2026-03-23 | 8 | ✓ | Creates the media_assets table for Phase 12: Advanced Multi-modal Features |
| [1172](/elements/002-helium/acuranzo/migrations/acuranzo_1172.lua) | convo_segs | 1.1.0 | 2026-09-26 | 16 | ✗ | Extend convo_segs table with content_type, mime_type, metadata columns for Phase 12 |
| [1173](/elements/002-helium/acuranzo/migrations/acuranzo_1173.lua) | queries | 1.0.0 | 2026-03-23 | 4 | ✗ | QueryRef #071: Store Media Asset (with deduplication) |
| [1174](/elements/002-helium/acuranzo/migrations/acuranzo_1174.lua) | queries | 1.0.0 | 2026-03-23 | 4 | ✗ | QueryRef #072: Retrieve Media Asset by Hash |
| [1175](/elements/002-helium/acuranzo/migrations/acuranzo_1175.lua) | account_settings | 1.0.0 | 2026-04-09 | 6 | ✓ | Creates the account_settings table |
| [1176](/elements/002-helium/acuranzo/migrations/acuranzo_1176.lua) | queries | 1.0.0 | 2026-04-09 | 4 | ✗ | QueryRef #073 - Get Account Settings |
| [1177](/elements/002-helium/acuranzo/migrations/acuranzo_1177.lua) | queries | 1.0.0 | 2026-04-09 | 4 | ✗ | QueryRef #074 - Update Account Settings |
| [1178](/elements/002-helium/acuranzo/migrations/acuranzo_1178.lua) | lookups | 1.0.0 | 2026-04-09 | 6 | ✗ | Defaults for Lookup 060 - App UI Lists |
| [1179](/elements/002-helium/acuranzo/migrations/acuranzo_1179.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable column-manager tableDef (lookup_id 059, key_idx 2) |
| [1180](/elements/002-helium/acuranzo/migrations/acuranzo_1180.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable column-manager-manager tableDef (lookup_id 059, key_idx 3) |
| [1181](/elements/002-helium/acuranzo/migrations/acuranzo_1181.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable user-profile-sections (lookup_id 059, key_idx 4) |
| [1182](/elements/002-helium/acuranzo/migrations/acuranzo_1182.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable query-manager (lookup_id 059, key_idx 5) |
| [1183](/elements/002-helium/acuranzo/migrations/acuranzo_1183.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable lookups-manager-list (lookup_id 059, key_idx 6) |
| [1184](/elements/002-helium/acuranzo/migrations/acuranzo_1184.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable lookups-manager-values (lookup_id 059, key_idx 7) |
| [1185](/elements/002-helium/acuranzo/migrations/acuranzo_1185.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable style-manager-list (lookup_id 059, key_idx 8) |
| [1186](/elements/002-helium/acuranzo/migrations/acuranzo_1186.lua) | lookups | 1.0.0 | 2026-04-12 | 4 | ✗ | LithiumTable style-manager-sections (lookup_id 059, key_idx 9) |
| [1187](/elements/002-helium/acuranzo/migrations/acuranzo_1187.lua) | lookups | 1.2.0 | 2026-04-11 | 4 | ✗ | LithiumTable version-manager (lookup_id 059, key_idx 10) |
| [1188](/elements/002-helium/acuranzo/migrations/acuranzo_1188.lua) | queries | 1.0.0 | 2026-04-23 | 4 | ✗ | QueryRef #075 - Create Account Settings |
| [1189](/elements/002-helium/acuranzo/migrations/acuranzo_1189.lua) | account_oidc_identities | 1.1.0 | 2026-09-26 | 16 | ✓ | Creates the account_oidc_identities table (OIDC RP Phase 15) |
| [1190](/elements/002-helium/acuranzo/migrations/acuranzo_1190.lua) | accounts | 1.3.0 | 2026-09-26 | 37 | ✓ | Relax accounts.password_hash to NULL for OIDC-provisioned accounts (OIDC RP Phase 16) |
| [1191](/elements/002-helium/acuranzo/migrations/acuranzo_1191.lua) | queries | 1.0.0 | 2026-05-09 | 4 | ✗ | QueryRef #080 - OIDC RP: Lookup OIDC Identity (Phase 17) |
| [1192](/elements/002-helium/acuranzo/migrations/acuranzo_1192.lua) | queries | 1.0.0 | 2026-05-09 | 4 | ✗ | QueryRef #081 - OIDC RP: Link OIDC Identity (Phase 17) |
| [1193](/elements/002-helium/acuranzo/migrations/acuranzo_1193.lua) | queries | 1.1.0 | 2026-07-09 | 4 | ✗ | QueryRef #082 - OIDC RP: Lookup Account by Email (Phase 17) |
| [1194](/elements/002-helium/acuranzo/migrations/acuranzo_1194.lua) | queries | 1.0.0 | 2026-05-09 | 4 | ✗ | QueryRef #083 - OIDC RP: Provision OIDC Account (Phase 17) |
| [1195](/elements/002-helium/acuranzo/migrations/acuranzo_1195.lua) | queries | 1.0.0 | 2026-05-09 | 4 | ✗ | QueryRef #084 - OIDC RP: Touch OIDC Identity (Phase 17) |
| [1196](/elements/002-helium/acuranzo/migrations/acuranzo_1196.lua) | lookups | 1.0.0 | 2026-06-24 | 4 | ✗ | Adds key_idx 11 'SQL - Protected' to Lookup 028 - Query Type (Cap Phase 2b) |
| [1199](/elements/002-helium/acuranzo/migrations/acuranzo_1199.lua) | contact_submissions | 1.0.0 | 2026-06-24 | 8 | ✓ | Creates the contact_submissions table (Cap Phase 2b: Contact Us form) |
| [1200](/elements/002-helium/acuranzo/migrations/acuranzo_1200.lua) | queries | 1.0.0 | 2026-06-24 | 4 | ✗ | QueryRef #086 - Insert Contact Submission (Cap-protected, slow queue) |
| [1201](/elements/002-helium/acuranzo/migrations/acuranzo_1201.lua) | scripts | 1.0.0 | 2026-07-01 | 6 | ✓ | Creates the scripts table for the Hydrogen Scripting Subsystem (Phase 11a) |
| [1202](/elements/002-helium/acuranzo/migrations/acuranzo_1202.lua) | lookups | 1.0.0 | 2026-07-01 | 8 | ✗ | Lookup 061 - Script Types for the Hydrogen Scripting Subsystem (Phase 11a) |
| [1203](/elements/002-helium/acuranzo/migrations/acuranzo_1203.lua) | lookups | 1.0.0 | 2026-07-01 | 7 | ✗ | Lookup 062 - Script Status for the Hydrogen Scripting Subsystem (Phase 11a) |
| [1204](/elements/002-helium/acuranzo/migrations/acuranzo_1204.lua) | queries | 1.0.0 | 2026-07-01 | 4 | ✗ | QueryRef #087 - Get Script by Group/Name (with code) for the Hydrogen Scripting Subsystem (Phase 11b) |
| [1205](/elements/002-helium/acuranzo/migrations/acuranzo_1205.lua) | queries | 1.0.0 | 2026-07-01 | 4 | ✗ | QueryRef #088 - List Active Scripts in Schedule Window for the Hydrogen Scripting Subsystem (Phase 11b) |
| [1206](/elements/002-helium/acuranzo/migrations/acuranzo_1206.lua) | queries | 1.0.0 | 2026-07-01 | 4 | ✗ | QueryRef #089 - List All Scripts (no code) for the Hydrogen Scripting Subsystem (Phase 11b) |
| [1207](/elements/002-helium/acuranzo/migrations/acuranzo_1207.lua) | queries | 1.0.0 | 2026-07-01 | 4 | ✗ | QueryRef #090 - Search Scripts by Criteria for the Hydrogen Scripting Subsystem (Phase 11b) |
| [1208](/elements/002-helium/acuranzo/migrations/acuranzo_1208.lua) | queries | 1.0.0 | 2026-07-01 | 4 | ✗ | QueryRef #091 - Update Script last_run_start and next_run for the Hydrogen Scripting Subsystem (Phase 11b) |
| [1209](/elements/002-helium/acuranzo/migrations/acuranzo_1209.lua) | queries | 1.0.0 | 2026-07-01 | 4 | ✗ | QueryRef #092 - Update Script last_run_end for the Hydrogen Scripting Subsystem (Phase 11b) |
| [1210](/elements/002-helium/acuranzo/migrations/acuranzo_1210.lua) | scripts | 1.0.0 | 2026-07-01 | 4 | ✗ | Seeds the default Orchestrator row in the scripts table for the Hydrogen Scripting Subsystem (Phase 11c) |
| [1211](/elements/002-helium/acuranzo/migrations/acuranzo_1211.lua) | lookups | 1.0.0 | 2026-07-07 | 10 | ✗ | Lookup 063 - Mail Queue Status for the Hydrogen Mail Relay Subsystem (Phase 4A) |
| [1212](/elements/002-helium/acuranzo/migrations/acuranzo_1212.lua) | lookups | 1.0.0 | 2026-07-07 | 8 | ✗ | Lookup 064 - Mail Template Status for the Hydrogen Mail Relay Subsystem (Phase 4A) |
| [1213](/elements/002-helium/acuranzo/migrations/acuranzo_1213.lua) | lookups | 1.0.0 | 2026-07-07 | 10 | ✗ | Lookup 065 - Mail Event Status for the Hydrogen Mail Relay Subsystem (Phase 4A) |
| [1214](/elements/002-helium/acuranzo/migrations/acuranzo_1214.lua) | lookups | 1.0.0 | 2026-07-07 | 8 | ✗ | Lookup 066 - Mail OTP Purpose for the Hydrogen Mail Relay Subsystem (Phase 4A) |
| [1215](/elements/002-helium/acuranzo/migrations/acuranzo_1215.lua) | lookups | 1.0.0 | 2026-07-07 | 9 | ✗ | Lookup 067 - Mail OTP Status for the Hydrogen Mail Relay Subsystem (Phase 4A) |
| [1216](/elements/002-helium/acuranzo/migrations/acuranzo_1216.lua) | lookups | 1.0.0 | 2026-07-07 | 7 | ✗ | Lookup 068 - Mail Route Status for the Hydrogen Mail Relay Subsystem (Phase 4A) |
| [1217](/elements/002-helium/acuranzo/migrations/acuranzo_1217.lua) | mail_templates | 1.1.0 | 2026-09-26 | 10 | ✓ | Creates the mail_templates table for the Hydrogen Mail Relay Subsystem (Phase 4B) |
| [1218](/elements/002-helium/acuranzo/migrations/acuranzo_1218.lua) | mail_queue | 1.0.0 | 2026-07-07 | 9 | ✓ | Creates the mail_queue table for the Hydrogen Mail Relay Subsystem (Phase 4B) |
| [1219](/elements/002-helium/acuranzo/migrations/acuranzo_1219.lua) | mail_attempts | 1.0.0 | 2026-07-07 | 7 | ✓ | Creates the mail_attempts table for the Hydrogen Mail Relay Subsystem (Phase 4B) |
| [1220](/elements/002-helium/acuranzo/migrations/acuranzo_1220.lua) | mail_events | 1.0.0 | 2026-07-07 | 8 | ✓ | Creates the mail_events table for the Hydrogen Mail Relay Subsystem (Phase 4B) |
| [1221](/elements/002-helium/acuranzo/migrations/acuranzo_1221.lua) | mail_otp_codes | 1.0.0 | 2026-07-07 | 8 | ✓ | Creates the mail_otp_codes table for the Hydrogen Mail Relay Subsystem (Phase 4B) |
| [1222](/elements/002-helium/acuranzo/migrations/acuranzo_1222.lua) | mail_routes | 1.0.0 | 2026-07-07 | 8 | ✓ | Creates the mail_routes table for the Hydrogen Mail Relay Subsystem (Phase 4B) |
| [1223](/elements/002-helium/acuranzo/migrations/acuranzo_1223.lua) | queries | 1.0.1 | 2026-08-21 | 4 | ✗ | QueryRef #093 - Insert Pending Mail Queue Row |
| [1224](/elements/002-helium/acuranzo/migrations/acuranzo_1224.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #094 - Get Mail Queue Row by Message UUID |
| [1225](/elements/002-helium/acuranzo/migrations/acuranzo_1225.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #095 - Get Mail Queue Row by Idempotency Key |
| [1226](/elements/002-helium/acuranzo/migrations/acuranzo_1226.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #096 - Select Next Pending Mail Queue Row |
| [1227](/elements/002-helium/acuranzo/migrations/acuranzo_1227.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #097 - Mark Mail Queue Row as Sending |
| [1228](/elements/002-helium/acuranzo/migrations/acuranzo_1228.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #098 - Mark Mail Queue Row as Sent |
| [1229](/elements/002-helium/acuranzo/migrations/acuranzo_1229.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #099 - Mark Mail Queue Row as Failed |
| [1230](/elements/002-helium/acuranzo/migrations/acuranzo_1230.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #100 - Reschedule Mail Queue Row for Retry |
| [1231](/elements/002-helium/acuranzo/migrations/acuranzo_1231.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #101 - Recover Stale Sending Mail Queue Rows |
| [1232](/elements/002-helium/acuranzo/migrations/acuranzo_1232.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #102 - Insert Mail Attempt |
| [1233](/elements/002-helium/acuranzo/migrations/acuranzo_1233.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #103 - Get Mail Template by Key |
| [1234](/elements/002-helium/acuranzo/migrations/acuranzo_1234.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #104 - List Active Mail Templates |
| [1235](/elements/002-helium/acuranzo/migrations/acuranzo_1235.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #105 - Insert Mail Template |
| [1236](/elements/002-helium/acuranzo/migrations/acuranzo_1236.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #106 - Update Mail Template |
| [1237](/elements/002-helium/acuranzo/migrations/acuranzo_1237.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #107 - Soft Delete Mail Template |
| [1238](/elements/002-helium/acuranzo/migrations/acuranzo_1238.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #108 - Insert Mail Event |
| [1239](/elements/002-helium/acuranzo/migrations/acuranzo_1239.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #109 - List Pending Mail Events |
| [1240](/elements/002-helium/acuranzo/migrations/acuranzo_1240.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #110 - Mark Mail Event Processed or Queued |
| [1241](/elements/002-helium/acuranzo/migrations/acuranzo_1241.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #111 - Mark Mail Event Suppressed |
| [1242](/elements/002-helium/acuranzo/migrations/acuranzo_1242.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #112 - Insert OTP Code |
| [1243](/elements/002-helium/acuranzo/migrations/acuranzo_1243.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #113 - Get Active OTP by Email and Purpose |
| [1244](/elements/002-helium/acuranzo/migrations/acuranzo_1244.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #114 - Consume OTP Code |
| [1245](/elements/002-helium/acuranzo/migrations/acuranzo_1245.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #115 - Increment OTP Attempts |
| [1246](/elements/002-helium/acuranzo/migrations/acuranzo_1246.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #116 - Expire Old OTP Codes |
| [1247](/elements/002-helium/acuranzo/migrations/acuranzo_1247.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #117 - Get OTP by ID |
| [1248](/elements/002-helium/acuranzo/migrations/acuranzo_1248.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #118 - Get Active Inbound Route by Sender Domain |
| [1249](/elements/002-helium/acuranzo/migrations/acuranzo_1249.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #119 - List Active Inbound Routes |
| [1250](/elements/002-helium/acuranzo/migrations/acuranzo_1250.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #120 - Insert Inbound Route |
| [1251](/elements/002-helium/acuranzo/migrations/acuranzo_1251.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #121 - Update Inbound Route |
| [1252](/elements/002-helium/acuranzo/migrations/acuranzo_1252.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #122 - Soft Delete Inbound Route |
| [1253](/elements/002-helium/acuranzo/migrations/acuranzo_1253.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #123 - Cleanup Old Sent/Failed Mail Queue Rows |
| [1254](/elements/002-helium/acuranzo/migrations/acuranzo_1254.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #124 - Cleanup Old Mail Events |
| [1255](/elements/002-helium/acuranzo/migrations/acuranzo_1255.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #125 - Cleanup Old Mail Attempts |
| [1256](/elements/002-helium/acuranzo/migrations/acuranzo_1256.lua) | queries | 1.0.0 | 2026-07-07 | 4 | ✗ | QueryRef #126 - Cleanup Old OTP Codes |
| [1257](/elements/002-helium/acuranzo/migrations/acuranzo_1257.lua) | roles | 1.0.0 | 2026-07-08 | 4 | ✗ | Create Mail Relay send role |
| [1258](/elements/002-helium/acuranzo/migrations/acuranzo_1258.lua) | accounts | 1.0.0 | 2026-07-08 | 9 | ✗ | Create Mail Relay mailadmin user with mail_send role |
| [1259](/elements/002-helium/acuranzo/migrations/acuranzo_1259.lua) | mail_templates | 1.0.0 | 2026-07-08 | 4 | ✗ | Seed the mail.test template |
| [1260](/elements/002-helium/acuranzo/migrations/acuranzo_1260.lua) | queries | 1.0.0 | 2026-07-08 | 4 | ✗ | QueryRef #127 - Get Role By Name |
| [1261](/elements/002-helium/acuranzo/migrations/acuranzo_1261.lua) | mail_templates | 1.0.0 | 2026-07-10 | 4 | ✗ | Seed the auth.otp_code template |
| [1262](/elements/002-helium/acuranzo/migrations/acuranzo_1262.lua) | queries | 1.0.0 | 2026-07-10 | 4 | ✗ | QueryRef #128 - Mark OTP Max Attempts Exceeded |
| [1263](/elements/002-helium/acuranzo/migrations/acuranzo_1263.lua) | queries | 1.0.1 | 2026-07-13 | 4 | ✗ | QueryRef #129 - Insert Script for the Hydrogen Scripting Subsystem (Scripting Manager CRUD) |
| [1264](/elements/002-helium/acuranzo/migrations/acuranzo_1264.lua) | queries | 1.0.0 | 2026-07-13 | 4 | ✗ | QueryRef #130 - Update Script for the Hydrogen Scripting Subsystem (Scripting Manager CRUD) |
| [1265](/elements/002-helium/acuranzo/migrations/acuranzo_1265.lua) | queries | 1.0.0 | 2026-07-13 | 4 | ✗ | QueryRef #131 - Delete Script for the Hydrogen Scripting Subsystem (Scripting Manager CRUD) |
| [1266](/elements/002-helium/acuranzo/migrations/acuranzo_1266.lua) | oauth_clients | 1.0.0 | 2026-07-23 | 7 | ✓ | Creates the oauth_clients table (OIDC IdP Phase 4) |
| [1267](/elements/002-helium/acuranzo/migrations/acuranzo_1267.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #132 - Get OAuth Client by client_id (OIDC IdP) |
| [1268](/elements/002-helium/acuranzo/migrations/acuranzo_1268.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #133 - Insert OAuth Client (OIDC IdP) |
| [1269](/elements/002-helium/acuranzo/migrations/acuranzo_1269.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #134 - Soft-disable OAuth Client (OIDC IdP) |
| [1270](/elements/002-helium/acuranzo/migrations/acuranzo_1270.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #135 - List Active OAuth Clients (OIDC IdP) |
| [1271](/elements/002-helium/acuranzo/migrations/acuranzo_1271.lua) | oauth_authorization_codes | 1.0.0 | 2026-07-23 | 8 | ✓ | Creates oauth_authorization_codes (OIDC IdP Phase 6) |
| [1272](/elements/002-helium/acuranzo/migrations/acuranzo_1272.lua) | oauth_refresh_tokens | 1.0.0 | 2026-07-23 | 9 | ✓ | Creates oauth_refresh_tokens (OIDC IdP Phase 6) |
| [1273](/elements/002-helium/acuranzo/migrations/acuranzo_1273.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #136 - Insert OAuth Authorization Code (OIDC IdP) |
| [1274](/elements/002-helium/acuranzo/migrations/acuranzo_1274.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #137 - Get OAuth Authorization Code (OIDC IdP) |
| [1275](/elements/002-helium/acuranzo/migrations/acuranzo_1275.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #138 - Consume OAuth Authorization Code (OIDC IdP) |
| [1276](/elements/002-helium/acuranzo/migrations/acuranzo_1276.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #139 - Insert OAuth Refresh Token (OIDC IdP) |
| [1277](/elements/002-helium/acuranzo/migrations/acuranzo_1277.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #140 - Get OAuth Refresh Token (OIDC IdP) |
| [1278](/elements/002-helium/acuranzo/migrations/acuranzo_1278.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #141 - Revoke OAuth Refresh Token (OIDC IdP) |
| [1279](/elements/002-helium/acuranzo/migrations/acuranzo_1279.lua) | queries | 1.0.0 | 2026-07-23 | 4 | ✗ | QueryRef #142 - Revoke OAuth Refresh Token Family (OIDC IdP) |
| [1280](/elements/002-helium/acuranzo/migrations/acuranzo_1280.lua) | mail_templates | 1.0.0 | 2026-07-28 | 4 | ✗ | Seed system mail templates (server_started, databases_ready, server_stopped) |
| [1281](/elements/002-helium/acuranzo/migrations/acuranzo_1281.lua) | scripts | 1.0.0 | 2026-07-28 | 4 | ✗ | Seed Mail.Events.* handler scripts for system mail events |
| [1282](/elements/002-helium/acuranzo/migrations/acuranzo_1282.lua) | mail_templates | 1.0.0 | 2026-07-28 | 4 | ✗ | Fix system event templates: COUNT/SUMMARY use macro defaults for debounce |
| [1284](/elements/002-helium/acuranzo/migrations/acuranzo_1284.lua) | user_registration_meta | 1.0.1 | 2026-08-08 | 6 | ✓ | Creates the user_registration_meta table (Band F Phase 29) |
| [1285](/elements/002-helium/acuranzo/migrations/acuranzo_1285.lua) | queries | 1.0.0 | 2026-08-08 | 4 | ✗ | QueryRef #143 - OIDC RP: Insert User Registration Meta (Phase 29) |
| [1289](/elements/002-helium/acuranzo/migrations/acuranzo_1289.lua) | scripts | 1.0.3 | 2026-08-09 | 5 | ✗ | Phase 30: Provision.EnsureCanvasUser Lua + Orchestrator poll driver |
| [1296](/elements/002-helium/acuranzo/migrations/acuranzo_1296.lua) | scripts | 1.0.0 | 2026-08-08 | 4 | ✗ | LUA_CLIENT Phase 6: seed Api.Echo fixture for conduit script invoke |
| [1297](/elements/002-helium/acuranzo/migrations/acuranzo_1297.lua) | scripts | 1.0.1 | 2026-08-09 | 7 | ✗ | LUA_CLIENT Phase 7: scripts.invokable allowlist column + Api.Echo=true |
| [1298](/elements/002-helium/acuranzo/migrations/acuranzo_1298.lua) | queries | 1.0.0 | 2026-08-08 | 4 | ✗ | QueryRef #149 - Get Invokable Script by Group/Name (LUA_CLIENT Phase 7) |
| [1299](/elements/002-helium/acuranzo/migrations/acuranzo_1299.lua) | scripts | 1.0.0 | 2026-08-09 | 4 | ✗ | Fix Orchestrator scripts schema + tick/shutdown markers (follow-up to mig 1289) |
| [1343](/elements/002-helium/acuranzo/migrations/acuranzo_1343.lua) | scripts | 1.0.0 | 2026-08-21 | 4 | ✗ | PRIORITIZE 2.1: replace Orchestrators.Orchestrator |
| [1364](/elements/002-helium/acuranzo/migrations/acuranzo_1364.lua) | scripts | 1.0.0 | 2026-08-24 | 4 | ✗ | OOM fix: patch Orchestrators.Orchestrator to call H.scoreboard.prune_terminal() each tick |
| [1365](/elements/002-helium/acuranzo/migrations/acuranzo_1365.lua) | scripts | 1.0.0 | 2026-08-26 | 12 | ✗ | MCP Phase 8: scripts.mcp_access allowlist + mcp_schema / mcp_annotations |
| [1366](/elements/002-helium/acuranzo/migrations/acuranzo_1366.lua) | queries | 1.0.0 | 2026-08-26 | 4 | ✗ | QueryRef #152 - List MCP Scripts (MCP Phase 8) |
| [1367](/elements/002-helium/acuranzo/migrations/acuranzo_1367.lua) | queries | 1.0.0 | 2026-08-26 | 4 | ✗ | QueryRef #153 - Get MCP Script by Group/Name (MCP Phase 8) |
| [1368](/elements/002-helium/acuranzo/migrations/acuranzo_1368.lua) | scripts | 1.0.0 | 2026-08-26 | 4 | ✗ | MCP Phase 10: seed Mcp.Helpers (content-block / tool_error shapes) |
| [1369](/elements/002-helium/acuranzo/migrations/acuranzo_1369.lua) | scripts | 1.0.0 | 2026-08-26 | 4 | ✗ | MCP Phase 10: seed Mcp.Server protocol script |
| [1370](/elements/002-helium/acuranzo/migrations/acuranzo_1370.lua) | scripts | 1.0.0 | 2026-08-26 | 4 | ✗ | MCP Phase 10: seed Mcp.Echo fixture tool |
| [1371](/elements/002-helium/acuranzo/migrations/acuranzo_1371.lua) | scripts | 1.0.0 | 2026-08-26 | 4 | ✗ | MCP Phase 10: seed Mcp.EchoStrict (tool-level isError on bad args) |
| [1372](/elements/002-helium/acuranzo/migrations/acuranzo_1372.lua) | scripts | 1.0.0 | 2026-08-26 | 4 | ✗ | MCP Phase 10: seed Mcp.Sleep (timeout / cancel fixture) |
| [1373](/elements/002-helium/acuranzo/migrations/acuranzo_1373.lua) | scripts | 1.0.0 | 2026-08-27 | 4 | ✗ | MCP Phase 15: extend Mcp.Server with resources and prompts |
| [1374](/elements/002-helium/acuranzo/migrations/acuranzo_1374.lua) | scripts | 1.0.0 | 2026-08-27 | 4 | ✗ | MCP Phase 15: seed Mcp.Info fixture resource |
| [1375](/elements/002-helium/acuranzo/migrations/acuranzo_1375.lua) | scripts | 1.0.0 | 2026-08-27 | 4 | ✗ | MCP Phase 15: seed Mcp.Intro fixture prompt |
| [1376](/elements/002-helium/acuranzo/migrations/acuranzo_1376.lua) | scripts | 1.0.0 | 2026-09-02 | 4 | ✗ | MCP Phase 14: seed System.Info (MCP tool calling H.system.info) |
| [1377](/elements/002-helium/acuranzo/migrations/acuranzo_1377.lua) | queries | 1.0.1 | 2026-09-06 | 4 | ✗ | QueryRef #154 - Atomic Claim Next Pending Mail Queue Row |
| [1378](/elements/002-helium/acuranzo/migrations/acuranzo_1378.lua) | lookups | 1.0.1 | 2026-09-16 | 4 | ✗ | Additions to Lookup 042 - Modules (keys 33-35) |
| [1379](/elements/002-helium/acuranzo/migrations/acuranzo_1379.lua) | lookups | 1.0.0 | 2026-09-09 | 4 | ✗ | Addition to Lookup 048 - Module Groups (Learning) |
| [1380](/elements/002-helium/acuranzo/migrations/acuranzo_1380.lua) | roles | 1.0.1 | 2026-09-16 | 4 | ✗ | Seed staff/admin roles (role_id 2 and 3) |
| [1381](/elements/002-helium/acuranzo/migrations/acuranzo_1381.lua) | queries | 1.0.1 | 2026-09-16 | 4 | ✗ | QueryRef #155 - Get Role Name By ID |
| [1382](/elements/002-helium/acuranzo/migrations/acuranzo_1382.lua) | lookups | 1.0.1 | 2026-09-16 | 8 | ✗ | Retarget Lookup 037 from Role Status to Role Origin |
| [1383](/elements/002-helium/acuranzo/migrations/acuranzo_1383.lua) | lookups | 1.0.0 | 2026-09-16 | 4 | ✗ | Addition to Lookup 030 - Query Dialect (key 6 Firebase) |
| [1384](/elements/002-helium/acuranzo/migrations/acuranzo_1384.lua) | lookups | 1.0.0 | 2026-09-18 | 4 | ✗ | UPDATE Lookup 030 - Query Dialect (key 6 Firebase → Firebird) |
| [1385](/elements/002-helium/acuranzo/migrations/acuranzo_1385.lua) | queries | 1.0.0 | 2026-10-01 | 4 | ✗ | QueryRef #154 claim: derived pick so MySQL and SQL Server accept it |
| [1386](/elements/002-helium/acuranzo/migrations/acuranzo_1386.lua) | queries | 1.0.1 | 2026-10-14 | 4 | ✗ | QueryRef #156 - Transaction Block Smoke |
| [1387](/elements/002-helium/acuranzo/migrations/acuranzo_1387.lua) | queries | 1.0.1 | 2026-10-14 | 4 | ✗ | QueryRef #157 - Transaction Block Stress |
| [1388](/elements/002-helium/acuranzo/migrations/acuranzo_1388.lua) | queries | 1.0.1 | 2026-10-14 | 4 | ✗ | QueryRef #158 - Transaction Fixture Cleanup |
| [1389](/elements/002-helium/acuranzo/migrations/acuranzo_1389.lua) | queries | 1.0.0 | 2026-10-16 | 4 | ✗ | QueryRef #087 add invokable to Get Script by Group/Name |
| [1390](/elements/002-helium/acuranzo/migrations/acuranzo_1390.lua) | queries | 1.0.0 | 2026-10-16 | 4 | ✗ | QueryRef #089 add invokable to List All Scripts |
| [1391](/elements/002-helium/acuranzo/migrations/acuranzo_1391.lua) | queries | 1.0.0 | 2026-10-16 | 4 | ✗ | QueryRef #090 add invokable to Search Scripts |
| [1392](/elements/002-helium/acuranzo/migrations/acuranzo_1392.lua) | queries | 1.0.0 | 2026-10-16 | 4 | ✗ | QueryRef #129 add invokable to Insert Script |
| [1393](/elements/002-helium/acuranzo/migrations/acuranzo_1393.lua) | queries | 1.0.0 | 2026-10-16 | 4 | ✗ | QueryRef #130 add invokable to Update Script |
| [1394](/elements/002-helium/acuranzo/migrations/acuranzo_1394.lua) | lookups | 1.0.0 | 2026-10-16 | 4 | ✗ | Lookup 059 key 13 scripts/script-manager tableDef |
| [1395](/elements/002-helium/acuranzo/migrations/acuranzo_1395.lua) | queries | 1.0.0 | 2026-10-22 | 4 | ✗ | QueryRef #130 store a blank schedule and blank run times as NULL |
| [1396](/elements/002-helium/acuranzo/migrations/acuranzo_1396.lua) | queries | 1.0.0 | 2026-10-22 | 4 | ✗ | QueryRef #129 store a blank schedule and blank run times as NULL |
| [1397](/elements/002-helium/acuranzo/migrations/acuranzo_1397.lua) | lookups | 1.0.0 | 2026-10-22 | 4 | ✗ | Lookup 059 key 14 courses/course-manager tableDef |
| [1398](/elements/002-helium/acuranzo/migrations/acuranzo_1398.lua) | lookups | 1.0.0 | 2026-10-22 | 4 | ✗ | Lookup 059 key 14 default columns are Code and Title |
| [1399](/elements/002-helium/acuranzo/migrations/acuranzo_1399.lua) | lookups | 1.0.0 | 2026-10-23 | 4 | ✗ | Lookup 059 key 15 courses/course-builder tableDef |
| [1400](/elements/002-helium/acuranzo/migrations/acuranzo_1400.lua) | lookups | 1.0.0 | 2026-10-23 | 4 | ✗ | Lookup 059 key 15 uses QueryRef 4515 and shows the manage block |
| [1401](/elements/002-helium/acuranzo/migrations/acuranzo_1401.lua) | scripts | 1.0.0 | 2026-10-23 | 4 | ✗ | Orchestrator submits Build.ReceiveSuggested when a row is waiting |
| [1402](/elements/002-helium/acuranzo/migrations/acuranzo_1402.lua) | lookups | 1.0.0 | 2026-10-27 | 4 | ✗ | Lookup 060 key 0 Profile Sections: add page indices |
| [1403](/elements/002-helium/acuranzo/migrations/acuranzo_1403.lua) | lookups | 1.0.0 | 2026-10-27 | 4 | ✗ | Lookup 059 key 4 profile-manager/user-options tableDef |
| [1404](/elements/002-helium/acuranzo/migrations/acuranzo_1404.lua) | lookups | 1.0.0 | 2026-10-27 | 4 | ✗ | UPDATE Lookup 059 key 4 (profile-manager/user-options): groupable + icon minWidth |
| [1405](/elements/002-helium/acuranzo/migrations/acuranzo_1405.lua) | queries | 1.0.0 | 2026-10-27 | 4 | ✗ | QueryRef #075 - Create Account Settings (fix VALUES parentheses) |
| [1406](/elements/002-helium/acuranzo/migrations/acuranzo_1406.lua) | queries | 1.0.0 | 2026-10-27 | 4 | ✗ | QueryRef #159 - Get Login History |
| [1407](/elements/002-helium/acuranzo/migrations/acuranzo_1407.lua) | queries | 1.0.0 | 2026-10-27 | 4 | ✗ | QueryRef #160 - Get Login History Summary |
| [1408](/elements/002-helium/acuranzo/migrations/acuranzo_1408.lua) | lookups | 1.0.0 | 2026-10-27 | 4 | ✗ | Lookup 059 key 17 profile-manager/login-history tableDef |
| [1409](/elements/002-helium/acuranzo/migrations/acuranzo_1409.lua) | lookups | 1.0.0 | 2026-10-27 | 4 | ✗ | Lookup 059 key 16 profile-manager/luxon-tokens tableDef |
| [1410](/elements/002-helium/acuranzo/migrations/acuranzo_1410.lua) | queries | 1.0.0 | 2026-10-28 | 24 | ✗ | Login GeoIP: tokens/actions geo_city, geo_region, geo_country |
| [1411](/elements/002-helium/acuranzo/migrations/acuranzo_1411.lua) | queries | 1.0.1 | 2026-10-29 | 8 | ✗ | Login History: soft-expire JWT (QR 019), logout audit (QR 161 type 5), |
| [1412](/elements/002-helium/acuranzo/migrations/acuranzo_1412.lua) | lookups | 1.0.0 | 2026-10-28 | 4 | ✗ | UPDATE Lookup 059 key 17 (profile-manager/login-history): Duration as HH:MM:SS.zzz |
| [1413](/elements/002-helium/acuranzo/migrations/acuranzo_1413.lua) | lookups | 1.0.0 | 2026-10-30 | 6 | ✗ | Lookup 069 - AEM Property |
| [1414](/elements/002-helium/acuranzo/migrations/acuranzo_1414.lua) | lookups | 1.0.0 | 2026-10-30 | 9 | ✗ | Lookup 070 - AEM Channel |
| [1415](/elements/002-helium/acuranzo/migrations/acuranzo_1415.lua) | lookups | 1.0.0 | 2026-10-30 | 8 | ✗ | Lookup 071 - AEM Kind |
| [1416](/elements/002-helium/acuranzo/migrations/acuranzo_1416.lua) | lookups | 1.0.0 | 2026-10-30 | 26 | ✗ | Lookup 072 - AEM Metric |
| [1417](/elements/002-helium/acuranzo/migrations/acuranzo_1417.lua) | lookups | 1.0.0 | 2026-10-30 | 12 | ✗ | Lookup 073 - AEM Source |
| [1418](/elements/002-helium/acuranzo/migrations/acuranzo_1418.lua) | aem_observations | 1.0.0 | 2026-10-30 | 7 | ✓ | Creates the aem_observations table for Audience and Engagement Metrics |
| [1419](/elements/002-helium/acuranzo/migrations/acuranzo_1419.lua) | queries | 1.0.0 | 2026-10-30 | 4 | ✗ | QueryRef #162 - AEM Insert Counter |
| [1420](/elements/002-helium/acuranzo/migrations/acuranzo_1420.lua) | queries | 1.0.0 | 2026-10-30 | 4 | ✗ | QueryRef #163 - AEM Insert Gauge |
| [1421](/elements/002-helium/acuranzo/migrations/acuranzo_1421.lua) | queries | 1.0.0 | 2026-10-30 | 4 | ✗ | QueryRef #164 - AEM Insert Event |
| [1422](/elements/002-helium/acuranzo/migrations/acuranzo_1422.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #165 - List Reports |
| [1423](/elements/002-helium/acuranzo/migrations/acuranzo_1423.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #166 - Search Reports |
| [1424](/elements/002-helium/acuranzo/migrations/acuranzo_1424.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #167 - Get Report |
| [1425](/elements/002-helium/acuranzo/migrations/acuranzo_1425.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #168 - Insert Report Revision |
| [1426](/elements/002-helium/acuranzo/migrations/acuranzo_1426.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #169 - Get Document Image |
| [1427](/elements/002-helium/acuranzo/migrations/acuranzo_1427.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #170 - Delete Report |
| [1428](/elements/002-helium/acuranzo/migrations/acuranzo_1428.lua) | reports | 1.0.0 | 2026-10-31 | 6 | ✗ | reports.category |
| [1429](/elements/002-helium/acuranzo/migrations/acuranzo_1429.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #165 include reports.category |
| [1430](/elements/002-helium/acuranzo/migrations/acuranzo_1430.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #166 include reports.category |
| [1431](/elements/002-helium/acuranzo/migrations/acuranzo_1431.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #167 include reports.category |
| [1432](/elements/002-helium/acuranzo/migrations/acuranzo_1432.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #168 store reports.category |
| [1433](/elements/002-helium/acuranzo/migrations/acuranzo_1433.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #168 store the signed-in account on a new revision |
| [1434](/elements/002-helium/acuranzo/migrations/acuranzo_1434.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #171 - List Report Revisions |
| [1435](/elements/002-helium/acuranzo/migrations/acuranzo_1435.lua) | queries | 1.0.0 | 2026-10-31 | 4 | ✗ | QueryRef #172 - Delete Newer Report Revisions |
| [1436](/elements/002-helium/acuranzo/migrations/acuranzo_1436.lua) | lookups | 1.0.0 | 2026-11-02 | 32 | ✗ | Lookup 053 (Report Object Types) repair for Reporting Phase 11 |
| [1437](/elements/002-helium/acuranzo/migrations/acuranzo_1437.lua) | lookups | 1.0.0 | 2026-11-02 | 8 | ✗ | Lookup 054 (Report Object Attributes) fonts for Reporting Phase 12 |
| [1438](/elements/002-helium/acuranzo/migrations/acuranzo_1438.lua) | lookups | 1.0.0 | 2026-11-02 | 6 | ✗ | Lookup 057 (Report Page Sizes) for Reporting Phase 13 |
| [1439](/elements/002-helium/acuranzo/migrations/acuranzo_1439.lua) | lookups | 1.0.0 | 2026-11-02 | 13 | ✗ | Lookup 074 (Report Palette Groups) for Reporting Phase 13b |
| [1440](/elements/002-helium/acuranzo/migrations/acuranzo_1440.lua) | lookups | 1.0.0 | 2026-11-02 | 14 | ✗ | Lookup 075 (Report Attribute Sections) for Reporting Phase 13b |
| [1441](/elements/002-helium/acuranzo/migrations/acuranzo_1441.lua) | lookups | 1.0.0 | 2026-11-02 | 84 | ✗ | Lookup 054 (Report Object Attributes) sections for Reporting Phase 13b |
| [1442](/elements/002-helium/acuranzo/migrations/acuranzo_1442.lua) | lookups | 1.0.0 | 2026-11-03 | 38 | ✗ | Lookup 054 Color editors and lookup 053 key 24 cleanup (Reporting, after Phase 14b) |
| [1443](/elements/002-helium/acuranzo/migrations/acuranzo_1443.lua) | queries | 1.0.0 | 2026-11-03 | 4 | ✗ | QueryRef #165 include the audit columns |
| [1444](/elements/002-helium/acuranzo/migrations/acuranzo_1444.lua) | scripts | 1.0.0 | 2026-11-03 | 4 | ✗ | Reporting Phase 19: seed Reports.Render (compose skeleton) |
| [1445](/elements/002-helium/acuranzo/migrations/acuranzo_1445.lua) | scripts | 1.0.0 | 2026-11-03 | 4 | ✗ | Reports.Render compose applies value format masks (Reporting Phase 20) |
| [1446](/elements/002-helium/acuranzo/migrations/acuranzo_1446.lua) | lookups | 1.0.0 | 2026-11-03 | 8 | ✗ | Lookup 076 (Report Datasource Kinds) for Reporting Phase 19b |
| [1447](/elements/002-helium/acuranzo/migrations/acuranzo_1447.lua) | queries | 1.0.0 | 2026-11-03 | 4 | ✗ | QueryRef #173 - List Reporting Queries (Reporting Phase 28) |
| [1448](/elements/002-helium/acuranzo/migrations/acuranzo_1448.lua) | queries | 1.0.1 | 2026-11-03 | 4 | ✗ | QueryRef #174 - Reporting Demo (Reporting Phase 28) |
| [1449](/elements/002-helium/acuranzo/migrations/acuranzo_1449.lua) | scripts | 1.0.0 | 2026-11-03 | 4 | ✗ | Reports.Render compose prints Parameter items (Reporting Phase 28.3) |
| [1450](/elements/002-helium/acuranzo/migrations/acuranzo_1450.lua) | scripts | 1.0.0 | 2026-11-03 | 4 | ✗ | Reports.Render compose pages on fixed band heights (Reporting Phase 21) |
| [1451](/elements/002-helium/acuranzo/migrations/acuranzo_1451.lua) | scripts | 1.0.0 | 2026-11-03 | 4 | ✗ | Reports.Render System datetime and System user (Reporting Phase 22) |
| [1452](/elements/002-helium/acuranzo/migrations/acuranzo_1452.lua) | scripts | 1.0.0 | 2026-11-03 | 6 | ✗ | Seed luatz and resolve IANA zones in Reports.Render (Reporting Phase 22a) |
| [1453](/elements/002-helium/acuranzo/migrations/acuranzo_1453.lua) | scripts | 1.0.0 | 2026-11-03 | 13 | ✗ | Reports.Render Luxon masks and Lookup 077 Report Datetime Format Presets (Reporting Phase 22b) |
| [1454](/elements/002-helium/acuranzo/migrations/acuranzo_1454.lua) | scripts | 1.0.0 | 2026-11-03 | 6 | ✗ | Reports.Render page number, page count and page label (Reporting Phase 23) |
| [1455](/elements/002-helium/acuranzo/migrations/acuranzo_1455.lua) | scripts | 1.0.0 | 2026-11-04 | 4 | ✗ | Reports.Render stage=html (Reporting Phase 24) |
| [1456](/elements/002-helium/acuranzo/migrations/acuranzo_1456.lua) | scripts | 1.0.0 | 2026-11-04 | 4 | ✗ | Reports.Render loads a stored report by id (Reporting Phase 27) |
| [1457](/elements/002-helium/acuranzo/migrations/acuranzo_1457.lua) | scripts | 1.0.0 | 2026-11-04 | 4 | ✗ | Reports.Render runs a query datasource (Reporting Phase 29) |
| [1458](/elements/002-helium/acuranzo/migrations/acuranzo_1458.lua) | scripts | 1.0.0 | 2026-11-04 | 4 | ✗ | Reports.Render reduces count, filled, unique, and sum (Reporting Phase 38) |
| [1459](/elements/002-helium/acuranzo/migrations/acuranzo_1459.lua) | scripts | 1.0.0 | 2026-11-04 | 4 | ✗ | Reports.Render page totals (Reporting Phase 39) |
| [1460](/elements/002-helium/acuranzo/migrations/acuranzo_1460.lua) | lookups | 1.0.3 | 2026-11-09 | 32 | ✗ | Lookup 078 (Report Shape Kinds) and shape attributes (Reporting Phase 44a) |
| [1461](/elements/002-helium/acuranzo/migrations/acuranzo_1461.lua) | scripts | 1.0.1 | 2026-11-09 | 4 | ✗ | zint.Svg invokable wrapper (Reporting Phase 54) |
| [1462](/elements/002-helium/acuranzo/migrations/acuranzo_1462.lua) | lookups | 1.0.1 | 2026-11-09 | 16 | ✗ | Lookup 079 (Report Barcode Symbologies) (Reporting Phase 54) |
| [1463](/elements/002-helium/acuranzo/migrations/acuranzo_1463.lua) | lookups | 1.0.1 | 2026-11-09 | 4 | ✗ | Field Barcode datasource (Reporting Phase 54) |
| [1464](/elements/002-helium/acuranzo/migrations/acuranzo_1464.lua) | lookups | 1.0.1 | 2026-11-09 | 14 | ✗ | Field item datasource lists (Reporting) |
| [1465](/elements/002-helium/acuranzo/migrations/acuranzo_1465.lua) | lookups | 1.0.1 | 2026-11-09 | 7 | ✗ | Barcode property sections (Reporting) |
| [1466](/elements/002-helium/acuranzo/migrations/acuranzo_1466.lua) | lookups | 1.0.2 | 2026-11-09 | 28 | ✗ | Report barcode symbologies (Reporting) |
| [1467](/elements/002-helium/acuranzo/migrations/acuranzo_1467.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Core (Reporting) |
| [1468](/elements/002-helium/acuranzo/migrations/acuranzo_1468.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Format (Reporting) |
| [1469](/elements/002-helium/acuranzo/migrations/acuranzo_1469.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Layout (Reporting) |
| [1470](/elements/002-helium/acuranzo/migrations/acuranzo_1470.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Data (Reporting) |
| [1471](/elements/002-helium/acuranzo/migrations/acuranzo_1471.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Items (Reporting) |
| [1472](/elements/002-helium/acuranzo/migrations/acuranzo_1472.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Paging (Reporting) |
| [1473](/elements/002-helium/acuranzo/migrations/acuranzo_1473.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Zone (Reporting) |
| [1474](/elements/002-helium/acuranzo/migrations/acuranzo_1474.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Aggregate (Reporting) |
| [1475](/elements/002-helium/acuranzo/migrations/acuranzo_1475.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Shapes (Reporting) |
| [1476](/elements/002-helium/acuranzo/migrations/acuranzo_1476.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Images (Reporting) |
| [1477](/elements/002-helium/acuranzo/migrations/acuranzo_1477.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Barcode (Reporting) |
| [1478](/elements/002-helium/acuranzo/migrations/acuranzo_1478.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Html (Reporting) |
| [1479](/elements/002-helium/acuranzo/migrations/acuranzo_1479.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render loader and stage dispatch (Reporting) |
| [1480](/elements/002-helium/acuranzo/migrations/acuranzo_1480.lua) | lookups | 1.0.0 | 2026-11-09 | 12 | ✗ | Report property lists for shape fill and static items (Reporting) |
| [1481](/elements/002-helium/acuranzo/migrations/acuranzo_1481.lua) | lookups | 1.0.0 | 2026-11-09 | 106 | ✗ | Report Units, Background, Overflow lookups (Reporting Phase 75) |
| [1482](/elements/002-helium/acuranzo/migrations/acuranzo_1482.lua) | scripts | 1.0.1 | 2026-11-09 | 4 | ✗ | Reports.Render.Items (Reporting) |
| [1483](/elements/002-helium/acuranzo/migrations/acuranzo_1483.lua) | scripts | 1.0.1 | 2026-11-09 | 4 | ✗ | Reports.Render.Html (Reporting) |
| [1484](/elements/002-helium/acuranzo/migrations/acuranzo_1484.lua) | scripts | 1.0.1 | 2026-11-09 | 4 | ✗ | Reports.Render.Shapes (Reporting) |
| [1485](/elements/002-helium/acuranzo/migrations/acuranzo_1485.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.RewriteBackgroundColor — Phase 77 one-shot shape backgroundColor rewrite |
| [1486](/elements/002-helium/acuranzo/migrations/acuranzo_1486.lua) | lookups | 1.0.0 | 2026-11-09 | 6 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 1/15 |
| [1487](/elements/002-helium/acuranzo/migrations/acuranzo_1487.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 2/15 |
| [1488](/elements/002-helium/acuranzo/migrations/acuranzo_1488.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 3/15 |
| [1489](/elements/002-helium/acuranzo/migrations/acuranzo_1489.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 4/15 |
| [1490](/elements/002-helium/acuranzo/migrations/acuranzo_1490.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 5/15 |
| [1491](/elements/002-helium/acuranzo/migrations/acuranzo_1491.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 6/15 |
| [1492](/elements/002-helium/acuranzo/migrations/acuranzo_1492.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 7/15 |
| [1493](/elements/002-helium/acuranzo/migrations/acuranzo_1493.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 8/15 |
| [1494](/elements/002-helium/acuranzo/migrations/acuranzo_1494.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 9/15 |
| [1495](/elements/002-helium/acuranzo/migrations/acuranzo_1495.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 10/15 |
| [1496](/elements/002-helium/acuranzo/migrations/acuranzo_1496.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 11/15 |
| [1497](/elements/002-helium/acuranzo/migrations/acuranzo_1497.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 12/15 |
| [1498](/elements/002-helium/acuranzo/migrations/acuranzo_1498.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 13/15 |
| [1499](/elements/002-helium/acuranzo/migrations/acuranzo_1499.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 14/15 |
| [1500](/elements/002-helium/acuranzo/migrations/acuranzo_1500.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 080 Named Colours (Reporting Phase 77) batch 15/15 |
| [1501](/elements/002-helium/acuranzo/migrations/acuranzo_1501.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Items (Reporting) |
| [1502](/elements/002-helium/acuranzo/migrations/acuranzo_1502.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Html (Reporting) |
| [1503](/elements/002-helium/acuranzo/migrations/acuranzo_1503.lua) | lookups | 1.0.0 | 2026-11-09 | 4 | ✗ | Lookup 054 key 4 Label: Align → H. Align (Phase 78) |
| [1504](/elements/002-helium/acuranzo/migrations/acuranzo_1504.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Metrics (Reporting) |
| [1505](/elements/002-helium/acuranzo/migrations/acuranzo_1505.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Layout (Reporting) |
| [1506](/elements/002-helium/acuranzo/migrations/acuranzo_1506.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Paging (Reporting) |
| [1507](/elements/002-helium/acuranzo/migrations/acuranzo_1507.lua) | scripts | 1.1.0 | 2026-11-27 | 7 | ✗ | scripts.options JSON (sandbox + limits) for Hydrogen scripting |
| [1508](/elements/002-helium/acuranzo/migrations/acuranzo_1508.lua) | queries | 1.0.0 | 2026-11-09 | 4 | ✗ | QueryRef #087 add options column |
| [1509](/elements/002-helium/acuranzo/migrations/acuranzo_1509.lua) | queries | 1.0.0 | 2026-11-09 | 4 | ✗ | QueryRef #149 add options column |
| [1510](/elements/002-helium/acuranzo/migrations/acuranzo_1510.lua) | queries | 1.0.0 | 2026-11-09 | 4 | ✗ | QueryRef #153 add options column |
| [1511](/elements/002-helium/acuranzo/migrations/acuranzo_1511.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render: enable sandbox.io via scripts.options |
| [1512](/elements/002-helium/acuranzo/migrations/acuranzo_1512.lua) | lookups | 1.0.0 | 2026-11-09 | 53 | ✗ | Lookup Overflow Fit + Min/Max Font Size (Reporting Phase 80) |
| [1513](/elements/002-helium/acuranzo/migrations/acuranzo_1513.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Layout (Reporting) |
| [1514](/elements/002-helium/acuranzo/migrations/acuranzo_1514.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Paging (Reporting) |
| [1515](/elements/002-helium/acuranzo/migrations/acuranzo_1515.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Layout (Reporting) |
| [1516](/elements/002-helium/acuranzo/migrations/acuranzo_1516.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Paging (Reporting) |
| [1517](/elements/002-helium/acuranzo/migrations/acuranzo_1517.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Html (Reporting) |
| [1518](/elements/002-helium/acuranzo/migrations/acuranzo_1518.lua) | scripts | 1.0.0 | 2026-11-09 | 4 | ✗ | Reports.Render.Shapes (Reporting) |
| [1519](/elements/002-helium/acuranzo/migrations/acuranzo_1519.lua) | lookups | 1.0.0 | 2026-11-30 | 4 | ✗ | Lookup 060 key 0 Profile Sections: Zoom Levels |
| [1520](/elements/002-helium/acuranzo/migrations/acuranzo_1520.lua) | access_tokens | 1.0.1 | 2026-12-01 | 6 | ✓ | Creates the access_tokens table |
| [1521](/elements/002-helium/acuranzo/migrations/acuranzo_1521.lua) | queries | 1.0.0 | 2026-12-01 | 4 | ✗ | QueryRef #175 - List Access Tokens |
| [1522](/elements/002-helium/acuranzo/migrations/acuranzo_1522.lua) | queries | 1.0.0 | 2026-12-01 | 4 | ✗ | QueryRef #176 - Insert Access Token |
| [1523](/elements/002-helium/acuranzo/migrations/acuranzo_1523.lua) | queries | 1.0.0 | 2026-12-01 | 4 | ✗ | QueryRef #177 - Revoke Access Token |
| [1524](/elements/002-helium/acuranzo/migrations/acuranzo_1524.lua) | queries | 1.0.0 | 2026-12-01 | 4 | ✗ | QueryRef #178 - Lookup Access Token |
| [1525](/elements/002-helium/acuranzo/migrations/acuranzo_1525.lua) | queries | 1.0.0 | 2026-12-01 | 4 | ✗ | QueryRef #179 - Touch Access Token |
| [1526](/elements/002-helium/acuranzo/migrations/acuranzo_1526.lua) | queries | 1.0.0 | 2026-12-01 | 4 | ✗ | QueryRef #180 - Get Access Token Session |
| [1527](/elements/002-helium/acuranzo/migrations/acuranzo_1527.lua) | queries | 1.0.0 | 2026-12-11 | 6 | ✗ | Set query_timeout 5000 ms to 30000 and QueryRef 157 to 60000 |
| [1528](/elements/002-helium/acuranzo/migrations/acuranzo_1528.lua) | blobs | 1.0.0 | 2026-12-12 | 6 | ✓ | Creates the blobs table |
| [1529](/elements/002-helium/acuranzo/migrations/acuranzo_1529.lua) | queries | 1.0.0 | 2026-12-12 | 4 | ✗ | QueryRef #181 - Register Blob |
| [1530](/elements/002-helium/acuranzo/migrations/acuranzo_1530.lua) | queries | 1.0.0 | 2026-12-12 | 4 | ✗ | QueryRef #182 - Get Blob |
| [1531](/elements/002-helium/acuranzo/migrations/acuranzo_1531.lua) | queries | 1.0.0 | 2026-12-12 | 4 | ✗ | QueryRef #183 - List Blobs |
| [1532](/elements/002-helium/acuranzo/migrations/acuranzo_1532.lua) | scripts | 1.0.0 | 2026-12-14 | 4 | ✗ | Mcp.Server reads result caps from params._hydrogen |
| [1533](/elements/002-helium/acuranzo/migrations/acuranzo_1533.lua) | scripts | 1.0.0 | 2026-12-17 | 4 | ✗ | Orchestrator tick and prune logs move from info to debug |
| [1534](/elements/002-helium/acuranzo/migrations/acuranzo_1534.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #184 - Get Session Claims |
| [1535](/elements/002-helium/acuranzo/migrations/acuranzo_1535.lua) | blob_cell_objects | 1.0.0 | 2026-12-29 | 6 | ✓ | Creates the blob_cell_objects table |
| [1536](/elements/002-helium/acuranzo/migrations/acuranzo_1536.lua) | blob_cell_locks | 1.0.0 | 2026-12-29 | 6 | ✓ | Creates the blob_cell_locks table |
| [1537](/elements/002-helium/acuranzo/migrations/acuranzo_1537.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #185 - Register Cell Blob |
| [1538](/elements/002-helium/acuranzo/migrations/acuranzo_1538.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #186 - Get Cell Blob |
| [1539](/elements/002-helium/acuranzo/migrations/acuranzo_1539.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #187 - List Cell Blobs |
| [1540](/elements/002-helium/acuranzo/migrations/acuranzo_1540.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #188 - Ensure Cell Lock |
| [1541](/elements/002-helium/acuranzo/migrations/acuranzo_1541.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #189 - Acquire Cell Lock |
| [1542](/elements/002-helium/acuranzo/migrations/acuranzo_1542.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #190 - Release Cell Lock |
| [1543](/elements/002-helium/acuranzo/migrations/acuranzo_1543.lua) | queries | 1.0.0 | 2026-12-29 | 4 | ✗ | QueryRef #191 - Read Cell Lock |
| [1544](/elements/002-helium/acuranzo/migrations/acuranzo_1544.lua) | oidc_rp_states | 1.0.0 | 2026-12-30 | 9 | ✓ | Creates the oidc_rp_states table |
| [1545](/elements/002-helium/acuranzo/migrations/acuranzo_1545.lua) | oidc_rp_handoffs | 1.0.0 | 2026-12-30 | 9 | ✓ | Creates the oidc_rp_handoffs table |
| [1546](/elements/002-helium/acuranzo/migrations/acuranzo_1546.lua) | oidc_rp_idp_tokens | 1.0.0 | 2026-12-30 | 9 | ✓ | Creates the oidc_rp_idp_tokens table |
| [1547](/elements/002-helium/acuranzo/migrations/acuranzo_1547.lua) | oidc_rp_logout_jtis | 1.0.0 | 2026-12-30 | 7 | ✓ | Creates the oidc_rp_logout_jtis table |
| [1548](/elements/002-helium/acuranzo/migrations/acuranzo_1548.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #192 - Insert OIDC RP State |
| [1549](/elements/002-helium/acuranzo/migrations/acuranzo_1549.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #193 - Consume OIDC RP State |
| [1550](/elements/002-helium/acuranzo/migrations/acuranzo_1550.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #194 - Sweep OIDC RP States |
| [1551](/elements/002-helium/acuranzo/migrations/acuranzo_1551.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #195 - Insert OIDC RP Handoff |
| [1552](/elements/002-helium/acuranzo/migrations/acuranzo_1552.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #196 - Consume OIDC RP Handoff |
| [1553](/elements/002-helium/acuranzo/migrations/acuranzo_1553.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #197 - Sweep OIDC RP Handoffs |
| [1554](/elements/002-helium/acuranzo/migrations/acuranzo_1554.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #198 - Upsert IdP Tokens |
| [1555](/elements/002-helium/acuranzo/migrations/acuranzo_1555.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #199 - Read IdP Tokens |
| [1556](/elements/002-helium/acuranzo/migrations/acuranzo_1556.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #200 - Claim IdP Token Refresh |
| [1557](/elements/002-helium/acuranzo/migrations/acuranzo_1557.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #201 - Commit IdP Token Refresh |
| [1558](/elements/002-helium/acuranzo/migrations/acuranzo_1558.lua) | queries | 1.1.0 | 2026-12-30 | 4 | ✗ | QueryRef #202 - Rekey IdP Tokens |
| [1559](/elements/002-helium/acuranzo/migrations/acuranzo_1559.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #203 - Delete IdP Tokens by JWT |
| [1560](/elements/002-helium/acuranzo/migrations/acuranzo_1560.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #204 - Delete IdP Tokens by Account |
| [1561](/elements/002-helium/acuranzo/migrations/acuranzo_1561.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #205 - Find JWTs by IdP SID |
| [1562](/elements/002-helium/acuranzo/migrations/acuranzo_1562.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #206 - Sweep IdP Tokens |
| [1563](/elements/002-helium/acuranzo/migrations/acuranzo_1563.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #207 - Record Logout JTI |
| [1564](/elements/002-helium/acuranzo/migrations/acuranzo_1564.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #208 - Sweep Logout JTIs |
| [1565](/elements/002-helium/acuranzo/migrations/acuranzo_1565.lua) | blob_upload_claims | 1.0.0 | 2026-12-30 | 7 | ✓ | Creates the blob_upload_claims table |
| [1566](/elements/002-helium/acuranzo/migrations/acuranzo_1566.lua) | queries | 1.0.0 | 2026-12-30 | 4 | ✗ | QueryRef #209 - Claim Blob Upload |
| **491** | | | | **2898** | **491** | |
