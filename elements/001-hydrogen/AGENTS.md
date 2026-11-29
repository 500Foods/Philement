# Hydrogen — Agent Guide

Read this before editing Hydrogen. The contract is [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md). That file wins if this one and the contract disagree.

The C tree is [`/elements/001-hydrogen/hydrogen/`](/elements/001-hydrogen/hydrogen/). Docs live in [`/docs/H/`](/docs/H/), outside that tree. A session opened at the Philement root loads the repo [`/AGENTS.md`](/AGENTS.md) and then this file when the user says the work is Hydrogen. A session opened in `elements/001-hydrogen` or `elements/001-hydrogen/hydrogen` loads both at startup. The build directory for `mkt` and the test scripts is `elements/001-hydrogen/hydrogen`.

## What is already loaded

Start Grok in `elements/001-hydrogen/hydrogen` (`cdh`, then launch). That directory's `.grok/rules/` symlinks are injected in full:

- [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md)
- [`/docs/H/tests/TESTING.md`](/docs/H/tests/TESTING.md)
- [`/docs/H/tests/TESTING_UNITY.md`](/docs/H/tests/TESTING_UNITY.md)

Do not open those three again unless you are editing them. A session started at the Philement root does not load the symlinks. Read the three files then.

## What else to read

1. [`/docs/PLANNING.md`](/docs/PLANNING.md) when the task is a phase of a plan. One phase per conversation.
2. [`/docs/H/TODO.md`](/docs/H/TODO.md) when the user asks what to do next.
3. [`/CONTRIBUTING.md`](/CONTRIBUTING.md) and [`/docs/H/GETTING_STARTED.md`](/docs/H/GETTING_STARTED.md) for the human-facing entry path.

## Command and convention card

Aliases live in the developer's `~/.zshrc` and are **not in the repo**. Each one `cd`s to `HYDROGEN_ROOT` first (`cdh`). On a fresh clone, export `HYDROGEN_ROOT`, `HELIUM_ROOT`, and `PHILEMENT_ROOT` (the monorepo root; required by `mkl` so absolute `/docs/...` links resolve) and call the scripts from `elements/001-hydrogen/hydrogen`. The table was verified against the current aliases and the scripts they wrap.

| Alias | Script | What it does |
| ----- | ------ | ------------ |
| `mkq` | `extras/make-trial.sh QUICK` | Trial build; skips clean and CMake reconfigure |
| `mkt` | `extras/make-trial.sh` | Full trial: clean, configure, build `hydrogen` + Unity tests, static-function gate, dead-code check |
| `mka` | `extras/make-all.sh` | Runs `tests/test_01_compilation.sh` (all variants; regenerates the payload) |
| `mku` | `extras/run-unity-test.sh <name>` | Build and run one Unity test (`mku` is a zsh function, not an alias) |
| `mkp` | `tests/test_91_cppcheck.sh` | C lint, Test 91 |
| `mks` | `tests/test_92_shellcheck.sh` | Bash lint, Test 92 |
| `mkl` | `tests/lib/github-sitemap.sh README.md --quiet --noreport` | Markdown link check, Test 04 |
| `mkb` | `tests/test_00_all.sh` | Andrew's full suite run. The alias also clears the terminal and plays a completion sound; the project command is the test script. Do not run `mkb` unless the task asks for the full suite. |

Non-interactive examples: `zsh -ic 'mkt'`, `zsh -ic 'mkq'`, `zsh -ic 'mku <test_name>'`.

Conventions:

- **No `static` functions in `src/`, including `static inline`.** Unity links object files directly and cannot call them. `mkt`/`mkq` reject a new static function. File-scope state only. Grandfathered names: `tests/.static-baseline.txt`.
- **Do not bump VERSION in C or `.h` files.** Bash scripts update `CHANGELOG` and `TEST_VERSION` (or `VERSION`) at the top of the file after a change. Lua sources update their `CHANGELOG` / version header the same way.
- **Engines are distinct.** MySQL is not MariaDB. PostgreSQL is not YugabyteDB.
- **Configuration** is JSON loaded by `src/config/config_*.c`. Values may use `${env.NAME}` substitution. `initialize_config_defaults()` sets compiled defaults; section loaders apply the file on top.
- **After Lua or Helium migration changes**, run `payloads/payload-generate.sh` (or `mka`). `mkt` does not refresh the payload archive.
- **Never commit, push, or open a PR unless explicitly asked.**
- After C changes: `mkt` or `mkq`, then `mkp`. After script changes: `mks`. After docs-only changes: `mkl`.
