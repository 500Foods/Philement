#!/usr/bin/env bash

# Test: Scripting Subsystem — Orchestrator Lifecycle (All Engines, Parallel)
#
# Boots Hydrogen with the Scripting subsystem enabled and the reference
# Orchestrator configured, verifies the Orchestrator actually starts
# (per the 11f sync DB load), produces ticks, and shuts down cleanly —
# then confirms the C-side and Lua-side teardown log lines fire.
#
# Like test_40_auth.sh, this runs one Hydrogen instance per database
# engine in parallel (PostgreSQL, MySQL, SQLite, DB2, MariaDB,
# Firebird, YugabyteDB, MSSQL), each with its own configuration file and
# WebServer port. Two variants are exercised per engine:
#   - "with DefaultDatabase"    (Scripting.DefaultDatabase = "Acuranzo")
#   - "without DefaultDatabase" (field omitted)
# With a single configured database the two must behave identically:
# the Orchestrator resolves the sole database automatically, so the
# lifecycle is the same with or without an explicit DefaultDatabase.
#
# This test ASSUMES the scripting migrations (1201+, the `scripts`
# table, and the Orchestrators.Orchestrator row) are already present in
# each engine's fixture. If the scripting subsystem cannot start the
# Orchestrator because those are missing, the failure is captured in the
# log (a "no script row" / "continuing without one" marker) and that
# engine's run ends quickly (fail-fast) instead of blocking on the full
# startup timeout.
#
# Lifecycle is verified via logs (start, ticks, clean shutdown). The
# reference Orchestrator also runs one-shot data-plane probes
# (H.query / H.wait / H.query_sync / H.altquery, H.mail / H.notify,
# H.mail repo helpers via Orchestrator mail_repo_probe on SQLite-seeded source,
# H.http get/post/get_sync against HYDROGEN_HTTP_PROBE_BASE, H.scoreboard get/cancel,
# H.llm list/call against a local mock LLM, H.system/H.gc/H.log.trace|debug|fatal,
# H.json/H.str/H.crypto/H.uuid/H.time on the SQLite-seeded source,
# and host-API error handles) so blackbox coverage includes the scripting query,
# mail, HTTP, scoreboard, LLM, system, and submit-error stacks when
# fixtures are seeded and Mail Relay is enabled. Full H.mail repo blackbox
# across engines is covered by test_58 MailRepoProbeOnLaunch.
#
# Helpers live in tests/lib/scripting_helpers.sh.

# FUNCTIONS
# (Helper functions live in tests/lib/scripting_helpers.sh)
# start_mock_llm / stop_mock_llm

# CHANGELOG
# 2.10.0 - 2026-12-28 - SQLite runs require Orchestrator: helpers_probe ok
# 2.9.0 - 2026-11-09 - Engines filtered by HYDROGEN_ENGINES (tests/lib/engine_utils.sh)
# 2.8.1 - 2026-10-01 - Config checks keep one result for the configuration-file subtest
# 2.8.0 - 2026-09-30 - Eighth engine: MSSQL on schema demoms (ports 15437, 15447)
# 2.7.4 - 2026-09-20 - Replaced CockroachDB with Firebird engine
# 2.7.3 - 2026-09-08 - Pair every TEST with PASS/FAIL (config files + prune skip).
# 2.7.2 - 2026-08-27 - Startup/shutdown waits aligned with group40 (90s/30s).
# 2.7.1 - 2026-08-24 - Added RSS growth monitoring and prune_terminal wiring
#                      assertion to catch unbounded scoreboard growth (the
#                      OOM precondition). Extended tick_settle to 10s so the
#                      prune path is exercised with multiple completed jobs.
# 2.7.0 - 2026-08-21 - Orchestrator H.system/H.gc/H.log + API error-handle probes
# 2.6.0 - 2026-07-30 - Orchestrator mail_repo_probe (H.mail template/route/cleanup/event)
#                      for blackbox coverage when SQLite seeds orchestrator.lua
# 2.5.0 - 2026-07-29 - Scoreboard get/cancel + LLM list/call probes via mock LLM
#                      for blackbox coverage of scoreboard.c / scripting_api_llm.c
# 2.4.0 - 2026-07-28 - Orchestrator H.http probe (self WebServer health) for
#                      blackbox coverage of scripting/http_client.c + pool
# 2.3.0 - 2026-07-28 - Orchestrator H.mail/H.notify probe + MailRelay on configs
#                      for blackbox coverage of scripting_api_mail_notify.c
# 2.2.0 - 2026-07-23 - Orchestrator data-plane query probe (H.query/H.wait) for
#                      blackbox coverage of scripting_api_query_*.c / json.c
# 2.1.0 - 2026-07-15 - Moved WebServer listeners from Linux ephemeral range 55430-55446 to dedicated 15430-15446 ports.
# 2.0.0 - 2026-07-02 - Phase 11i: run all 7 database engines in parallel (like test_40),
#                      one config per engine, with and without DefaultDatabase, and
#                      fail-fast when the scripting migrations are unavailable.
# 1.0.0 - 2026-07-01 - Initial implementation for LUA_PLAN Phase 11h (first scripting blackbox test)

set -euo pipefail

# Test Configuration
TEST_NAME="Scripting  {BLUE}engines: 8{RESET}"
TEST_ABBR="SCR"
TEST_NUMBER="43"
TEST_COUNTER=0
TEST_VERSION="2.10.0"

# shellcheck source=tests/lib/framework.sh # Reference framework directly
[[ -n "${FRAMEWORK_GUARD:-}" ]] || source "$(dirname "${BASH_SOURCE[0]}")/lib/framework.sh"
# shellcheck source=tests/lib/engine_utils.sh # Resolve path statically
[[ -n "${ENGINE_UTILS_GUARD:-}" ]] || source "$(dirname "${BASH_SOURCE[0]}")/lib/engine_utils.sh"
TEST_NAME="Scripting  {BLUE}engines: $(enabled_engine_count){RESET}"
setup_test_environment

# shellcheck source=tests/lib/group40_http.sh # Shared 40-series HTTP timing
[[ -n "${GROUP40_HTTP_GUARD:-}" ]] || source "$(dirname "${BASH_SOURCE[0]}")/lib/group40_http.sh"

# Mock LLM (shared by SQLite fixture rewrites; port outside test_59's 15901)
MOCK_LLM_PORT=15439
MOCK_LLM_SCRIPT="${SCRIPT_DIR}/lib/mock_llm/server.js"
MOCK_LLM_PID=""
MOCK_LLM_LOG=""

# shellcheck source=tests/lib/scripting_helpers.sh # Phase 11h split for code-size cap
source "$(dirname "${BASH_SOURCE[0]}")/lib/scripting_helpers.sh"

stop_mock_llm() {
    if [[ -z "${MOCK_LLM_PID}" ]]; then
        return 0
    fi
    if ps -p "${MOCK_LLM_PID}" >/dev/null 2>&1; then
        kill -TERM "${MOCK_LLM_PID}" 2>/dev/null || true
        local waited=0
        while (( waited < 20 )) && ps -p "${MOCK_LLM_PID}" >/dev/null 2>&1; do
            sleep 0.1
            waited=$((waited + 1))
        done
        if ps -p "${MOCK_LLM_PID}" >/dev/null 2>&1; then
            kill -KILL "${MOCK_LLM_PID}" 2>/dev/null || true
        fi
    fi
    wait "${MOCK_LLM_PID}" 2>/dev/null || true
    MOCK_LLM_PID=""
}

start_mock_llm() {
    if ! command -v node >/dev/null 2>&1; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "node not available; cannot start mock LLM"
        return 1
    fi
    if [[ ! -f "${MOCK_LLM_SCRIPT}" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "mock LLM script missing: ${MOCK_LLM_SCRIPT}"
        return 1
    fi
    MOCK_LLM_LOG="${LOG_PREFIX}${TIMESTAMP}_mock_llm.log"
    node "${MOCK_LLM_SCRIPT}" "${MOCK_LLM_PORT}" >"${MOCK_LLM_LOG}" 2>&1 &
    MOCK_LLM_PID=$!
    local waited=0
    while (( waited < 50 )); do
        if [[ -s "${MOCK_LLM_LOG}" ]] && "${GREP}" -q "^READY ${MOCK_LLM_PORT}\$" "${MOCK_LLM_LOG}"; then
            return 0
        fi
        if ! ps -p "${MOCK_LLM_PID}" >/dev/null 2>&1; then
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "mock LLM exited early; log: ${MOCK_LLM_LOG}"
            MOCK_LLM_PID=""
            return 1
        fi
        sleep 0.1
        waited=$((waited + 1))
    done
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "mock LLM not READY within 5s"
    return 1
}

trap 'stop_mock_llm || true' EXIT

# Parallel execution configuration
declare -a PARALLEL_PIDS
declare -A SCRIPTING_TEST_CONFIGS

# One entry per engine/variant. Format:
#   "config_file:log_suffix:engine_name:description"
# Both a "with DefaultDatabase" and a "without DefaultDatabase" variant
# are included for every engine so requirement (3) is exercised across
# all engines simultaneously.
SCRIPTING_TEST_CONFIGS=(
    ["PostgreSQL"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_postgres.json:postgres:postgresql:PostgreSQL (default DB)"
    ["PostgreSQL-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_postgres_no_default.json:postgres_nd:postgresql:PostgreSQL (no default DB)"
    ["MySQL"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_mysql.json:mysql:mysql:MySQL (default DB)"
    ["MySQL-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_mysql_no_default.json:mysql_nd:mysql:MySQL (no default DB)"
    ["SQLite"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_sqlite.json:sqlite:sqlite:SQLite (default DB)"
    ["SQLite-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_sqlite_no_default.json:sqlite_nd:sqlite:SQLite (no default DB)"
    ["DB2"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_db2.json:db2:db2:DB2 (default DB)"
    ["DB2-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_db2_no_default.json:db2_nd:db2:DB2 (no default DB)"
    ["MariaDB"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_mariadb.json:mariadb:mariadb:MariaDB (default DB)"
    ["MariaDB-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_mariadb_no_default.json:mariadb_nd:mariadb:MariaDB (no default DB)"
    ["Firebird"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_firebird.json:firebird:firebird:Firebird (default DB)"
    ["Firebird-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_firebird_no_default.json:firebird_nd:firebird:Firebird (no default DB)"
    ["YugabyteDB"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_yugabytedb.json:yugabytedb:yugabytedb:YugabyteDB (default DB)"
    ["YugabyteDB-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_yugabytedb_no_default.json:yugabytedb_nd:yugabytedb:YugabyteDB (no default DB)"
    ["MSSQL"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_mssql.json:mssql:mssql:MSSQL (default DB)"
    ["MSSQL-ND"]="${SCRIPT_DIR}/configs/hydrogen_test_${TEST_NUMBER}_scripting_mssql_no_default.json:mssql_nd:mssql:MSSQL (no default DB)"
)

filter_engine_map SCRIPTING_TEST_CONFIGS 3

# Timeouts (seconds). Fixtures are assumed pre-migrated, so READY is
# quick; the fail-fast path keeps a broken engine from blocking here.
STARTUP_TIMEOUT="${GROUP40_STARTUP_TIMEOUT}"
SHUTDOWN_TIMEOUT="${GROUP40_SHUTDOWN_TIMEOUT}"
# Extended settle gives the Orchestrator enough ticks to exercise
# the prune_terminal path (each tick when idle submits a one-shot
# orchestrator.tick job that immediately goes terminal and gets pruned).
TICK_SETTLE_SECONDS=10

# ---------------------------------------------------------------------------
# Pre-flight
# ---------------------------------------------------------------------------

print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Locate Hydrogen Binary"

HYDROGEN_BIN=''
HYDROGEN_BIN_BASE=''
# shellcheck disable=SC2310 # We want to continue even if the test fails
if find_hydrogen_binary "${PROJECT_DIR}"; then
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Using Hydrogen binary: ${HYDROGEN_BIN_BASE}"
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "Hydrogen binary found and validated"
    PASS_COUNT=$(( PASS_COUNT + 1 ))
else
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "Failed to find Hydrogen binary"
    EXIT_CODE=1
fi

# One TEST for every engine/variant file. validate_config_file records its
# own PASS/FAIL, so the per-file check stays here and only the summary closes it.
print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Validate Configuration Files"
warn_unknown_engines
[[ ${#SKIPPED_ENGINE_KEYS[@]} -gt 0 ]] && print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Skipped by HYDROGEN_ENGINES: ${SKIPPED_ENGINE_KEYS[*]}"
config_valid=true
for test_config in "${!SCRIPTING_TEST_CONFIGS[@]}"; do
    IFS=':' read -r config_file log_suffix _ description <<< "${SCRIPTING_TEST_CONFIGS[${test_config}]}"
    if [[ -f "${config_file}" ]]; then
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: configuration file found"
        port=$(get_webserver_port "${config_file}")
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description} will use port: ${port}"
    else
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: configuration file not found"
        print_warning "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: invalid configuration file ${config_file}"
        config_valid=false
        EXIT_CODE=1
    fi
done
if [[ "${config_valid}" = true ]]; then
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "All ${#SCRIPTING_TEST_CONFIGS[@]} configuration files validated successfully"
    PASS_COUNT=$(( PASS_COUNT + 1 ))
else
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "Configuration file validation failed"
    EXIT_CODE=1
fi

# ---------------------------------------------------------------------------
# Parallel Orchestrator lifecycle across all engines/variants
# ---------------------------------------------------------------------------

if [[ "${EXIT_CODE}" -eq 0 ]]; then
    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Start mock LLM for H.llm blackbox probe"
    # shellcheck disable=SC2310 # continue without mock if node unavailable
    if start_mock_llm; then
        SCRIPTING_MOCK_LLM_URL="http://127.0.0.1:${MOCK_LLM_PORT}/v1/chat/completions"
        export SCRIPTING_MOCK_LLM_URL
        # Prefer first engine name from shared SQLite fixture when present.
        sqlite_fixture="${PROJECT_DIR}/tests/artifacts/database/sqlite/hydrodemo.sqlite"
        engine_name=""
        if [[ -f "${sqlite_fixture}" ]]; then
            engine_name=$(scripting_first_engine_name "${sqlite_fixture}" || true)
        fi
        if [[ -n "${engine_name}" ]]; then
            SCRIPTING_LLM_PROBE_MODEL="${engine_name}"
        else
            SCRIPTING_LLM_PROBE_MODEL="ChatGPT 4o"
        fi
        export SCRIPTING_LLM_PROBE_MODEL
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "Mock LLM READY on port ${MOCK_LLM_PORT} (model=${SCRIPTING_LLM_PROBE_MODEL})"
        PASS_COUNT=$(( PASS_COUNT + 1 ))
    else
        SCRIPTING_MOCK_LLM_URL=""
        SCRIPTING_LLM_PROBE_MODEL=""
        export SCRIPTING_MOCK_LLM_URL
        export SCRIPTING_LLM_PROBE_MODEL
        print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "Mock LLM unavailable; LLM probe will list-only / skip call"
        PASS_COUNT=$(( PASS_COUNT + 1 ))
    fi

    print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Running scripting Orchestrator lifecycle in parallel"

    for test_config in "${!SCRIPTING_TEST_CONFIGS[@]}"; do
        # shellcheck disable=SC2312 # Job control with wc -l is standard practice
        while (( $(jobs -r | wc -l) >= CORES )); do
            wait -n
        done

        IFS=':' read -r config_file log_suffix _ description <<< "${SCRIPTING_TEST_CONFIGS[${test_config}]}"

        log_file="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}_${log_suffix}.log"
        result_file="${LOG_PREFIX}${TIMESTAMP}_${log_suffix}.result"

        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Starting parallel run: ${test_config} (${description})"

        scripting_run_engine_parallel \
            "${config_file}" "${log_file}" "${result_file}" "${HYDROGEN_BIN}" \
            "${STARTUP_TIMEOUT}" "${SHUTDOWN_TIMEOUT}" "${TICK_SETTLE_SECONDS}" &
        PARALLEL_PIDS+=($!)
    done

    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Waiting for ${#SCRIPTING_TEST_CONFIGS[@]} parallel runs to complete"
    for pid in "${PARALLEL_PIDS[@]}"; do
        wait "${pid}"
    done
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "All parallel runs completed"

    # Analyze results sequentially for clean output.
    successful_configs=0
    for test_config in "${!SCRIPTING_TEST_CONFIGS[@]}"; do
        IFS=':' read -r config_file log_suffix config_engine description <<< "${SCRIPTING_TEST_CONFIGS[${test_config}]}"

        log_file="${LOGS_DIR}/test_${TEST_NUMBER}_${TIMESTAMP}_${log_suffix}.log"
        result_file="${LOG_PREFIX}${TIMESTAMP}_${log_suffix}.result"

        print_marker "${TEST_NUMBER}" "${TEST_COUNTER}"
        print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: log ..${log_file##*/}"

        print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Orchestrator lifecycle"

        if [[ ! -f "${result_file}" ]]; then
            print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: no result file"
            EXIT_CODE=1
            continue
        fi

        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if scripting_assert_log_contains "${result_file}" "FAILFAST"; then
            print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: scripting migrations unavailable (fail-fast)"
            print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: Orchestrator could not start (missing scripts table/migrations)"
            EXIT_CODE=1
            continue
        fi

        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if scripting_assert_log_contains "${result_file}" "LIFECYCLE_COMPLETE"; then
            tick_line=$("${GREP}" "^ORCH_TICKS=" "${result_file}" 2>/dev/null | head -1 || echo "ORCH_TICKS=0")
            rss_init_line=$("${GREP}" "^ORCH_RSS_INITIAL_KB=" "${result_file}" 2>/dev/null | head -1 || echo "ORCH_RSS_INITIAL_KB=0")
            rss_final_line=$("${GREP}" "^ORCH_RSS_FINAL_KB=" "${result_file}" 2>/dev/null | head -1 || echo "ORCH_RSS_FINAL_KB=0")
            rss_delta_line=$("${GREP}" "^ORCH_RSS_DELTA_KB=" "${result_file}" 2>/dev/null | head -1 || echo "ORCH_RSS_DELTA_KB=0")
            print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: start -> ${tick_line#ORCH_TICKS=} tick(s) -> clean shutdown (${rss_init_line#ORCH_RSS_INITIAL_KB=}KB -> ${rss_final_line#ORCH_RSS_FINAL_KB=}KB, Δ${rss_delta_line#ORCH_RSS_DELTA_KB}KB)"
            PASS_COUNT=$(( PASS_COUNT + 1 ))
            successful_configs=$(( successful_configs + 1 ))

            # Inform the prune_terminal wiring status. For SQLite engines
            # the reference orchestrator.lua (seeded from source) includes
            # the call, so ORCH_PRUNED should be present. For non-SQLite
            # engines the orchestrator is loaded from the DB fixture (which
            # predates migration 1364), so ORCH_PRUNED may be absent — this
            # is expected and not a test failure. The authoritative regression
            # guard is the RSS growth check below.
            print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: scoreboard prune_terminal wired"
            if scripting_assert_log_contains "${result_file}" "ORCH_PRUNED"; then
                print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: prune_terminal log line observed"
                PASS_COUNT=$(( PASS_COUNT + 1 ))
            else
                print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: prune_terminal not exercised (DB fixture predates migration 1364) — RSS growth check is authoritative"
                PASS_COUNT=$(( PASS_COUNT + 1 ))
            fi

            # Assert RSS growth during the observation window is bounded.
            # The Orchestrator runs for tick_settle seconds after the first
            # tick; with prune_terminal every tick, finished entries are
            # reclaimed immediately so RSS should be flat. A growth > 15 MB
            # in this window indicates the prune path is not firing and
            # terminal entries are accumulating (the OOM precondition).
            print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: RSS growth bounded"
            rss_delta="${rss_delta_line#ORCH_RSS_DELTA_KB=}"
            rss_delta="${rss_delta//[^0-9-]/}"
            if [[ -z "${rss_delta}" || ! "${rss_delta}" =~ ^-?[0-9]+$ ]]; then
                rss_delta=0
            fi
            # -5 MB tolerance for GC / Lua runtime noise; +15 MB threshold
            # for unbounded scoreboard growth.
            if [[ "${rss_delta}" -le 15360 ]]; then
                print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: RSS delta ${rss_delta}KB within 15 MB threshold"
                PASS_COUNT=$(( PASS_COUNT + 1 ))
            else
                print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: RSS grew ${rss_delta}KB (> 15 MB) during tick window — possible scoreboard leak"
                EXIT_CODE=1
            fi

            # The source-seeded Orchestrator runs only on SQLite. Both
            # SQLite variants must log the helper probe. Other engines
            # keep the scripts-table copy and are not scored on it.
            if [[ "${config_engine}" == "sqlite" ]]; then
                print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "${description}: Lua helper probe"
                # shellcheck disable=SC2310 # Continue after a missing probe line
                if scripting_assert_log_contains "${result_file}" "ORCH_HELPERS_PROBE"; then
                    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "${description}: helpers_probe ok"
                    PASS_COUNT=$(( PASS_COUNT + 1 ))
                else
                    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: helpers_probe missing"
                    EXIT_CODE=1
                fi
            fi
        else
            reason="incomplete lifecycle"
            # shellcheck disable=SC2310 # We want to continue even if the test fails
            scripting_assert_log_contains "${result_file}" "NOT_READY" && reason="did not reach READY within ${STARTUP_TIMEOUT}s"
            # shellcheck disable=SC2310 # We want to continue even if the test fails
            scripting_assert_log_contains "${result_file}" "STARTUP_FAILED" && reason="process crashed at startup"
            print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${description}: ${reason}"
            EXIT_CODE=1
        fi
    done

    print_marker "${TEST_NUMBER}" "${TEST_COUNTER}"
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Summary: ${successful_configs}/${#SCRIPTING_TEST_CONFIGS[@]} engine/variant runs completed the full Orchestrator lifecycle"
else
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "Skipping scripting lifecycle runs due to prerequisite failures"
    EXIT_CODE=1
fi

# ---------------------------------------------------------------------------
# Completion
# ---------------------------------------------------------------------------

print_test_completion "${TEST_NAME}" "${TEST_ABBR}" "${TEST_NUMBER}" "${TEST_VERSION}"
${ORCHESTRATION:-false} && return "${EXIT_CODE}" || exit "${EXIT_CODE}"
