#!/usr/bin/env bash

# Suite metrics, SVG renders, and the completion email.
# Sourced by tests/test_00_all.sh after the results table is on disk.

# CHANGELOG
# 1.0.0 - 2026-12-30 - Moved metrics JSON, SVG render, and email out of test_00_all.sh

# Generate SVGs from generated tables.
# Oh v1.009 can abort (munmap_chunk / exit 134) on large ANSI coverage tables;
# fall back to a plain-text render so COVERAGE.svg is never left stale for email.
# shellcheck disable=SC2154 # RESULTS_DIR and OH are set by test_00_all.sh / framework.sh
generate_table_svg() {
    local input_file="$1"
    local output_file="$2"
    local output_width="$3"
    local plain_file
    plain_file=$(mktemp "${RESULTS_DIR}/oh_plain.XXXXXX")
    rm -f "${output_file}"
    # shellcheck disable=SC2154 # OH defined externally in framework.sh
    if ! "${OH}" --width "${output_width}" --font "Vanadium Mono Semi-Extended" -i "${input_file}" -o "${output_file}" 2>/dev/null \
        || [[ ! -s "${output_file}" ]]; then
        # GNU sed \x1B is unreliable here; perl strips CSI/OSC cleanly
        perl -pe 's/\e\[[0-?]*[ -\/]*[@-~]//g; s/\e\][^\a\e]*(?:\a|\e\\)//g' \
            "${input_file}" > "${plain_file}" || true
        "${OH}" --width 108 --font "Vanadium Mono Semi-Extended" -i "${plain_file}" -o "${output_file}" 2>/dev/null || true
    fi
    rm -f "${plain_file}"
}

# shellcheck disable=SC2154 # Paths, totals, and coverage percents are set by test_00_all.sh
write_suite_metrics_and_svgs() {
# Create metrics file with four ANSI tables
# shellcheck disable=SC2154 # DATE defined externally in framework.sh
current_date=$("${DATE}" +%Y-%m-%d)
current_month=$("${DATE}" +%Y-%m)
# shellcheck disable=SC2154 # DATE defined externally 
metrics_dir="${HYDROGEN_DOCS_ROOT}/metrics/${current_month}"
metrics_file="${metrics_dir}/${current_date}.txt"
metrics_json_file="${metrics_dir}/${current_date}.json"

mkdir -p "${metrics_dir}"

cloc_output=""
cloc_json_main=""
cloc_json_stats=""
if cloc_output=$(env -i LANG="${LANG}" HYDROGEN_ROOT="${HYDROGEN_ROOT}" HYDROGEN_DOCS_ROOT="${HYDROGEN_DOCS_ROOT}" HELIUM_ROOT="${HELIUM_ROOT}" bash -c "${SCRIPT_DIR}/lib/cloc_tables.sh"); then
    # Capture CLOC JSON data if available
    cloc_json_main="${RESULTS_DIR}/cloc_main_data.json"
    cloc_json_stats="${RESULTS_DIR}/cloc_stats_data.json"
    :
else
    cloc_output="Error: cloc_tables.sh failed"
fi
echo "${cloc_output}"

# Capture coverage JSON data
coverage_json=""
if [[ -f "${RESULTS_DIR}/coverage_data.json" ]]; then
    coverage_json="${RESULTS_DIR}/coverage_data.json"
fi

# Calculate summary statistics for JSON output
TOTAL_TESTS=0
TOTAL_PASSED=0
TOTAL_FAILED=0

for i in "${!TEST_SUBTESTS[@]}"; do
    TOTAL_TESTS=$((TOTAL_TESTS + TEST_SUBTESTS[i]))
    TOTAL_PASSED=$((TOTAL_PASSED + TEST_PASSED[i]))
    TOTAL_FAILED=$((TOTAL_FAILED + TEST_FAILED[i]))
done

# Combine all JSON data into one file
if [[ -f "${data_json}" ]] && [[ -f "${cloc_json_main}" ]] && [[ -f "${cloc_json_stats}" ]] && [[ -f "${coverage_json}" ]]; then
    # Read the JSON content from each file
    test_results_json=$(cat "${data_json}")
    cloc_main_json=$(cat "${cloc_json_main}")
    cloc_stats_json=$(cat "${cloc_json_stats}")
    coverage_data_json=$(cat "${coverage_json}")

    # Create combined JSON structure
    combined_json=$(
        cat << EOF
{
    "metadata": {
        "generated": "${current_date}",
        "timestamp": "${TIMESTAMP_DISPLAY}",
        "version": "1.0.0"
    },
    "summary": {
        "total_tests": ${TOTAL_TESTS},
        "total_passed": ${TOTAL_PASSED},
        "total_failed": ${TOTAL_FAILED},
        "total_elapsed": "${TOTAL_ELAPSED}",
        "total_running_time": "${TOTAL_RUNNING_TIME}",
        "elapsed_formatted": "${TOTAL_ELAPSED_FORMATTED}",
        "running_time_formatted": "${TOTAL_RUNNING_TIME_FORMATTED}",
        "unity_coverage": "${UNITY_COVERAGE}",
        "blackbox_coverage": "${BLACKBOX_COVERAGE}",
        "combined_coverage": "${COMBINED_COVERAGE}"
    },
    "test_results": {
        "data": ${test_results_json}
    },
    "cloc": {
        "main": ${cloc_main_json},
        "stats": ${cloc_stats_json}
    },
    "coverage": {
        "data": ${coverage_data_json}
    }
}
EOF
    )

    # Write combined JSON to file
    echo "${combined_json}" > "${metrics_json_file}"
fi

# Append the four tables to the metrics file
{
    # Main test results table
    cat "${results_table_file}"

    # CLOC tables (main and stats)
    echo "${cloc_output}"

    cat "${coverage_table_file}"
    echo ""


} > "${metrics_file}"
generate_table_svg "${results_table_file}" "${results_svg_path}" "109" &
svg_results_pid=$!
generate_table_svg "${coverage_table_file}" "${coverage_svg_path}" "113" &
svg_coverage_pid=$!

# Generate SVG for repo history
("${HYDROGEN_ROOT}"/extras/hbm_browser/hbm_browser.sh "${HYDROGEN_ROOT}"/extras/hbm_browser/hbm_browser_all.json "${HYDROGEN_ROOT}"/images/HISTORY.svg >/dev/null 2>&1) &
svg_history_pid=$!

# Wait for SVGs so make-email attaches the run's tables, not a prior COVERAGE.svg
wait "${svg_results_pid}" "${svg_coverage_pid}" "${svg_history_pid}" 2>/dev/null || true

# Generate e-mail (after SVGs are finalized)
("${PROJECT_DIR}/extras/make-email.sh" > /dev/null 2>&1) || true
}
