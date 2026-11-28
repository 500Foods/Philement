/*
 * Unity Test File: Logging Configuration Tests
 * This file contains unit tests for the load_logging_config function
 * from src/config/config_logging.c
 */

// Standard project header plus Unity Framework header
#include <src/hydrogen.h>
#include <unity.h>

// Include necessary headers for the module being tested
#include <src/config/config_logging.h>
#include <src/config/config.h>

// Forward declarations for functions being tested
bool load_logging_config(json_t* root, AppConfig* config);
void cleanup_logging_config(LoggingConfig* config);
void dump_logging_config(const LoggingConfig* config);
const char* config_logging_get_level_name(const LoggingConfig* config, int level);

// Forward declarations for test functions
void test_load_logging_config_null_root(void);
void test_load_logging_config_empty_json(void);
void test_load_logging_config_basic_fields(void);
void test_cleanup_logging_config_null_pointer(void);
void test_cleanup_logging_config_empty_config(void);
void test_cleanup_logging_config_with_data(void);
void test_dump_logging_config_null_pointer(void);
void test_dump_logging_config_basic(void);
void test_config_logging_get_level_name(void);
void test_load_logging_config_env_sets_unspecified_defaults(void);
void test_load_logging_config_explicit_default_level_wins_over_env(void);

// Isolate HYDROGEN_LOG_LEVEL so default-level assertions are not affected
// by the caller's environment. load_logging_config re-reads the env var.
static char saved_hydrogen_log_level[32];
static int had_hydrogen_log_level;

void setUp(void) {
    const char* env = getenv("HYDROGEN_LOG_LEVEL");
    had_hydrogen_log_level = (env != NULL);
    if (had_hydrogen_log_level) {
        snprintf(saved_hydrogen_log_level, sizeof(saved_hydrogen_log_level), "%s", env);
    }
    unsetenv("HYDROGEN_LOG_LEVEL");
    startup_log_level = LOG_LEVEL_TRACE;
}

void tearDown(void) {
    if (had_hydrogen_log_level) {
        setenv("HYDROGEN_LOG_LEVEL", saved_hydrogen_log_level, 1);
    } else {
        unsetenv("HYDROGEN_LOG_LEVEL");
    }
    startup_log_level = LOG_LEVEL_TRACE;
}

// ===== PARAMETER VALIDATION TESTS =====

void test_load_logging_config_null_root(void) {
    AppConfig config = {0};
    initialize_config_defaults(&config);

    // Test with NULL root - should handle gracefully and use defaults
    bool result = load_logging_config(NULL, &config);

    // Function should initialize defaults and return success even with NULL root
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_TRUE(config.logging.console.enabled);  // Default is enabled
    TEST_ASSERT_EQUAL(0, config.logging.console.default_level);  // Default level is TRACE (0)
    TEST_ASSERT_EQUAL(7, config.logging.level_count);  // Should have 7 priority levels

    cleanup_logging_config(&config.logging);
}

void test_load_logging_config_empty_json(void) {
    AppConfig config = {0};
    initialize_config_defaults(&config);

    json_t* root = json_object();

    bool result = load_logging_config(root, &config);

    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_TRUE(config.logging.console.enabled);  // Default is enabled
    TEST_ASSERT_EQUAL(0, config.logging.console.default_level);  // Default level is TRACE (0)
    TEST_ASSERT_TRUE(config.logging.file.enabled);  // Default is enabled
    TEST_ASSERT_EQUAL(1, config.logging.file.default_level);  // Default level is DEBUG (1)
    TEST_ASSERT_EQUAL(7, config.logging.level_count);  // Should have 7 priority levels

    json_decref(root);
    cleanup_logging_config(&config.logging);
}

// ===== BASIC FIELD TESTS =====

void test_load_logging_config_basic_fields(void) {
    AppConfig config = {0};
    initialize_config_defaults(&config);

    json_t* root = json_object();
    json_t* logging_section = json_object();
    json_t* console_section = json_object();

    // Set up basic logging configuration
    json_object_set(console_section, "Enabled", json_false());
    json_object_set(console_section, "DefaultLevel", json_integer(1));
    json_object_set(logging_section, "Console", console_section);
    json_object_set(root, "Logging", logging_section);

    bool result = load_logging_config(root, &config);

    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_FALSE(config.logging.console.enabled);
    TEST_ASSERT_EQUAL(1, config.logging.console.default_level);

    json_decref(root);
    cleanup_logging_config(&config.logging);
}

// ===== CLEANUP FUNCTION TESTS =====

void test_cleanup_logging_config_null_pointer(void) {
    // Test cleanup with NULL pointer - should handle gracefully
    cleanup_logging_config(NULL);
    // No assertions needed - function should not crash
}

void test_cleanup_logging_config_empty_config(void) {
    LoggingConfig config = {0};

    // Test cleanup on empty/uninitialized config
    cleanup_logging_config(&config);

    // Config should be zeroed out
    TEST_ASSERT_EQUAL(0, config.level_count);
    TEST_ASSERT_NULL(config.levels);
}

void test_cleanup_logging_config_with_data(void) {
    LoggingConfig config = {0};

    // Initialize with some test data
    config.level_count = 1;
    config.levels = calloc(1, sizeof(LogLevel));
    if (config.levels) {
        config.levels[0].name = strdup("TEST");
        config.levels[0].value = 1;
    }

    // Initialize console destination
    config.console.enabled = true;
    config.console.subsystem_count = 1;
    config.console.subsystems = calloc(1, sizeof(LoggingSubsystem));
    if (config.console.subsystems) {
        config.console.subsystems[0].name = strdup("TestSubsystem");
        config.console.subsystems[0].level = 2;
    }

    // Cleanup should free all allocated memory
    cleanup_logging_config(&config);

    // Config should be zeroed out
    TEST_ASSERT_EQUAL(0, config.level_count);
    TEST_ASSERT_NULL(config.levels);
    TEST_ASSERT_EQUAL(0, config.console.subsystem_count);
    TEST_ASSERT_NULL(config.console.subsystems);
}

// ===== DUMP FUNCTION TESTS =====

void test_dump_logging_config_null_pointer(void) {
    // Test dump with NULL pointer - should handle gracefully
    dump_logging_config(NULL);
    // No assertions needed - function should not crash
}

void test_dump_logging_config_basic(void) {
    LoggingConfig config = {0};

    // Initialize with test data
    config.level_count = 1;
    config.levels = calloc(1, sizeof(LogLevel));
    if (config.levels) {
        config.levels[0].name = strdup("TEST");
        config.levels[0].value = 1;
    }

    config.console.enabled = true;
    config.console.default_level = 2;

    // Dump should not crash and handle the data properly
    dump_logging_config(&config);

    // Clean up
    cleanup_logging_config(&config);
}

// ===== LEVEL NAME FUNCTION TESTS =====

void test_config_logging_get_level_name(void) {
    LoggingConfig config = {0};

    // Initialize with test data
    config.level_count = 2;
    config.levels = calloc(2, sizeof(LogLevel));
    if (config.levels) {
        config.levels[0].name = strdup("TRACE");
        config.levels[0].value = 0;
        config.levels[1].name = strdup("DEBUG");
        config.levels[1].value = 1;
    }

    // Test getting level names
    const char* name0 = config_logging_get_level_name(&config, 0);
    TEST_ASSERT_EQUAL_STRING("TRACE", name0);

    const char* name1 = config_logging_get_level_name(&config, 1);
    TEST_ASSERT_EQUAL_STRING("DEBUG", name1);

    // Test non-existent level
    const char* name_invalid = config_logging_get_level_name(&config, 99);
    TEST_ASSERT_NULL(name_invalid);

    // Clean up
    cleanup_logging_config(&config);
}

// ===== HYDROGEN_LOG_LEVEL DEFAULT PRECEDENCE =====

void test_load_logging_config_env_sets_unspecified_defaults(void) {
    AppConfig config = {0};
    json_t* root = json_object();
    TEST_ASSERT_NOT_NULL(root);

    setenv("HYDROGEN_LOG_LEVEL", "STATE", 1);

    bool result = load_logging_config(root, &config);
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE, startup_log_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE, config.logging.console.default_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE, config.logging.file.default_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE, config.logging.database.default_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE, config.logging.notify.default_level);

    // Built-in Startup/Shutdown entries inherit the dest default
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE,
                      get_subsystem_level_console(&config.logging, "Startup"));
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE,
                      get_subsystem_level_console(&config.logging, "Shutdown"));
    // Unknown subsystems also use the dest default (not a hardcoded DEBUG)
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE,
                      get_subsystem_level_console(&config.logging, "Config"));
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE,
                      get_subsystem_level_file(&config.logging, "Config"));

    cleanup_logging_config(&config.logging);
    json_decref(root);
}

void test_load_logging_config_explicit_default_level_wins_over_env(void) {
    AppConfig config = {0};
    json_t* root = json_object();
    json_t* logging = json_object();
    json_t* console = json_object();
    json_t* file = json_object();
    json_t* console_subs = json_object();
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_NOT_NULL(logging);
    TEST_ASSERT_NOT_NULL(console);
    TEST_ASSERT_NOT_NULL(file);
    TEST_ASSERT_NOT_NULL(console_subs);

    // Env is QUIET; explicit Console.DefaultLevel=2 and one subsystem must win.
    // File/Database/Notify have no explicit level and must follow the env.
    setenv("HYDROGEN_LOG_LEVEL", "QUIET", 1);
    json_object_set_new(console, "DefaultLevel", json_integer(LOG_LEVEL_STATE));
    json_object_set_new(console_subs, "Database", json_integer(LOG_LEVEL_ERROR));
    json_object_set_new(console, "Subsystems", console_subs);
    json_object_set_new(logging, "Console", console);
    json_object_set_new(logging, "File", file);
    json_object_set_new(root, "Logging", logging);

    bool result = load_logging_config(root, &config);
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_EQUAL(LOG_LEVEL_QUIET, startup_log_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE, config.logging.console.default_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_QUIET, config.logging.file.default_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_QUIET, config.logging.database.default_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_QUIET, config.logging.notify.default_level);
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE,
                      get_subsystem_level_console(&config.logging, "Startup"));
    TEST_ASSERT_EQUAL(LOG_LEVEL_ERROR,
                      get_subsystem_level_console(&config.logging, "Database"));
    TEST_ASSERT_EQUAL(LOG_LEVEL_STATE,
                      get_subsystem_level_console(&config.logging, "Config"));

    cleanup_logging_config(&config.logging);
    json_decref(root);
}

// ===== MAIN TEST RUNNER =====

int main(void) {
    UNITY_BEGIN();

    // Parameter validation tests
    RUN_TEST(test_load_logging_config_null_root);
    RUN_TEST(test_load_logging_config_empty_json);

    // Basic field tests
    RUN_TEST(test_load_logging_config_basic_fields);

    // Cleanup function tests
    RUN_TEST(test_cleanup_logging_config_null_pointer);
    RUN_TEST(test_cleanup_logging_config_empty_config);
    RUN_TEST(test_cleanup_logging_config_with_data);

    // Dump function tests
    RUN_TEST(test_dump_logging_config_null_pointer);
    RUN_TEST(test_dump_logging_config_basic);

    // Level name function tests
    RUN_TEST(test_config_logging_get_level_name);
    RUN_TEST(test_load_logging_config_env_sets_unspecified_defaults);
    RUN_TEST(test_load_logging_config_explicit_default_level_wins_over_env);

    return UNITY_END();
}
