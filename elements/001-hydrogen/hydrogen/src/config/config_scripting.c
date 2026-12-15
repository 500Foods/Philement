/*
 * Scripting Configuration Implementation
 *
 * Implements the configuration handlers for the scripting subsystem,
 * including JSON parsing and environment variable handling. The subsystem
 * is disabled by default; enabling requires explicit configuration.
 */

 // Global includes
#include <src/hydrogen.h>

// Local includes
#include "config_scripting.h"
#include "config_utils.h"

// Load scripting configuration from JSON
bool load_scripting_config(json_t* root, AppConfig* config) {
    bool success = true;
    ScriptingConfig* scripting = &config->scripting;

    // Zero out the config structure (sets Enabled=false by default)
    memset(scripting, 0, sizeof(ScriptingConfig));

    // Set baseline defaults
    scripting->WorkerCount = 2;
    scripting->DefaultQueryTimeout = 30;
    scripting->DefaultMaxRuntime = 3600;
    scripting->DefaultHTTPTimeout = 30;
    scripting->HTTPWorkerCount = 4;
    scripting->InstructionHookInterval = 5000;
    scripting->MemorySampleEveryNHooks = 20;
    scripting->MemorySoftLimitKB = 32768;
    scripting->MemoryHardLimitKB = 65536;

    // Sandbox defaults: strict - no io, no debug, no loadlib, no os.execute
    scripting->Sandbox.AllowOsTime = true;
    scripting->Sandbox.AllowOsExecute = false;
    scripting->Sandbox.AllowIo = false;
    scripting->Sandbox.AllowDebug = false;
    scripting->Sandbox.AllowLoadlib = false;

    scripting->AllowDBModuleLoad = false;

    /* LUA_CLIENT Phase 0/8 defaults */
    scripting->ClientInvokeDefaultTimeout = 15;
    scripting->ClientInvokeMaxTimeout = 60;
    scripting->ClientInvokeMaxParamsBytes = 256 * 1024;
    scripting->ClientInvokeMaxResultBytes = 100 * 1024 * 1024;

    // Process main scripting section
    success = PROCESS_SECTION(root, "Scripting");
    success = success && PROCESS_BOOL(root, scripting, Enabled, "Scripting.Enabled", "Scripting");
    success = success && PROCESS_STRING(root, scripting, Orchestrator, "Scripting.Orchestrator", "Scripting");
    success = success && PROCESS_INT(root, scripting, WorkerCount, "Scripting.WorkerCount", "Scripting");
    success = success && PROCESS_STRING(root, scripting, DefaultDatabase, "Scripting.DefaultDatabase", "Scripting");
    success = success && PROCESS_INT(root, scripting, DefaultQueryTimeout, "Scripting.DefaultQueryTimeout", "Scripting");
    success = success && PROCESS_INT(root, scripting, DefaultMaxRuntime, "Scripting.DefaultMaxRuntime", "Scripting");
    success = success && PROCESS_INT(root, scripting, DefaultHTTPTimeout, "Scripting.DefaultHTTPTimeout", "Scripting");
    success = success && PROCESS_INT(root, scripting, HTTPWorkerCount, "Scripting.HTTPWorkerCount", "Scripting");
    success = success && PROCESS_INT(root, scripting, InstructionHookInterval, "Scripting.InstructionHookInterval", "Scripting");
    success = success && PROCESS_INT(root, scripting, MemorySampleEveryNHooks, "Scripting.MemorySampleEveryNHooks", "Scripting");
    success = success && PROCESS_INT(root, scripting, MemorySoftLimitKB, "Scripting.MemorySoftLimitKB", "Scripting");
    success = success && PROCESS_INT(root, scripting, MemoryHardLimitKB, "Scripting.MemoryHardLimitKB", "Scripting");
    success = success && PROCESS_BOOL(root, scripting, AllowDBModuleLoad, "Scripting.AllowDBModuleLoad", "Scripting");
    success = success && PROCESS_INT(root, scripting, ClientInvokeDefaultTimeout,
                                     "Scripting.ClientInvokeDefaultTimeout", "Scripting");
    success = success && PROCESS_INT(root, scripting, ClientInvokeMaxTimeout,
                                     "Scripting.ClientInvokeMaxTimeout", "Scripting");
    success = success && PROCESS_INT(root, scripting, ClientInvokeMaxParamsBytes,
                                     "Scripting.ClientInvokeMaxParamsBytes", "Scripting");
    success = success && PROCESS_INT(root, scripting, ClientInvokeMaxResultBytes,
                                     "Scripting.ClientInvokeMaxResultBytes", "Scripting");

    // Phase 11f: if scripting is enabled and the operator did not
    // supply a name, default to the seeded Orchestrators.Orchestrator
    // row (migration 1210). The default makes the default JSON config
    // "just work" without requiring the operator to know the
    // `group.name` convention.
    if (scripting->Enabled && !scripting->Orchestrator) {
        scripting->Orchestrator = strdup("Orchestrators.Orchestrator");
        if (!scripting->Orchestrator) {
            success = false;
        }
    }

    // Process sandbox subsection
    if (success) {
        success = PROCESS_SECTION(root, "Scripting.Sandbox");
        success = success && PROCESS_BOOL(root, &scripting->Sandbox, AllowOsTime, "Scripting.Sandbox.AllowOsTime", "Scripting");
        success = success && PROCESS_BOOL(root, &scripting->Sandbox, AllowOsExecute, "Scripting.Sandbox.AllowOsExecute", "Scripting");
        success = success && PROCESS_BOOL(root, &scripting->Sandbox, AllowIo, "Scripting.Sandbox.AllowIo", "Scripting");
        success = success && PROCESS_BOOL(root, &scripting->Sandbox, AllowDebug, "Scripting.Sandbox.AllowDebug", "Scripting");
        success = success && PROCESS_BOOL(root, &scripting->Sandbox, AllowLoadlib, "Scripting.Sandbox.AllowLoadlib", "Scripting");
    }

    return success;
}

// Free resources allocated for scripting configuration
void cleanup_scripting_config(ScriptingConfig* config) {
    if (!config) {
        return;
    }

    // Free strings
    if (config->Orchestrator) {
        free(config->Orchestrator);
        config->Orchestrator = NULL;
    }
    if (config->DefaultDatabase) {
        free(config->DefaultDatabase);
        config->DefaultDatabase = NULL;
    }

    // Free source roots
    for (int i = 0; i < config->SourceRootCount; i++) {
        if (config->SourceRoots[i]) {
            free(config->SourceRoots[i]);
            config->SourceRoots[i] = NULL;
        }
    }
    config->SourceRootCount = 0;

    // Zero out the structure
    memset(config, 0, sizeof(ScriptingConfig));
}

// Dump scripting configuration
void dump_scripting_config(const ScriptingConfig* config) {
    if (!config) {
        DUMP_TEXT("", "Cannot dump NULL scripting config");
        return;
    }

    DUMP_BOOL("Enabled", config->Enabled);
    DUMP_STRING("Orchestrator", config->Orchestrator);
    DUMP_INT("Worker Count", config->WorkerCount);
    DUMP_STRING("Default Database", config->DefaultDatabase);
    DUMP_INT("Default Query Timeout", config->DefaultQueryTimeout);
    DUMP_INT("Default Max Runtime", config->DefaultMaxRuntime);
    DUMP_INT("Default HTTP Timeout", config->DefaultHTTPTimeout);
    DUMP_INT("HTTP Worker Count", config->HTTPWorkerCount);
    DUMP_INT("Instruction Hook Interval", config->InstructionHookInterval);
    DUMP_INT("Memory Sample Every N Hooks", config->MemorySampleEveryNHooks);
    DUMP_INT("Memory Soft Limit (KB)", config->MemorySoftLimitKB);
    DUMP_INT("Memory Hard Limit (KB)", config->MemoryHardLimitKB);
    DUMP_BOOL("Allow DB Module Load", config->AllowDBModuleLoad);
    DUMP_INT("Client Invoke Default Timeout", config->ClientInvokeDefaultTimeout);
    DUMP_INT("Client Invoke Max Timeout", config->ClientInvokeMaxTimeout);
    DUMP_INT("Client Invoke Max Params Bytes", config->ClientInvokeMaxParamsBytes);
    DUMP_INT("Client Invoke Max Result Bytes", config->ClientInvokeMaxResultBytes);

    DUMP_TEXT("――", "Sandbox Configuration");
    DUMP_BOOL("―― Allow Os Time", config->Sandbox.AllowOsTime);
    DUMP_BOOL("―― Allow Os Execute", config->Sandbox.AllowOsExecute);
    DUMP_BOOL("―― Allow Io", config->Sandbox.AllowIo);
    DUMP_BOOL("―― Allow Debug", config->Sandbox.AllowDebug);
    DUMP_BOOL("―― Allow Loadlib", config->Sandbox.AllowLoadlib);

    if (config->SourceRootCount > 0) {
        DUMP_TEXT("――", "Source Roots");
        for (int i = 0; i < config->SourceRootCount; i++) {
            DUMP_STRING("――――", config->SourceRoots[i]);
        }
    }
}
