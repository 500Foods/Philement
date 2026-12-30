#!/usr/bin/env bash

# Test: Test Suite Orchestration
# Executes all tests in parallel batches or sequentially and generates a summary report

# FUNCTIONS
# show_help() 
# run_single_test() 
# run_single_test_parallel() 
# run_specific_test() 
# run_all_tests() 
# run_all_tests_parallel() 

# CHANGELOG
# 8.5.1 - 2026-12-30 - The default suite skips Test 71 until diagram generation walks each engine once. Naming the test still runs it
# 8.5.0 - 2026-11-28 - Results table render is checked: a tables failure (e.g. 139 = segfault) prints a visible warning with the exit code and layout/data paths; the rest of test 00 still runs
# 8.4.0 - 2026-11-09 - Added --range=START-END,N to run tests by number (e.g. --range=30-34,39)
# 8.3.1 - 2026-09-06 - Fixed TEST/PASS/FAIL pairing: command availability results now emit as INFO# messages under the subtest, with a single final print_result (PASS or FAIL)
# 8.3.0 - 2026-08-22 - Tests/Pass/Fail use tables num datatype (thousands separators)
# 8.2.2 - 2026-08-02 - Updated Test 22 version to 7.5.0 (Brotli decompression + proxy/Host header tests)
# 8.2.1 - 2026-07-29 - Wait for Oh SVG jobs before email; retry COVERAGE.svg without ANSI if Oh aborts (munmap_chunk on large colored coverage tables)
# 8.2.0 - 2026-07-16 - Added --redisplay to re-show the saved final results table and re-run coverage reconciliation/per-file discrepancy from persisted RESULTS_DIR artifacts without executing any tests
# 8.1.0 - 2026-07-09 - Extracted coverage reconcile to lib/coverage_reconcile.sh; fixed /100 bug in DISCREPANCY advice
# 8.0.2 - 2026-07-04 - Fixed DISCREPANCY calculation: use covered/target_pct formula instead of (Results-Coverage)*1000 approximation; added per-component breakdown
# 8.0.1 - 2026-01-09 - Enhanced coverage discrepancy error message to show suggested adjustment values
# 8.0.0 - 2025-12-05 - Added HYDROGEN_ROOT and HELIUM_ROOT environment variables
# 7.0.1 - 2025-12-01 - Added build number to Test Suite Results title
# 7.0.0 - 2025-12-01 - Added email generation at end of test suite, more summary data into JSON output
# 6.6.2 - 2025-10-21 - Fixed formatting issue when calling cloc_tables.sh by adding LANG to: env -i "LANG=$LANG" bash -c <command>
# 6.6.1 - 2025-10-16 - Added Luacheck to commands to search for
# 6.6.0 - 2025-09-26 - Added JSON generation so that we have easier access to the table data later when we want to analyze historical trends
# 6.5.0 - 2025-09-25 - Added metrics file generation with four ANSI tables (test results, coverage, cloc main, cloc stats) saved to docs/metrics/YYYY-MM/YYYY-MM-DD.txt
# 6.4.0 - 2025-08-10 - Cleaned out some mktemp calls
# 6.3.0 - 2025-08-09 - Minor log file adjustmeents
# 6.2.0 - 2025-08-07 - Support for commas in test names (ie, thousands separators)
# 6.1.1 - 2025-08-03 - Removed extraneous command -v calls
# 6.1.0 - 2025-07-31 - Added tmpfs code that was originally in Test 01
# 6.0.0 - 2025-07-22 - Upgraded for more stringent shellcheck compliance
# 5.0.0 - 2025-07-19 - Script Review: Folder variables used consistently
# 4.2.1 - 2025-07-18 - Added timestamp to Test Suite Results footer
# 4.2.0 - 2025-07-18 - Added SVG generation for coverage table and test results; integrated SVG references in README.md generation
# 4.1.0 - 2025-07-14 - Added --sequential-groups option to run specific groups sequentially while others run in parallel
# 4.0.2 - 2025-07-14 - Added 100ms delay between parallel test launches to reduce startup contention during parallel execution
# 4.0.1 - 2025-07-07 - Fixed how individual test elapsed times are stored and accessed
# 4.0.1 - 2025-07-07 - Added missing shellcheck justifications
# 4.0.0 - 2025-07-04 - Added dynamic parallel execution with group-based batching for significant performance improvement
# 3.0.1 - 2025-07-03 - Enhanced --help to list test names, suppressed non-table output, updated history
# 3.0.0 - 2025-07-02 - Complete rewrite to use lib/ scripts, simplified orchestration approach

# Check for required HYDROGEN_ROOT environment variable
if [[ -z "${HYDROGEN_ROOT:-}" ]]; then
    echo "❌ Error: HYDROGEN_ROOT environment variable is not set"
    echo "Please set HYDROGEN_ROOT to the Hydrogen project's root directory"
    exit 1
fi                         

# Check for required HELIUM_ROOT environment variable
if [[ -z "${HELIUM_ROOT:-}" ]]; then
    echo "❌ Error: HELIUM_ROOT environment variable is not set"
    echo "Please set HELIUM_ROOT to the Helium project's root directory"
    exit 1
fi

set -euo pipefail

# Test configuration
TEST_NAME="Test Suite Orchestration"
TEST_ABBR="ORC"
TEST_NUMBER="00"
TEST_COUNTER=0
TEST_VERSION="8.5.1"
export TEST_NAME TEST_ABBR TEST_NUMBER TEST_VERSION
 
# shellcheck disable=SC1091 # Resolve path statically
source "${HYDROGEN_ROOT}/tests/lib/framework.sh"
# shellcheck disable=SC1091 # Resolve path statically
source "${HYDROGEN_ROOT}/tests/lib/coverage_reconcile.sh"
setup_orchestration_environment

# Commands used throughout the build system
commands=(
    "zsh" "sort" "bc" "jq" "nproc"
    "${PRINTF}" "${DATE}" "${FIND}" "${GREP}" "${SED}" "${AWK}" "${XARGS}" "${TAR}" "${TIMEOUT}" "${REALPATH}" "${DIRNAME}" "${MD5SUM}"   
    "brotli" "openssl" "${GIT}" "cmake" "gcc" "ninja" "${CLOC}"
    "tshark" "curl" "websocat" "wscat" "lsof" 
    "cppcheck" "shellcheck" "markdownlint" "eslint" "stylelint" "htmlhint" "xmlstarlet" "jsonlint" "swagger-cli" "luacheck" "jsonschema\-cli"
    "db2level" "mysql_config" "pg_config" "sqlite3" "lua" "sqruff"
    "${OH}" "${TABLES}" 
)

# Array to store results
declare -a results

# Cache directory
CACHE_CMD_DIR="${HOME}/.cache/hydrogen/commands"
mkdir -p "${CACHE_CMD_DIR}"
export CACHE_CMD_DIR

# SVG locations
# shellcheck disable=SC2154 # PROJECT_DIR defined externally in framework.sh
results_svg_path="${PROJECT_DIR}/images/COMPLETE.svg"
coverage_svg_path="${PROJECT_DIR}/images/COVERAGE.svg"

# shellcheck disable=SC2154 # PROJECT_DIR defined externally in framework.sh
pushd "${PROJECT_DIR}" > /dev/null || return 1

# Change to parent directory and update PATH once
export PATH="${PATH}:tests/lib"

print_subtest "${TEST_NUMBER}" "${TEST_COUNTER}" "Verifying command/version availability"

# Collect commands that need processing (cache misses)
to_process=()
cached=0
for cmd in "${commands[@]}"; do
    cache_file="${CACHE_CMD_DIR}/${cmd//\//_}"  # Replace forward slashes and spaces with underscores
    if [[ -f "${cache_file}" ]]; then
        # Read cached: format "path|version"
        IFS='|' read -r cached_path cached_version < "${cache_file}"
        current_path=$(command -v "${cmd}" 2>/dev/null || echo "")
        if [[ "${current_path}" = "${cached_path}" ]]; then
            cached=$((cached + 1))
            if [[ -n "${cached_version}" ]]; then
                results+=("0|${cmd##*/} @ ${cached_path}|${cached_version}")
            else
                results+=("0|${cmd##*/} @ ${cached_path}|no version found")
            fi
            continue
        fi
    fi
    to_process+=("${cmd}")
done

# Run version checks in parallel for misses using xargs with inlined logic
if [[ ${#to_process[@]} -gt 0 ]]; then
    # shellcheck disable=SC2016,SC2154 # Script within a script doesn't make shellcheck very happy
    while IFS= read -r line; do
        results+=("${line}")
    done < <("${PRINTF}" "%s\n" "${to_process[@]}" | "${XARGS}" -P 0 -I {} bash -c '
        cmd="{}"
        if command -v "${cmd}" >/dev/null 2>&1; then
            cmd_path=$(command -v "${cmd}" 2>/dev/null || echo "")
            version=$("${cmd_path}" --version 2>&1 | "${GREP}" -oE "[0-9]+\.[0-9]+([.-][0-9a-zA-Z]+)*" | head -n 1)
            if [ -n "${version}" ]; then
                echo "0|${cmd} @ ${cmd_path}|${version}"
            else
                version=$("${cmd_path}" -v 2>&1 | "${GREP}" -oE "[0-9]+\.[0-9]+([.-][0-9a-zA-Z]+)*" | head -n 1)
                if [ -n "${version}" ]; then
                    echo "0|${cmd} @ ${cmd_path}|${version}"
                else
                    version=$(type "${cmd_path}" | head -n 1)
                    echo "0|${cmd} @ ${cmd_path}|no version found (${version})"
                fi
            fi
            # Cache it: path|version
            cache_file="${CACHE_CMD_DIR}/${cmd//\//_}"
            if [ -n "${version}" ]; then
                echo "${cmd_path}|${version}" > "${cache_file}"
            else
                echo "${cmd_path}|" > "${cache_file}"
            fi
        else
            echo "1|${cmd}|Command not found"
        fi
    ' ) || true
fi

# Sort the results array based on the message field (field 2, after the first '|')
declare -a sorted_results
while IFS= read -r line; do
    sorted_results+=("${line}")
done < <("${PRINTF}" "%s\n" "${results[@]}" | sort -f -t'|' -k2 || true)

# Process sorted results array, emitting each as an INFO message (not PASS/FAIL)
# so that the single opening TEST remains paired with one final print_result.
missing_commands=0
for result in "${sorted_results[@]}"; do
    # Split result into status, message, and version (format: "status|message|version")
    IFS='|' read -r status message version <<< "${result}"
    if [[ "${status}" -ne 0 ]]; then
        missing_commands=$((missing_commands + 1))
    fi
    print_message "${TEST_NUMBER}" "${TEST_COUNTER}" "${message}: ${version}"
done

if [[ "${missing_commands}" -gt 0 ]]; then
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 1 "${missing_commands} command(s) not found"
else
    print_result "${TEST_NUMBER}" "${TEST_COUNTER}" 0 "All ${#sorted_results[@]} commands available (${cached} cached)"
fi
popd > /dev/null || return 1

dump_collected_output
clear_collected_output

# Arrays to track test results
declare -a TEST_NUMBERS
declare -a TEST_ABBREVS
declare -a TEST_VERSIONS
declare -a TEST_NAMES
declare -a TEST_SUBTESTS
declare -a TEST_PASSED
declare -a TEST_FAILED
declare -a TEST_ELAPSED

# Command line argument parsing
SKIP_TESTS=false
SEQUENTIAL_MODE=false
SEQUENTIAL_GROUPS=( 6 )  # Default to group 6 (tests 60-69) sequentially as these are preformance-related and generally need the space
TEST_ARGS=()
RANGE_SPEC=""

# Parse all arguments                                                  
for arg in "$@"; do
    case "${arg}" in
        --skip-tests)
            SKIP_TESTS=true
            ;;
        --sequential)
            SEQUENTIAL_MODE=true
            ;;
        --sequential-groups=*)
            # Parse comma-separated list of groups
            IFS=',' read -ra groups <<< "${arg#--sequential-groups=}"
            for group in "${groups[@]}"; do
                # Validate that group is a number
                if [[ "${group}" =~ ^[0-9]+$ ]]; then
                    SEQUENTIAL_GROUPS+=("${group}")
                else
                    echo "Error: Invalid group number '${group}'- Groups must be numeric"
                    exit 1
                fi
            done
            ;;
        --range=*) RANGE_SPEC+="${arg#--range=}," ;;
        --redisplay)
            REDISPLAY=true
            ;;
        --help|-h)
            # Help will be handled later
            ;;
        *)
            TEST_ARGS+=("${arg}")
            ;;
    esac
done

show_help() {
    echo "Usage: $0 [test_name1 test_name2 ...] [--skip-tests] [--redisplay] [--sequential] [--sequential-groups=M,N] [--range=START-END|N,N] [--help]"
    echo ""
    echo "Arguments:"
    echo "  test_name    Run specific tests (e.g., 01_compilation, 98_check_links)"
    echo ""
    echo "Options:"
    echo "  --skip-tests             Skip actual test execution, just show what tests would run"
    echo "  --redisplay              Skip test execution; re-show the saved final results table"
    echo "                           and re-run the coverage reconciliation/per-file discrepancy analysis"
    echo "  --sequential             Run tests sequentially instead of in parallel batches (default: parallel)"
    echo "  --sequential-groups=M,N  Run specific groups sequentially while others run in parallel"
    echo "  --range=START-END        Run tests by number: START-END and/or N,N (e.g. --range=30-34,39); combines with test names"
    echo "  --help                   Show this help message"
    echo ""
    echo "Available Tests:"
    for test_script in "${TEST_SCRIPTS[@]}"; do
        local test_name
        # shellcheck disable=SC2154 # SED defined externally in framework.sh
        test_name=$(basename "${test_script}" .sh | "${SED}" 's/test_//')
        echo "  ${test_name}"
    done
    echo ""
    echo "Held out of the default suite (name the test to run it):"
    echo "  71_database_diagrams           # Replays every migration per missing SVG"
    echo ""
    echo "Examples:"
    echo "  $0                             # Run all tests in parallel batches"
    echo "  $0 01_compilation              # Run specific test"
    echo "  $0 01_compilation 03_code_size # Run multiple tests"
    echo "  $0 --sequential                # Run all tests sequentially"
    echo "  $0 --sequential-groups=3       # Run group 3x (30-39) sequentially, others in parallel"
    echo "  $0 --sequential-groups=3,4     # Run groups 3x and 4x sequentially, others in parallel"
    echo "  $0 --range=30-49              # Run tests 30 through 49"
    echo "  $0 --range=30,32,39           # Run tests 30, 32 and 39"
    echo "  $0 --redisplay                 # Re-show final table + coverage analysis from last run (no re-run)"
    echo ""
    exit 0
}

# Get list of all test scripts, excluding test_00_all.sh 
TEST_SCRIPTS=()

# Add all other tests except 00
# shellcheck disable=SC2154 # Defined externally in framework.sh
while IFS= read -r script; do
    if [[ "${script}" == *"test_00_all.sh" ]]; then
        continue
    fi
    # Test 71 runs lua once per earlier migration for every missing SVG.
    # That saturates the CPU. The full suite skips it until get_diagram.sh
    # walks each engine once. A named test, or --range that includes 71,
    # still runs it through run_specific_test.
    if [[ ${#TEST_ARGS[@]} -eq 0 && "${script}" == *"test_71_database_diagrams.sh" ]]; then
        continue
    fi
    TEST_SCRIPTS+=("${script}")
done < <("${FIND}" "${SCRIPT_DIR}" -name "test_*.sh" -type f | sort || true)

# Expand --range=30-34,39 style specs into test names (inclusive, test order; combines with named tests)
if [[ -n "${RANGE_SPEC}" ]]; then
    IFS=, read -ra range_parts <<< "${RANGE_SPEC}"
    for range_part in "${range_parts[@]}"; do
        [[ "${range_part}" =~ ^[0-9]+(-[0-9]+)?$ ]] || { echo "Error: Invalid --range '${range_part}' (e.g. --range=30-34,39)"; exit 1; }
    done
    range_matches=0
    for script in "${TEST_SCRIPTS[@]}"; do
        range_name=$(basename "${script}" .sh); range_name="${range_name#test_}"; range_num=$((10#${range_name%%_*}))
        for range_part in "${range_parts[@]}"; do
            lo=$((10#${range_part%-*})); hi=$((10#${range_part#*-}))
            if (( range_num >= (lo < hi ? lo : hi) && range_num <= (lo < hi ? hi : lo) )); then TEST_ARGS+=("${range_name}"); range_matches=$((range_matches + 1)); break; fi
        done
    done
    (( range_matches > 0 )) || { echo "Error: No tests found for --range=${RANGE_SPEC%,}"; exit 1; }
fi

# Help is handled here (after TEST_SCRIPTS is built); --skip-tests is already parsed above
[[ " $* " == *" --help "* || " $* " == *" -h "* ]] && show_help

# Function to run a single test and capture results
run_single_test() {
    local test_script="$1"
    local test_name
    local test_abbrev
    local test_number
    local test_version
    # Extract test number from script filename
    # shellcheck disable=SC2016,SC2154 # Using single quotes on purpose to avoid escaping issues
    {
        read -r test_name
        read -r test_abbrev
        read -r test_number
        read -r test_version
    } < <("${AWK}" -F= '
            /^TEST_NAME=/ {gsub(/"/, "", $2); print $2}
            /^TEST_ABBR=/ {gsub(/"/, "", $2); print $2}
            /^TEST_NUMBER=/ {gsub(/"/, "", $2); print $2}
            /^TEST_VERSION=/ {gsub(/"/, "", $2); print $2}
        ' "${test_script}" || true)
    # Handle skip mode
    if [[ "${SKIP_TESTS}" = true ]]; then
        # Store skipped test results (don't print "Would run" message)
        TEST_NUMBERS+=("${test_number}")
        TEST_ABBREVS+=("${test_abbrev}")
        TEST_NAMES+=("${test_name}")
        TEST_VERSIONS+=("${test_version}")
        TEST_SUBTESTS+=(1)
        TEST_PASSED+=(0)
        TEST_FAILED+=(0)
        TEST_ELAPSED+=("0")
        return 0
    fi
    # Source the test script instead of running it as a separate process
    # shellcheck disable=SC1090  # Can't follow non-constant source
    source "${test_script}"
    local exit_code=$?
    # Extract test results from subtest file or use defaults
    local total_subtests=1 
    local passed_subtests=0 
    local elapsed_formatted="0.000"
    local latest_subtest_file
    local test_name_for_file
    test_name_for_file="${test_abbrev}"
    # shellcheck disable=SC2154 # RESULTS_DIR defined externally in framework.sh
    latest_subtest_file=$("${FIND}" "${RESULTS_DIR}" -name "test_${test_number}_*.txt" -type f 2>/dev/null | sort -r | head -1 || true)
    if [[ -n "${latest_subtest_file}" ]] && [[ -f "${latest_subtest_file}" ]]; then
        IFS=',' read -r total_subtests passed_subtests test_name file_elapsed_time test_abbrev test_version < "${latest_subtest_file}" 2>/dev/null || {
            passed_subtests=$([[ ${exit_code} -eq 0 ]] && echo 1 || echo 0); test_name="${test_name_for_file}"; file_elapsed_time="0.000"; 
        }
        elapsed_formatted="${file_elapsed_time}"
    else
        passed_subtests=$([[ ${exit_code} -eq 0 ]] && echo 1 || echo 0); test_name="${test_name_for_file}"
        [[ -t 1 ]] && echo "Warning: No subtest result file found for test ${test_number}"
    fi
    # Calculate failed subtests
    local failed_subtests=$((total_subtests - passed_subtests))
    # Store results
    TEST_NUMBERS+=("${test_number}")
    TEST_ABBREVS+=("${test_abbrev}")
    TEST_NAMES+=("${test_name}")
    TEST_VERSIONS+=("${test_version}")
    TEST_SUBTESTS+=("${total_subtests}")
    TEST_PASSED+=("${passed_subtests}")
    TEST_FAILED+=("${failed_subtests}")
    TEST_ELAPSED+=("${elapsed_formatted}")
    return "${exit_code}"
}

# Function to run a single test in parallel mode with output capture
run_single_test_parallel() {
    local test_script="$1"
    local temp_result_file="$2"
    local temp_output_file="$3"
    local test_number
    local test_name
    # Extract test number from script filename
    test_number=$(basename "${test_script}" .sh | "${SED}" 's/test_//' | "${SED}" 's/_.*//' || true)
    test_name=""
    # Capture all output from the test
    {
        # Source the test script instead of running it as a separate process
        # shellcheck disable=SC1090  # Can't follow non-constant source
        source "${test_script}"
    } > "${temp_output_file}" 2>&1
    local exit_code=$?
    # Don't calculate elapsed time here either - use file's elapsed time for consistency. This ensures parallel execution also uses single source of truth
    local elapsed_formatted="0.000"
    # Look for subtest results file written by the individual test
    local total_subtests=1
    local passed_subtests=0
    local test_name_for_file
    test_name_for_file=$(basename "${test_script}" .sh | "${SED}" 's/test_[0-9]*_//' | tr '_' ' ' | "${SED}" 's/\b\w/\U&/g' || true)
    # Find the most recent subtest file for this test
    local latest_subtest_file
    latest_subtest_file=$("${FIND}" "${RESULTS_DIR}" -name "test_${test_number}_*.txt" -type f 2>/dev/null | sort -r | head -1 || true)
    if [[ -n "${latest_subtest_file}" ]] && [[ -f "${latest_subtest_file}" ]]; then
        # Read subtest results, test name, and elapsed time from the file
        IFS=',' read -r total_subtests passed_subtests test_name file_elapsed_time test_abbrev test_version < "${latest_subtest_file}" 2>/dev/null || {
            total_subtests=1
            passed_subtests=$([[ ${exit_code} -eq 0 ]] && echo 1 || echo 0)
            test_name="${test_name_for_file}"
            file_elapsed_time="0.000"
        }
        # Use file elapsed time - SINGLE SOURCE OF TRUTH from log_output.sh
        elapsed_formatted="${file_elapsed_time}"
    else
        # Default based on exit code if no file found
        total_subtests=1
        passed_subtests=$([[ ${exit_code} -eq 0 ]] && echo 1 || echo 0)
        test_name="${test_name_for_file}"
        elapsed_formatted="0.000"
    fi
    # Calculate failed subtests
    local failed_subtests=$((total_subtests - passed_subtests))
    # Write results to temporary file for collection by main process
    echo "${test_number}|${test_name}|${total_subtests}|${passed_subtests}|${failed_subtests}|${elapsed_formatted}|${test_abbrev}|${test_version}|${exit_code}" > "${temp_result_file}"
    return "${exit_code}"
}

# Function to run a specific test by name
run_specific_test() {
    local test_name="$1"
    local test_script="${SCRIPT_DIR}/test_${test_name}.sh"
    
    if [[ ! -f "${test_script}" ]]; then
        echo "Error: Test script not found: ${test_script}"
        echo "Available tests:"
        "${FIND}" "${SCRIPT_DIR}" -name "test_*.sh" -not -name "test_00_all.sh" | sort | while read -r script; do
            local name
            name=$(basename "${script}" .sh | "${SED}" 's/test_//')
            echo "  ${name}"
        done || true
        return 1
    fi
    
    # Return code is generated by run_single_test
    run_single_test "${test_script}"
    
}

# Function to run all tests in parallel batches
run_all_tests_parallel() {
    local overall_exit_code=0
    
    # Create associative array to group tests by tens digit
    declare -A test_groups
    
    # Group tests dynamically by tens digit
    for test_script in "${TEST_SCRIPTS[@]}"; do
        local test_number
        test_number=$(basename "${test_script}" .sh | "${SED}" 's/test_//' | "${SED}" 's/_.*//' || true)
        local group=$((test_number / 10))
        
        if [[ -z "${test_groups[${group}]:-}" ]]; then
            test_groups[${group}]="${test_script}"
        else
            test_groups[${group}]="${test_groups[${group}]} ${test_script}"
        fi
    done
    
    # Execute groups in numerical order
    for group in $("${PRINTF}" '%s\n' "${!test_groups[@]}" | sort -n || true); do
        # shellcheck disable=SC2206  # We want word splitting here for the array
        local group_tests=(${test_groups[${group}]})
        
        # Check if this group should run sequentially
        local run_sequential=false
        for sequential_group in "${SEQUENTIAL_GROUPS[@]}"; do
            if [[ "${group}" = "${sequential_group}" ]]; then
                run_sequential=true
                break
            fi
        done
        
        # Handle skip mode
        if [[ "${SKIP_TESTS}" = true ]]; then
            for test_script in "${group_tests[@]}"; do
                run_single_test "${test_script}"
            done
            continue
        fi
        
        # If group should run sequentially, run all tests one by one
        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if [[ "${run_sequential}" = true ]]; then
            for test_script in "${group_tests[@]}"; do
                if ! run_single_test "${test_script}"; then
                    overall_exit_code=1
                fi
            done
            continue
        fi
            
        # If only one test in group, run it normally
        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if [[ ${#group_tests[@]} -eq 1 ]]; then
            if ! run_single_test "${group_tests[0]}"; then
                overall_exit_code=1
            fi
            continue
        fi
        
        # Multiple tests in group: run first one live, others in background
        local first_test="${group_tests[0]}"
        local remaining_tests=("${group_tests[@]:1}")
        
        # Create temporary files for background tests
        local temp_result_files=()
        local temp_output_files=()
        local pids=()
        
        # Start background tests (all except first)
        for test_script in "${remaining_tests[@]}"; do
            local temp_result_file
            local temp_output_file
            local test_number
            test_number=$(basename "${test_script}" .sh | "${SED}" 's/test_//' | "${SED}" 's/_.*//' || true)

            # shellcheck disable=SC2154 # TIMESTAMP defined in framework.sh
            temp_result_file="${RESULTS_DIR}/test_${test_number}_${TIMESTAMP}_output.txt"
            temp_output_file="${RESULTS_DIR}/test_${test_number}_${TIMESTAMP}_output.log"
            mkdir -p "${RESULTS_DIR}"

            temp_result_files+=("${temp_result_file}")
            temp_output_files+=("${temp_output_file}")
            
            # Run test in background
            run_single_test_parallel "${test_script}" "${temp_result_file}" "${temp_output_file}" &
            pids+=($!)
        done
        
        # Run first test in foreground (shows output immediately)
        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if ! run_single_test "${first_test}"; then
            overall_exit_code=1
        fi
        
        # Wait for all background tests to complete
        for i in "${!pids[@]}"; do
            if ! wait "${pids[${i}]}"; then
                overall_exit_code=1
            fi
        done
        
        # Display outputs from background tests in order
        for i in "${!remaining_tests[@]}"; do
            local temp_output_file="${temp_output_files[${i}]}"
            if [[ -f "${temp_output_file}" ]] && [[ -s "${temp_output_file}" ]]; then
                # Display the captured output
                cat "${temp_output_file}"
            fi
        done
        
        # Collect results from background tests
        for i in "${!remaining_tests[@]}"; do
            local temp_result_file="${temp_result_files[${i}]}"
            if [[ -f "${temp_result_file}" ]] && [[ -s "${temp_result_file}" ]]; then
                # Read results from temporary file
                IFS='|' read -r test_number test_name total_subtests passed_subtests failed_subtests elapsed_formatted test_abbr test_version exit_code< "${temp_result_file}"
                
                # Store results in global arrays
                TEST_NUMBERS+=("${test_number}")
                TEST_ABBREVS+=("${test_abbr}")
                TEST_VERSIONS+=("${test_version}")
                TEST_NAMES+=("${test_name}")
                TEST_SUBTESTS+=("${total_subtests}")
                TEST_PASSED+=("${passed_subtests}")
                TEST_FAILED+=("${failed_subtests}")
                TEST_ELAPSED+=("${elapsed_formatted}")
            fi
        done
        
        # Clear arrays for next group
        temp_result_files=()
        temp_output_files=()
        pids=()
    done
    
    return "${overall_exit_code}"
}

# Function to run all tests (sequential - original behavior)
run_all_tests() {
    local overall_exit_code=0
    
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    for test_script in "${TEST_SCRIPTS[@]}"; do
        if ! run_single_test "${test_script}"; then
            overall_exit_code=1
        fi
    done
    
    return "${overall_exit_code}"
}

# Execute tests based on command line arguments
OVERALL_EXIT_CODE=0

# Redisplay mode: skip all test execution and the (in-memory) results-table
# rebuild. The final results table and coverage reconciliation read only from
# artifacts already persisted in RESULTS_DIR by the previous full run, so this
# re-shows them without re-running any tests.
if [[ "${REDISPLAY:-false}" = true ]]; then
    local_results_table_file="${RESULTS_DIR}/results_table.txt"
    local_coverage_table_file="${RESULTS_DIR}/coverage_table.txt"
    echo ""
    echo "═════════════════════════════════════════════════════════════════════════════════════════════════════════"
    echo "RE-DISPLAY MODE — final results table + coverage reconciliation (no re-run)"
    echo "═════════════════════════════════════════════════════════════════════════════════════════════════════════"
    echo ""
    if [[ -f "${local_results_table_file}" ]]; then
        cat "${local_results_table_file}"
    else
        echo "No saved results table found at ${local_results_table_file}"
    fi
    echo ""
    reconcile_coverage_percentages "${local_results_table_file}" "${local_coverage_table_file}"
    exit 0
fi

# If no specific tests provided, run all tests
if [[ ${#TEST_ARGS[@]} -eq 0 ]]; then
    # Choose execution mode based on --sequential flag
    if [[ "${SEQUENTIAL_MODE}" = true ]]; then
        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if ! run_all_tests; then
            OVERALL_EXIT_CODE=1
        fi
    else
        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if ! run_all_tests_parallel; then
            OVERALL_EXIT_CODE=1
        fi
    fi
else
    # Process each test argument (always sequential for specific tests)
    # shellcheck disable=SC2310 # We want to continue even if the test fails
    for test_arg in "${TEST_ARGS[@]+"${TEST_ARGS[@]}"}"; do
        # Check if it's a specific test name
        # shellcheck disable=SC2310 # We want to continue even if the test fails
        if ! run_specific_test "${test_arg}"; then
            OVERALL_EXIT_CODE=1
        fi
    done
fi

# Suite boundary: nuclear straggler sweep after every test has finished.
# Individual tests only kill PIDs in their own ownership file.
if declare -f kill_all_test_hydrogens >/dev/null 2>&1; then
    kill_all_test_hydrogens
else
    pkill -9 -f hydrogen_test_ || true
fi

# Clean up any remaining core files
rm -rf "${PROJECT_DIR}"/*.core.* 2>/dev/null || true

# Get build number from hydrogen version
VERSION_FULL=$("${PROJECT_DIR}"/hydrogen --version 2>/dev/null || echo "?")
BUILD_NUMBER=$(echo "${VERSION_FULL}" | grep -oE "ver [0-9]+\.[0-9]+\.[0-9]+\.[0-9]+" | grep -oE "[0-9]+$" || echo "?")

# Force coverage recalculation by removing cache marker files
rm -f "${BUILD_DIR}/unity_coverage_marker" "${BUILD_DIR}/blackbox_coverage_marker" 2>/dev/null || true

# Run coverage table FIRST to recalculate all coverage values
# Save coverage table output to file and display to console using tee
coverage_table_file="${RESULTS_DIR}/coverage_table.txt"
# shellcheck disable=SC2154 # COVERAGE defined externally in framework.sh
/usr/bin/env -i HYDROGEN_ROOT="${HYDROGEN_ROOT}" HELIUM_ROOT="${HELIUM_ROOT}" bash -c "${COVERAGE}" | tee "${coverage_table_file}" || true

# NOW get coverage percentages for display (after they've been recalculated by coverage_table.sh)
UNITY_COVERAGE=$(get_unity_coverage)
BLACKBOX_COVERAGE=$(get_blackbox_coverage)
COMBINED_COVERAGE=$(get_combined_coverage)

# Calculate total elapsed time
# shellcheck disable=SC2154 # DATE defined externally in framework.sh   
END_TIME=$("${DATE}" +%s.%N 2>/dev/null)
# shellcheck disable=SC2154 # START_TIME defined externally in framework.sh
if [[ "${START_TIME}" =~ \. ]] && [[ "${END_TIME}" =~ \. ]]; then
    TOTAL_ELAPSED=$(echo "${END_TIME} - ${START_TIME}" | bc 2>/dev/null || echo "0")
    # Ensure TOTAL_ELAPSED is not empty or starts with a dot
    if [[ -z "${TOTAL_ELAPSED}" || "${TOTAL_ELAPSED}" =~ ^\. ]]; then
        TOTAL_ELAPSED="0"
    fi
else
    TOTAL_ELAPSED=$((END_TIME - START_TIME))
fi

# Calculate total running time (sum of all test execution times)
TOTAL_RUNNING_TIME=0
for i in "${!TEST_ELAPSED[@]}"; do
    elapsed_time="${TEST_ELAPSED[${i}]}"
    # Handle elapsed times that might start with a dot (e.g., ".460")
    if [[ "${elapsed_time}" =~ ^\. ]]; then
        elapsed_time="0${elapsed_time}"
    fi
    if [[ "${elapsed_time}" =~ ^[0-9]+(\.[0-9]+)?$ ]]; then
        TOTAL_RUNNING_TIME=$(echo "${TOTAL_RUNNING_TIME} + ${elapsed_time}" | bc)
    fi
done

# Let's come up with a number that represents how much code is in our test suite
# shellcheck disable=SC2154 # GREP defined externally in framework.sh
SCRIPT_SCALE=$(env LC_ALL=en_US.UTF_8 "${PRINTF}" "%'d" "$(cd "${SCRIPT_DIR}" && "${FIND}" . -type f -name "*.sh" -exec "${GREP}" -vE '^\s*(#|$)' {} + | wc -l)" || true)

# Format both times as HH:MM:SS.ZZZ
TOTAL_ELAPSED_FORMATTED=$(format_time_duration "${TOTAL_ELAPSED}")
TOTAL_RUNNING_TIME_FORMATTED=$(format_time_duration "${TOTAL_RUNNING_TIME}")

# README.md is updated by individual tests (Test 98 generates SVGs)
# No need to update README from orchestrator

# Create layout JSON string
# shellcheck disable=SC2154 # TC_ORC_DSP defined externally in framework.sh
layout_json_content='{
    "title": "{BOLD}{WHITE}Test Suite Results for Build '"${BUILD_NUMBER}"' {RED}——— {BOLD}{CYAN}Unity{WHITE} '"${UNITY_COVERAGE}"'% {RED}——— {BOLD}{CYAN}Blackbox{WHITE} '"${BLACKBOX_COVERAGE}"'% {RED}——— {BOLD}{CYAN}Combined{WHITE} '"${COMBINED_COVERAGE}"'%{RESET}",
    "footer": "{CYAN}Elapsed{WHITE} '"${TOTAL_ELAPSED_FORMATTED}"' {RED}——— {CYAN}Cumulative{WHITE} '"${TOTAL_RUNNING_TIME_FORMATTED}"' {RED}——— {CYAN}Generated{WHITE} '"${TIMESTAMP_DISPLAY}"'{RESET}",
    "footer_position": "right",
    "columns": [
        {
            "header": "Group",
            "key": "group",
            "datatype": "int",
            "width": 5,
            "visible": false,
            "break": true
        },
        {
            "header": "Test #",
            "key": "test_id",
            "datatype": "text",
            "width": 8,
            "summary": "count",
	        "justification": "right"
        },
        {
            "header": "Test Name (Test Suite LOC: '"${SCRIPT_SCALE})"'",
            "key": "test_name",
            "datatype": "text",
            "width": 52,
            "justification": "left"
        },
        {
            "header": "Version",
            "key": "test_version",
            "datatype": "text",
            "width": 9,
            "justification": "left"
        },
        {
            "header": "Tests",
            "key": "tests",
            "datatype": "num",
            "width": 7,
            "justification": "right",
            "summary": "sum"
        },
        {
            "header": "Pass",
            "key": "pass",
            "datatype": "num",
            "width": 7,
            "justification": "right",
            "summary": "sum"
        },
        {
            "header": "Fail",
            "key": "fail",
            "datatype": "num",
            "width": 7,
            "justification": "right",
            "summary": "sum"
        },
        {
            "header": "Duration",
            "key": "elapsed",
            "datatype": "float",
            "width": 11,
            "justification": "right",
            "summary": "sum"
        }
    ]
}'

# Create data JSON string
data_json_content="["
for i in "${!TEST_NUMBERS[@]}"; do
    test_id="${TEST_NUMBERS[${i}]}-${TEST_ABBREVS[${i}]}"
    test_name_adjusted="${TEST_NAMES[${i}]}"
    test_name_adjusted=${test_name_adjusted//\{COMMA\}/,}

    # Calculate group (tens digit) from test number
    group=$((${TEST_NUMBERS[${i}]} / 10))
    
    if [[ "${i}" -gt 0 ]]; then
        data_json_content+=","
    fi
    data_json_content+='
    {
        "group": '"${group}"',
        "test_id": "'"${test_id}"'",
        "test_name": "'${test_name_adjusted}'",
        "test_version": "'"${TEST_VERSIONS[${i}]}"'",
        "tests": '"${TEST_SUBTESTS[${i}]}"',
        "pass": '"${TEST_PASSED[${i}]}"',
        "fail": '"${TEST_FAILED[${i}]}"',
        "elapsed": '"${TEST_ELAPSED[${i}]}"'
    }'
done
data_json_content+="]"

# Use tables executable to render the summary table
layout_json="${RESULTS_DIR}/results_layout.json"
data_json="${RESULTS_DIR}/results_data.json"

echo "${layout_json_content}" > "${layout_json}"
echo "${data_json_content}" > "${data_json}"

# Save test results table output to file and display to console using tee
results_table_file="${RESULTS_DIR}/results_table.txt"
# run_tables_checked() (log_output.sh) warns loudly if tables fails; never abort the rest of test 00
tables_rc=0
# shellcheck disable=SC2310 # failure is reported by run_tables_checked and handled below
run_tables_checked "${layout_json}" "${data_json}" | tee "${results_table_file}" || tables_rc=$?
if [[ "${tables_rc}" -ne 0 ]]; then
    echo -e "\033[0;31m⚠️  WARNING: Test 00 results table was not rendered (tables exit code ${tables_rc}); continuing with coverage, cloc and metrics\033[0m"
    echo -e "\033[0;31m    Re-render with: ${TABLES} ${layout_json} ${data_json}\033[0m"
fi

# Compare Results vs Coverage table percentages; advise DISCREPANCY updates if they differ
reconcile_coverage_percentages "${results_table_file}" "${coverage_table_file}"

# Check for Unity test failures and display them if any exist
UNITY_FAILURES_FILE="${RESULTS_DIR}/unity_failures.txt"
if [[ -f "${UNITY_FAILURES_FILE}" ]] && [[ -s "${UNITY_FAILURES_FILE}" ]]; then
    echo ""
    echo "⚠️  Unity Test Failures Detected:"
    echo "The following Unity test executables failed:"
    cat "${UNITY_FAILURES_FILE}"
    echo ""
fi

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

# Generate SVGs from generated tables.
# Oh v1.009 can abort (munmap_chunk / exit 134) on large ANSI coverage tables;
# fall back to a plain-text render so COVERAGE.svg is never left stale for email.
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

exit "${OVERALL_EXIT_CODE}"
