# Contributing to Philement

Thank you for wanting to help. Philement is a monorepo of small pieces. Most code work happens in Hydrogen (`elements/001-hydrogen/hydrogen`). Docs for Hydrogen live in `/docs/H/`.

## If you are a person

1. Read [Getting Started](/docs/H/GETTING_STARTED.md) and the [Quick Start](/docs/H/core/guides/quick-start.md).
2. Install dependencies from [SETUP.md](/docs/H/SETUP.md).
3. Build from the Hydrogen root with `extras/make-trial.sh` (alias `mkt` when present).
4. Run the tests you touched. The full suite is `tests/test_00_all.sh` (alias `mkb` on Andrew's machine). How to run tests is in [tests/README.md](/elements/001-hydrogen/hydrogen/tests/README.md).

Please do not commit or push unless a maintainer explicitly asks you to.

## If you are an agent

Start at [AGENTS.md](/AGENTS.md). For Hydrogen work, also read [elements/001-hydrogen/AGENTS.md](/elements/001-hydrogen/AGENTS.md). The contract is [INSTRUCTIONS.md](/docs/H/INSTRUCTIONS.md); that file wins if guides disagree.

## Conventions that matter immediately

- **No `static` functions in `src/`**, including `static inline`. Unity links object files directly and cannot call them. File-scope state only. The trial build rejects new static functions.
- **Do not bump VERSION in C or header files.** Bash scripts update `CHANGELOG` and `TEST_VERSION` (or `VERSION`) at the top of the file after a change. Lua sources update their `CHANGELOG` / version header the same way.
- **Database engines are distinct.** MySQL is not MariaDB. PostgreSQL is not YugabyteDB. Do not share connection settings, test configs, or typenames across those pairs.
- **Configuration** is JSON, loaded by `src/config/config_*.c`. Values may use `${env.NAME}` substitution. Defaults come from `initialize_config_defaults()`; section loaders apply the file on top.
- **After Lua or Helium migration changes**, regenerate the payload with `payloads/payload-generate.sh` (or `extras/make-all.sh`, which runs the compilation test that does so). `extras/make-trial.sh` does not refresh the archive.
- **Never commit, push, or open a PR unless explicitly asked.**

Command aliases and the scripts they wrap are listed in [AGENTS.md](/AGENTS.md) and [elements/001-hydrogen/AGENTS.md](/elements/001-hydrogen/AGENTS.md).

## License

Hydrogen and this repository are covered by the [MIT License](/docs/H/LICENSE.md).
