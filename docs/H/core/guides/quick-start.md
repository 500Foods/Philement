# Quick Start Guide

This guide gets a Hydrogen development build running on Linux and checks that the process is alive. It does not require a 3D printer. A fuller dependency list is in [SETUP.md](/docs/H/SETUP.md).

Hydrogen lives in the [500Foods/Philement](https://github.com/500Foods/Philement) monorepo, not in a standalone `hydrogen` repository. There is no `Makefile` at the Hydrogen root. Builds use CMake through scripts in `extras/`.

## Prerequisites

- A Linux system (Ubuntu or Fedora are the usual starting points)
- Build tools and libraries from [SETUP.md](/docs/H/SETUP.md)
- `git`, and a shell where you can export environment variables

You do not need root to run the server on port 5000 with a log file in the current directory.

## Clone and environment

```bash
git clone https://github.com/500Foods/Philement.git
cd Philement

export PHILEMENT_ROOT="$PWD"
export HYDROGEN_ROOT="$PHILEMENT_ROOT/elements/001-hydrogen/hydrogen"
export HELIUM_ROOT="$PHILEMENT_ROOT/elements/002-helium"

cd "$HYDROGEN_ROOT"
```

`extras/make-trial.sh` and the test scripts require `HYDROGEN_ROOT` and `HELIUM_ROOT`. Run those scripts from the Hydrogen root (`elements/001-hydrogen/hydrogen`).

On a machine that already has the developer `~/.zshrc` aliases, `cdh` is `cd "${HYDROGEN_ROOT}"`. Those aliases are not in the repository; on a fresh clone, call the scripts as shown below.

## Build

```bash
./extras/make-trial.sh
```

That script cleans `build/`, configures CMake from `cmake/` with the `default` preset, and builds the `hydrogen` target plus Unity tests. The default binary is written to the Hydrogen root as `./hydrogen`.

If the aliases are loaded:

- `mkt` runs `extras/make-trial.sh` (full trial: clean and reconfigure)
- `mkq` runs `extras/make-trial.sh QUICK` (skip clean and CMake reconfigure; use this only when `build/` is already configured and you have not added or removed `src/` files)

## Minimal configuration

Create a file named `hydrogen-local.json` in the Hydrogen root. Print is off by default; the block below makes that explicit. Keys follow [configuration](/docs/H/core/configuration.md) and the loaders in `src/config/`.

```json
{
  "Server": {
    "ServerName": "hydrogen-local",
    "LogFile": "hydrogen.log"
  },
  "WebServer": {
    "EnableIPv4": true,
    "EnableIPv6": false,
    "Port": 5000
  },
  "Print": {
    "Enabled": false
  }
}
```

The server also looks for `hydrogen.json` in the current directory, then `/etc/hydrogen/hydrogen.json` and `/usr/local/etc/hydrogen/hydrogen.json`. If no file is found, it uses compiled defaults (IPv4 on port 5000, print disabled). A named file is easier to inspect.

Swagger, Lua scripts, and database migrations need the embedded payload and secrets such as `PAYLOAD_KEY`. That is not required for the health check below. See [SECRETS.md](/docs/H/SECRETS.md) when you get there.

## Run

```bash
./hydrogen hydrogen-local.json
```

Help and version are `--help` and `--version`.

## Verify

```bash
curl http://localhost:5000/api/system/health
```

The JSON includes a `status` field whose value is `Yes, I'm alive, thanks!`.

## Next steps

- [Getting Started](/docs/H/GETTING_STARTED.md) — short map of what to read after this
- [SETUP.md](/docs/H/SETUP.md) — build and runtime dependencies, Codespaces
- [SECRETS.md](/docs/H/SECRETS.md) — environment variables, including payload keys and database credentials
- [Testing](/elements/001-hydrogen/hydrogen/tests/README.md) — Unity tests and the blackbox suite (`tests/test_00_all.sh`; alias `mkb` when present)
- [STRUCTURE.md](/docs/H/STRUCTURE.md) — source and test layout
- [DATABASES.md](/docs/H/DATABASES.md) — eight engines (MySQL is not MariaDB; PostgreSQL is not YugabyteDB)
- [Lua Guide](/docs/H/LUA_GUIDE.md) — scripts against the host API
- [Contributing](/CONTRIBUTING.md) — conventions for people and agents
- [AGENTS.md](/AGENTS.md) — repo guide for automated agents

## Common issues

### The trial script exits immediately

`HYDROGEN_ROOT` or `HELIUM_ROOT` is unset, or you are not in the Hydrogen root when you invoke `extras/make-trial.sh`.

### Port 5000 is already in use

Change `WebServer.Port` in the JSON, or stop the other process.

### The log file cannot be created

The compiled default log path is under `/var/log/hydrogen/`. The sample config writes `hydrogen.log` in the current directory instead.

### Swagger, Lua, or migrations are missing

Generate the payload with `payloads/swagger-generate.sh` and then `payloads/payload-generate.sh` (or a full compilation test via `extras/make-all.sh`), and set the secrets in [SECRETS.md](/docs/H/SECRETS.md). `extras/make-trial.sh` does not regenerate the payload archive.
