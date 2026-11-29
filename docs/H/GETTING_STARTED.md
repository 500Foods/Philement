# Getting Started with Hydrogen

Hydrogen is a multithreaded C process in the Philement monorepo. It can be a web and WebSocket server, a Lua host, an MCP endpoint, a multi-engine database client, a mail and print queue, an OIDC provider, and a NATS participant. 3D printing is one intended use, not a requirement to build or run it.

The source tree is [`elements/001-hydrogen/hydrogen/`](/elements/001-hydrogen/hydrogen/). Documentation lives in [`/docs/H/`](/docs/H/), outside that tree.

## Build, run, and test

Follow the [Quick Start Guide](/docs/H/core/guides/quick-start.md) to clone [500Foods/Philement](https://github.com/500Foods/Philement), set `HYDROGEN_ROOT` and `HELIUM_ROOT`, build with `extras/make-trial.sh`, run `./hydrogen` with a small JSON config, and curl `/api/system/health`.

Then:

- [SETUP.md](/docs/H/SETUP.md) — packages, environment, Codespaces
- [SECRETS.md](/docs/H/SECRETS.md) — payload keys, database credentials, `${env.NAME}` substitution
- [tests/README.md](/elements/001-hydrogen/hydrogen/tests/README.md) — Unity tests (`extras/run-unity-test.sh`) and the full suite (`tests/test_00_all.sh`)
- [STRUCTURE.md](/docs/H/STRUCTURE.md) — how the tree is laid out

Build and test aliases (`mkt`, `mkq`, `mkb`, and others) live in the developer's `~/.zshrc`, not in the repo. The [Quick Start](/docs/H/core/guides/quick-start.md) and [AGENTS.md](/AGENTS.md) show the scripts those aliases wrap.

## What to read next

- [Lua Guide](/docs/H/LUA_GUIDE.md) and the [configuration](/docs/H/core/configuration.md) overview, if you are changing behavior
- [DATABASES.md](/docs/H/DATABASES.md) and the [per-engine guides](/docs/H/database/README.md), if you are connecting a database
- [CONTRIBUTING.md](/CONTRIBUTING.md) if you are contributing
- [AGENTS.md](/AGENTS.md) and [elements/001-hydrogen/AGENTS.md](/elements/001-hydrogen/AGENTS.md) if you are an automated agent
- The main [table of contents](/docs/H/README.md) for everything else
