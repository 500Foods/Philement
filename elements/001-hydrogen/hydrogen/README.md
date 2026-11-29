# Hydrogen

Hydrogen is a multithreaded C appliance host in the Philement monorepo. It can serve HTTP and WebSockets, run Lua, talk to eight database engines, and expose MCP, OIDC, mail, print, and NATS — without requiring a 3D printer to build or run it.

The source tree is this directory. Documentation lives in [`/docs/H/`](/docs/H/). Start with [Getting Started](/docs/H/GETTING_STARTED.md) and the [Quick Start](/docs/H/core/guides/quick-start.md): clone [500Foods/Philement](https://github.com/500Foods/Philement), export `HYDROGEN_ROOT` and `HELIUM_ROOT`, build with `extras/make-trial.sh`, run `./hydrogen` with a JSON config, and curl `/api/system/health`.

There is no `Makefile` here. CMake is driven by `extras/make-trial.sh` (alias `mkt`) and `extras/make-all.sh` (alias `mka`). Unity tests: `extras/run-unity-test.sh <name>` (alias `mku`). Full suite: `tests/test_00_all.sh` (alias `mkb` on Andrew's machine). Aliases live in `~/.zshrc`, not in this repo. [CONTRIBUTING.md](/CONTRIBUTING.md) and [AGENTS.md](/AGENTS.md) describe conventions (no `static` in `src/`, engines stay distinct, when to bump VERSION).

The main TOC for the Hydrogen project can be found in [**/docs/H/README.md**](/docs/H/README.md). But since you're here, these might be of interest to you.

- [**Agent guide**](/elements/001-hydrogen/AGENTS.md) - What to read before editing Hydrogen
- [**cmake**](/elements/001-hydrogen/hydrogen/cmake/README.md) - Describes the collection of cmake includes
- [**examples**](/elements/001-hydrogen/hydrogen/examples/README.md) - Sample apps for interacting with a Hydrogen instance
- [**extras**](/elements/001-hydrogen/hydrogen/extras/README.md) - Utilities, UDFs, and other odds and ends
  - [Base64 UDF for DB2](/elements/001-hydrogen/hydrogen/extras/base64decode_udf_db2/README.md) - Decode base64 in DB2
  - [Brotli UDF for DB2](/elements/001-hydrogen/hydrogen/extras/brotli_udf_db2/README.md) - Decompress brotli in DB2
  - [Brotli UDF for MySQL](/elements/001-hydrogen/hydrogen/extras/brotli_udf_mysql/README.md) - Decompress brotli in MySQL/MariaDB
  - [Brotli UDF for PostgreSQL](/elements/001-hydrogen/hydrogen/extras/brotli_udf_postgresql/README.md) - Decompress brotli in PostgreSQL
  - [Brotli UDF for SQLite](/elements/001-hydrogen/hydrogen/extras/brotli_udf_sqlite/README.md) - Decompress brotli in SQLite
- [**images**](/elements/001-hydrogen/hydrogen/images/README.md) - Generated SVGs for build statistics
- [**installer**](/elements/001-hydrogen/hydrogen/installer/README.md) - Bash installation script intended for end users
- [**payloads**](/elements/001-hydrogen/hydrogen/payloads/README.md) - Tools for building Hydrogen payload files
- [**src**](/elements/001-hydrogen/hydrogen/src/README.md) - The main C source code for the Hydrogen project
- [**tests**](/elements/001-hydrogen/hydrogen/tests/README.md) - Blackbox test guidelines

## Unity Framework

- [**tests/unity**](/docs/H/tests/TESTING_UNITY.md) - Unity Framework unit test guidelines
- [**tests/unity/framework/Unity**](/elements/001-hydrogen/hydrogen/tests/unity/framework/Unity/README.md) - Unity Framework documentation

## License

- [**LICENSE**](/docs/H/LICENSE.md) - This project is covered by the standard MIT License
