/*
 * Status Output Formatters Implementation
 */

// Global includes
#include <src/hydrogen.h>
#include <string.h>

// Local includes
#include "status_formatters.h"
#include <src/api/wschat/helpers/metrics.h>
#include <src/mailrelay/mailrelay_metrics.h>
#include <src/mdns/mdns_client.h>
#include <src/nats/nats.h>
#include <src/nats/nats_internal.h>
#include <src/nats/nats_stats.h>

// Convert system metrics to JSON format
// Exposed for testing - was previously static
json_t* format_system_status_json(const SystemMetrics *metrics) {
    // Check for NULL metrics parameter
    if (!metrics) {
        return NULL;
    }

    json_t *root = json_object();
    
    // Version Information
    json_t *version = json_object();
    json_object_set_new(version, "server", json_string(metrics->server_version));
    json_object_set_new(version, "api", json_string(metrics->api_version));
    json_object_set_new(version, "release", json_string(metrics->release));
    json_object_set_new(version, "build_type", json_string(metrics->build_type));
    json_object_set_new(root, "version", version);

    // System Information
    json_t *system = json_object();
    json_object_set_new(system, "sysname", json_string(metrics->sysname));
    json_object_set_new(system, "nodename", json_string(metrics->nodename));
    json_object_set_new(system, "release", json_string(metrics->release_info));
    json_object_set_new(system, "version", json_string(metrics->version_info));
    json_object_set_new(system, "machine", json_string(metrics->machine));

    // CPU Information
    json_t *cpu_usage = json_object();
    json_object_set_new(cpu_usage, "total", json_string(metrics->cpu.total_usage));
    
    json_t *cpu_usage_per_core = json_object();
    for (int i = 0; i < metrics->cpu.core_count; i++) {
        char core_name[32];
        snprintf(core_name, sizeof(core_name), "cpu%d", i);
        json_object_set_new(cpu_usage_per_core, core_name, 
                          json_string(metrics->cpu.per_core_usage[i]));
    }
    
    json_object_set_new(system, "cpu_usage", cpu_usage);
    json_object_set_new(system, "cpu_usage_per_core", cpu_usage_per_core);
    json_object_set_new(system, "load_1min", json_string(metrics->cpu.load_1min));
    json_object_set_new(system, "load_5min", json_string(metrics->cpu.load_5min));
    json_object_set_new(system, "load_15min", json_string(metrics->cpu.load_15min));

    // Memory Information
    json_t *memory = json_object();
    json_object_set_new(memory, "total", json_integer((json_int_t)metrics->memory.total_ram));
    json_object_set_new(memory, "used", json_integer((json_int_t)metrics->memory.used_ram));
    json_object_set_new(memory, "free", json_integer((json_int_t)metrics->memory.free_ram));
    json_object_set_new(memory, "used_percent", json_string(metrics->memory.ram_used_percent));

    if (metrics->memory.total_swap > 0) {
        json_object_set_new(memory, "swap_total", json_integer((json_int_t)metrics->memory.total_swap));
        json_object_set_new(memory, "swap_used", json_integer((json_int_t)metrics->memory.used_swap));
        json_object_set_new(memory, "swap_free", json_integer((json_int_t)metrics->memory.free_swap));
        json_object_set_new(memory, "swap_used_percent", 
                          json_string(metrics->memory.swap_used_percent));
    }
    json_object_set_new(system, "memory", memory);

    // Network Interfaces
    json_t *interfaces = json_object();
    for (int i = 0; i < metrics->network.interface_count; i++) {
        const NetworkInterfaceMetrics *iface = &metrics->network.interfaces[i];
        json_t *interface = json_object();
        json_object_set_new(interface, "name", json_string(iface->name));
        
        json_t *addresses = json_array();
        for (int j = 0; j < iface->address_count; j++) {
            json_array_append_new(addresses, json_string(iface->addresses[j]));
        }
        json_object_set_new(interface, "addresses", addresses);
        json_object_set_new(interface, "rx_bytes", json_integer((json_int_t)iface->rx_bytes));
        json_object_set_new(interface, "tx_bytes", json_integer((json_int_t)iface->tx_bytes));
        
        json_object_set_new(interfaces, iface->name, interface);
    }
    json_object_set_new(system, "network", interfaces);

    // Filesystem Information
    json_t *filesystems = json_object();
    for (int i = 0; i < metrics->filesystem_count; i++) {
        const FilesystemMetrics *fs = &metrics->filesystems[i];
        json_t *filesystem = json_object();
        json_object_set_new(filesystem, "device", json_string(fs->device));
        json_object_set_new(filesystem, "mount_point", json_string(fs->mount_point));
        json_object_set_new(filesystem, "type", json_string(fs->type));
        json_object_set_new(filesystem, "total_space", json_integer((json_int_t)fs->total_space));
        json_object_set_new(filesystem, "used_space", json_integer((json_int_t)fs->used_space));
        json_object_set_new(filesystem, "available_space", json_integer((json_int_t)fs->available_space));
        json_object_set_new(filesystem, "used_percent", json_string(fs->used_percent));
        
        json_object_set_new(filesystems, fs->mount_point, filesystem);
    }
    json_object_set_new(system, "filesystems", filesystems);
    json_object_set_new(root, "system", system);

    // Status Information
    json_t *status = json_object();
    json_object_set_new(status, "server_running", json_boolean(metrics->server_running));
    json_object_set_new(status, "server_stopping", json_boolean(metrics->server_stopping));
    json_object_set_new(status, "server_starting", json_boolean(metrics->server_starting));
    json_object_set_new(status, "server_uptime", json_integer(metrics->server_uptime));

    // Format server start time as ISO string
    char iso_time[32];
    const struct tm *tm_info = gmtime(&metrics->server_start_time);
    strftime(iso_time, sizeof(iso_time), "%Y-%m-%dT%H:%M:%S.000Z", tm_info);
    json_object_set_new(status, "server_started", json_string(iso_time));

    // Format uptime as human-readable string
    char uptime_str[32];
    time_t uptime = metrics->server_uptime;
    int days = (int)(uptime / 86400);
    uptime %= 86400;
    int hours = (int)(uptime / 3600);
    uptime %= 3600;
    int minutes = (int)(uptime / 60);
    int seconds = (int)(uptime % 60);
    
    if (days > 0) {
        snprintf(uptime_str, sizeof(uptime_str), "%dd %02dh %02dm %02ds", 
                days, hours, minutes, seconds);
    } else {
        snprintf(uptime_str, sizeof(uptime_str), "%02d:%02d:%02d", 
                hours, minutes, seconds);
    }
    json_object_set_new(status, "server_runtime_formatted", json_string(uptime_str));

    // Add file descriptors
    json_t *files = json_array();
    for (int i = 0; i < metrics->fd_count; i++) {
        const FileDescriptorInfo *fd = &metrics->file_descriptors[i];
        json_t *fd_obj = json_object();
        json_object_set_new(fd_obj, "fd", json_integer(fd->fd));
        json_object_set_new(fd_obj, "type", json_string(fd->type));
        json_object_set_new(fd_obj, "description", json_string(fd->description));
        json_array_append_new(files, fd_obj);
    }
    json_object_set_new(status, "files", files);
    json_object_set_new(root, "status", status);

    // Service Information
    json_t *services = json_object();
    
    // Logging service
    if (metrics->logging.enabled) {
        json_t *logging = json_object();
        json_object_set_new(logging, "enabled", json_true());
        json_t *logging_status = json_object();
        json_object_set_new(logging_status, "messageCount", 
                          json_integer((json_int_t)metrics->logging.specific.logging.message_count));
        json_object_set_new(logging_status, "threads", 
                          json_integer((json_int_t)metrics->logging.threads.thread_count));
        json_object_set_new(logging_status, "virtualMemoryBytes", 
                          json_integer((json_int_t)metrics->logging.threads.virtual_memory));
        json_object_set_new(logging_status, "residentMemoryBytes", 
                          json_integer((json_int_t)metrics->logging.threads.resident_memory));
        json_object_set_new(logging, "status", logging_status);
        json_object_set_new(services, "logging", logging);
    }

    // Webserver service
    if (metrics->webserver.enabled) {
        json_t *webserver = json_object();
        json_object_set_new(webserver, "enabled", json_true());
        json_t *webserver_status = json_object();
        json_object_set_new(webserver_status, "activeRequests", 
                          json_integer((json_int_t)metrics->webserver.specific.webserver.active_requests));
        json_object_set_new(webserver_status, "totalRequests", 
                          json_integer((json_int_t)metrics->webserver.specific.webserver.total_requests));
        json_object_set_new(webserver_status, "currentConnections",
                          json_integer((json_int_t)metrics->webserver.specific.webserver.current_connections));
        json_object_set_new(webserver_status, "apiPostContextsCurrent",
                          json_integer((json_int_t)metrics->webserver.specific.webserver.api_post_contexts_current));
        json_object_set_new(webserver_status, "uploadContextsCurrent",
                          json_integer((json_int_t)metrics->webserver.specific.webserver.upload_contexts_current));
        json_object_set_new(webserver_status, "threads", 
                          json_integer(metrics->webserver.threads.thread_count));
        json_object_set_new(webserver_status, "virtualMemoryBytes", 
                          json_integer((json_int_t)metrics->webserver.threads.virtual_memory));
        json_object_set_new(webserver_status, "residentMemoryBytes", 
                          json_integer((json_int_t)metrics->webserver.threads.resident_memory));
        json_object_set_new(webserver, "status", webserver_status);
        json_object_set_new(services, "webserver", webserver);
    }

    // WebSocket service
    if (metrics->websocket.enabled) {
        json_t *websocket = json_object();
        json_object_set_new(websocket, "enabled", json_true());
        json_t *websocket_status = json_object();
        json_object_set_new(websocket_status, "uptime", 
                          json_integer((json_int_t)metrics->websocket.specific.websocket.uptime));
        json_object_set_new(websocket_status, "activeConnections", 
                          json_integer((json_int_t)metrics->websocket.specific.websocket.active_connections));
        json_object_set_new(websocket_status, "totalConnections", 
                          json_integer((json_int_t)metrics->websocket.specific.websocket.total_connections));
        json_object_set_new(websocket_status, "totalRequests", 
                          json_integer((json_int_t)metrics->websocket.specific.websocket.total_requests));
        json_object_set_new(websocket_status, "threads", 
                          json_integer(metrics->websocket.threads.thread_count));
        json_object_set_new(websocket_status, "virtualMemoryBytes", 
                          json_integer((json_int_t)metrics->websocket.threads.virtual_memory));
        json_object_set_new(websocket_status, "residentMemoryBytes", 
                          json_integer((json_int_t)metrics->websocket.threads.resident_memory));
        json_object_set_new(websocket, "status", websocket_status);
        json_object_set_new(services, "websocket", websocket);
    }

    // Database service
    if (metrics->database.enabled) {
        json_t *database = json_object();
        json_object_set_new(database, "enabled", json_true());
        json_t *database_status = json_object();
        json_object_set_new(database_status, "queriesExecutedTotal",
                          json_integer((json_int_t)metrics->database.specific.database.queries_executed_total));
        json_object_set_new(database_status, "queriesSuccessful",
                          json_integer((json_int_t)metrics->database.specific.database.queries_successful));
        json_object_set_new(database_status, "queriesFailed",
                          json_integer((json_int_t)metrics->database.specific.database.queries_failed));
        json_object_set_new(database_status, "queriesPreparedExecuted",
                          json_integer((json_int_t)metrics->database.specific.database.queries_prepared_executed));
        json_object_set_new(database_status, "queriesDirectExecuted",
                          json_integer((json_int_t)metrics->database.specific.database.queries_direct_executed));
        json_object_set_new(database_status, "bytesSentTotal",
                          json_integer((json_int_t)metrics->database.specific.database.bytes_sent_total));
        json_object_set_new(database_status, "bytesReceivedTotal",
                          json_integer((json_int_t)metrics->database.specific.database.bytes_received_total));
        json_object_set_new(database_status, "preparedStatementsCached",
                          json_integer((json_int_t)metrics->database.specific.database.prepared_statements_cached));
        json_object_set_new(database_status, "preparedStatementsEvicted",
                          json_integer((json_int_t)metrics->database.specific.database.prepared_statements_evicted));
        json_object_set_new(database_status, "preparedStatementCacheHits",
                          json_integer((json_int_t)metrics->database.specific.database.prepared_statement_cache_hits));
        json_object_set_new(database_status, "preparedStatementCacheMisses",
                          json_integer((json_int_t)metrics->database.specific.database.prepared_statement_cache_misses));
        json_object_set_new(database_status, "connectionsCreated",
                          json_integer((json_int_t)metrics->database.specific.database.connections_created));
        json_object_set_new(database_status, "connectionsClosed",
                          json_integer((json_int_t)metrics->database.specific.database.connections_closed));
        json_object_set_new(database_status, "connectionErrors",
                          json_integer((json_int_t)metrics->database.specific.database.connection_errors));
        json_object_set_new(database_status, "threads",
                          json_integer(metrics->database.threads.thread_count));
        json_object_set_new(database_status, "virtualMemoryBytes",
                          json_integer((json_int_t)metrics->database.threads.virtual_memory));
        json_object_set_new(database_status, "residentMemoryBytes",
                          json_integer((json_int_t)metrics->database.threads.resident_memory));
        json_object_set_new(database, "status", database_status);
        json_object_set_new(services, "database", database);
    }

    // Scripting service
    if (metrics->scripting.enabled) {
        json_t *scripting = json_object();
        json_object_set_new(scripting, "enabled", json_true());
        json_t *scripting_status = json_object();
        json_object_set_new(scripting_status, "workerThreads",
                          json_integer(metrics->scripting.specific.scripting.worker_threads));
        json_object_set_new(scripting_status, "httpWorkerThreads",
                          json_integer(metrics->scripting.specific.scripting.http_worker_threads));
        json_object_set_new(scripting_status, "totalJobs",
                          json_integer(metrics->scripting.specific.scripting.total_jobs));
        json_object_set_new(scripting_status, "pendingJobs",
                          json_integer(metrics->scripting.specific.scripting.pending_jobs));
        json_object_set_new(scripting_status, "runningJobs",
                          json_integer(metrics->scripting.specific.scripting.running_jobs));
        json_object_set_new(scripting_status, "completedJobs",
                          json_integer(metrics->scripting.specific.scripting.completed_jobs));
        json_object_set_new(scripting_status, "failedJobs",
                          json_integer(metrics->scripting.specific.scripting.failed_jobs));
        json_object_set_new(scripting_status, "killedJobs",
                          json_integer(metrics->scripting.specific.scripting.killed_jobs));
        json_object_set_new(scripting, "status", scripting_status);
        json_object_set_new(services, "scripting", scripting);
    }

    // Terminal service
    {
        json_t *terminal = json_object();
        json_object_set_new(terminal, "enabled", 
            metrics->terminal.enabled ? json_true() : json_false());
        json_t *terminal_status = json_object();
        json_object_set_new(terminal_status, "activeSessions",
            json_integer(metrics->terminal.specific.terminal.active_sessions));
        json_object_set_new(terminal_status, "maxSessions",
            json_integer(metrics->terminal.specific.terminal.max_sessions));
        json_object_set_new(terminal, "status", terminal_status);
        json_object_set_new(services, "terminal", terminal);
    }

    {
        json_t *mcp = json_object();
        json_object_set_new(mcp, "enabled", metrics->mcp.enabled ? json_true() : json_false());
        json_t *mcp_status = json_object();
        json_object_set_new(mcp_status, "sessionsActive",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.sessions_active));
        json_object_set_new(mcp_status, "sessionsTotal",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.sessions_total));
        json_object_set_new(mcp_status, "sessionsExpired",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.sessions_expired));
        json_object_set_new(mcp_status, "rpcReceived",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.rpc_received));
        json_object_set_new(mcp_status, "rpcSucceeded",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.rpc_succeeded));
        json_object_set_new(mcp_status, "rpcFailed",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.rpc_failed));
        json_object_set_new(mcp_status, "rpcInFlight",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.rpc_in_flight));
        json_object_set_new(mcp_status, "authRejected",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected));
        json_t *auth_reasons = json_object();
        json_object_set_new(auth_reasons, "missing",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_missing));
        json_object_set_new(auth_reasons, "malformed",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_malformed));
        json_object_set_new(auth_reasons, "hydrogen_jwt",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_hydrogen_jwt));
        json_object_set_new(auth_reasons, "oidc_idp",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_oidc_idp));
        json_object_set_new(auth_reasons, "oidc_rp",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_oidc_rp));
        json_object_set_new(auth_reasons, "aud",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_aud));
        json_object_set_new(auth_reasons, "scope",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_scope));
        json_object_set_new(auth_reasons, "claims",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.auth_rejected_claims));
        json_object_set_new(mcp_status, "authRejectedReasons", auth_reasons);
        json_object_set_new(mcp_status, "originRejected",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.origin_rejected));
        json_object_set_new(mcp_status, "dispatchTimeouts",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.dispatch_timeouts));
        json_object_set_new(mcp_status, "bytesIn",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.bytes_in));
        json_object_set_new(mcp_status, "bytesOut",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.bytes_out));
        json_object_set_new(mcp_status, "lastRpcAt",
                          json_integer((json_int_t)metrics->mcp.specific.mcp.last_rpc_at));
        json_object_set_new(mcp, "status", mcp_status);
        json_object_set_new(services, "mcp", mcp);
    }

    {
        json_t *nats_service = json_object();
        int link = metrics->nats.specific.nats.link;

        if (nats_service) {
            json_object_set_new(nats_service, "enabled",
                metrics->nats.enabled ? json_true() : json_false());
            json_object_set_new(nats_service, "link",
                json_string(nats_link_name(link)));
            json_object_set_new(nats_service, "state",
                json_string(nats_status_state(metrics->nats.enabled, link)));
            json_object_set_new(nats_service, "peers",
                json_integer(metrics->nats.specific.nats.peers));
            json_object_set_new(nats_service, "alive",
                json_integer(metrics->nats.specific.nats.alive));
            json_object_set_new(nats_service, "published",
                json_integer((json_int_t)metrics->nats.specific.nats.published));
            json_object_set_new(nats_service, "received",
                json_integer((json_int_t)metrics->nats.specific.nats.received));
            json_object_set_new(nats_service, "reconnects",
                json_integer((json_int_t)metrics->nats.specific.nats.reconnects));
            json_object_set_new(services, "nats", nats_service);
        }
    }

    json_object_set_new(root, "services", services);

    {
        json_t *mdns = mdns_client_info_json();
        if (mdns) {
            json_object_set_new(root, "mdns", mdns);
        }
    }
    
    return root;
}

// Helper function to format percentage metric values consistently for Prometheus
// Note: HELP and TYPE lines must be output separately before calling this function
void format_prometheus_percentage(char *buffer, size_t buffer_size,
                               const char *metric_name, const char *label_key,
                               int label_value, const char *value) {
    double val;
    sscanf(value, "%lf", &val);  // Convert string percentage to double
    if (label_key && label_key[0] != '\0') {
        snprintf(buffer, buffer_size,
                 "%s{%s=\"%d\"} %f\n",
                 metric_name, label_key, label_value, val / 100.0);  // Convert percentage to ratio
    } else {
        snprintf(buffer, buffer_size,
                 "%s %f\n",
                 metric_name, val / 100.0);  // Convert percentage to ratio
    }
}

// Convert system metrics to Prometheus format
// Exposed for testing - was previously static
char* format_system_status_prometheus(const SystemMetrics *metrics) {
    // Check for NULL metrics parameter
    if (!metrics) {
        return NULL;
    }

    // Initial buffer size - will be expanded if needed
    size_t buffer_size = 16384;
    char *output = malloc(buffer_size);
    if (!output) {
        return NULL;
    }
    size_t offset = 0;
    output[0] = '\0';

    // Helper macro to safely append to buffer
    #define APPEND(...) do { \
        int written = snprintf(output + offset, buffer_size - offset, __VA_ARGS__); \
        if (written > 0) offset += (size_t)written; \
        if (offset >= buffer_size - 1024) { \
            size_t new_size = buffer_size * 2; \
            char *new_buffer = realloc(output, new_size); \
            if (new_buffer == NULL) { \
                free(output); \
                return NULL; \
            } \
            output = new_buffer; \
            buffer_size = new_size; \
        } \
    } while(0)

    // System Info
    APPEND("# HELP hydrogen_system_info System information\n"
           "# TYPE hydrogen_system_info gauge\n"
           "hydrogen_system_info{version=\"%s\",release=\"%s\",build=\"%s\"} 1\n\n",
           metrics->server_version, metrics->release, metrics->build_type);

    // CPU Metrics
    char cpu_buffer[256];

    // Total CPU usage
    APPEND("# HELP hydrogen_cpu_usage_total Total CPU usage percentage\n"
           "# TYPE hydrogen_cpu_usage_total gauge\n");
    format_prometheus_percentage(cpu_buffer, sizeof(cpu_buffer),
                               "hydrogen_cpu_usage_total", NULL, 0, metrics->cpu.total_usage);
    APPEND("%s\n", cpu_buffer);

    // Per-core CPU usage
    APPEND("# HELP hydrogen_cpu_usage_core CPU usage percentage per core\n"
           "# TYPE hydrogen_cpu_usage_core gauge\n");
    for (int i = 0; i < metrics->cpu.core_count; i++) {
        format_prometheus_percentage(cpu_buffer, sizeof(cpu_buffer),
                                  "hydrogen_cpu_usage_core",
                                  "core", i, metrics->cpu.per_core_usage[i]);
        APPEND("%s", cpu_buffer);
    }

    // Memory Metrics
    APPEND("# HELP hydrogen_memory_total_bytes Total system memory in bytes\n"
           "# TYPE hydrogen_memory_total_bytes gauge\n"
           "hydrogen_memory_total_bytes %llu\n"
           "# HELP hydrogen_memory_used_bytes Used system memory in bytes\n"
           "# TYPE hydrogen_memory_used_bytes gauge\n"
           "hydrogen_memory_used_bytes %llu\n"
           "# HELP hydrogen_memory_free_bytes Free system memory in bytes\n"
           "# TYPE hydrogen_memory_free_bytes gauge\n"
           "hydrogen_memory_free_bytes %llu\n",
           metrics->memory.total_ram,
           metrics->memory.used_ram,
           metrics->memory.free_ram);

    APPEND("# HELP hydrogen_memory_used_ratio Ratio of memory used (0.0-1.0)\n"
           "# TYPE hydrogen_memory_used_ratio gauge\n");
    format_prometheus_percentage(cpu_buffer, sizeof(cpu_buffer),
                               "hydrogen_memory_used_ratio", NULL, 0,
                               metrics->memory.ram_used_percent);
    APPEND("%s\n", cpu_buffer);

    APPEND("# HELP hydrogen_process_resident_memory_bytes Resident memory used by the Hydrogen process in bytes\n"
           "# TYPE hydrogen_process_resident_memory_bytes gauge\n"
           "hydrogen_process_resident_memory_bytes %zu\n"
           "# HELP hydrogen_process_open_fds Number of open file descriptors in the Hydrogen process\n"
           "# TYPE hydrogen_process_open_fds gauge\n"
           "hydrogen_process_open_fds %d\n",
           metrics->total_resident_memory,
           metrics->fd_count);

    if (metrics->memory.total_swap > 0) {
        APPEND("# HELP hydrogen_swap_total_bytes Total swap space in bytes\n"
               "# TYPE hydrogen_swap_total_bytes gauge\n"
               "hydrogen_swap_total_bytes %llu\n"
               "# HELP hydrogen_swap_used_bytes Used swap space in bytes\n"
               "# TYPE hydrogen_swap_used_bytes gauge\n"
               "hydrogen_swap_used_bytes %llu\n"
               "# HELP hydrogen_swap_free_bytes Free swap space in bytes\n"
               "# TYPE hydrogen_swap_free_bytes gauge\n"
               "hydrogen_swap_free_bytes %llu\n",
               metrics->memory.total_swap,
               metrics->memory.used_swap,
               metrics->memory.free_swap);

        APPEND("# HELP hydrogen_swap_used_ratio Ratio of swap used (0.0-1.0)\n"
               "# TYPE hydrogen_swap_used_ratio gauge\n");
        format_prometheus_percentage(cpu_buffer, sizeof(cpu_buffer),
                                  "hydrogen_swap_used_ratio", NULL, 0,
                                  metrics->memory.swap_used_percent);
        APPEND("%s\n", cpu_buffer);
    }

    // Network Metrics - Output HELP/TYPE once, then all data
    if (metrics->network.interface_count > 0) {
        APPEND("# HELP hydrogen_network_receive_bytes_total Total bytes received per interface\n"
               "# TYPE hydrogen_network_receive_bytes_total counter\n");
        for (int i = 0; i < metrics->network.interface_count; i++) {
            const NetworkInterfaceMetrics *iface = &metrics->network.interfaces[i];
            APPEND("hydrogen_network_receive_bytes_total{interface=\"%s\"} %llu\n",
                   iface->name, iface->rx_bytes);
        }

        APPEND("# HELP hydrogen_network_transmit_bytes_total Total bytes transmitted per interface\n"
               "# TYPE hydrogen_network_transmit_bytes_total counter\n");
        for (int i = 0; i < metrics->network.interface_count; i++) {
            const NetworkInterfaceMetrics *iface = &metrics->network.interfaces[i];
            APPEND("hydrogen_network_transmit_bytes_total{interface=\"%s\"} %llu\n",
                   iface->name, iface->tx_bytes);
        }
    }

    // Service Metrics
    if (metrics->logging.enabled) {
        APPEND("# HELP hydrogen_service_threads Number of threads per service\n"
               "# TYPE hydrogen_service_threads gauge\n"
               "hydrogen_service_threads{service=\"logging\"} %d\n"
               "# HELP hydrogen_service_virtual_memory_bytes Virtual memory usage per service\n"
               "# TYPE hydrogen_service_virtual_memory_bytes gauge\n"
               "hydrogen_service_virtual_memory_bytes{service=\"logging\"} %zu\n"
               "# HELP hydrogen_service_resident_memory_bytes Resident memory usage per service\n"
               "# TYPE hydrogen_service_resident_memory_bytes gauge\n"
               "hydrogen_service_resident_memory_bytes{service=\"logging\"} %zu\n",
               metrics->logging.threads.thread_count,
               metrics->logging.threads.virtual_memory,
               metrics->logging.threads.resident_memory);
    }

    if (metrics->webserver.enabled) {
        APPEND("hydrogen_service_threads{service=\"webserver\"} %d\n"
               "hydrogen_service_virtual_memory_bytes{service=\"webserver\"} %zu\n"
               "hydrogen_service_resident_memory_bytes{service=\"webserver\"} %zu\n"
               "# HELP hydrogen_webserver_active_requests Current number of active webserver requests\n"
               "# TYPE hydrogen_webserver_active_requests gauge\n"
               "hydrogen_webserver_active_requests %d\n"
               "# HELP hydrogen_webserver_requests_total Total number of webserver requests\n"
               "# TYPE hydrogen_webserver_requests_total counter\n"
               "hydrogen_webserver_requests_total %d\n"
               "# HELP hydrogen_webserver_connections_current Current number of libmicrohttpd connections\n"
               "# TYPE hydrogen_webserver_connections_current gauge\n"
               "hydrogen_webserver_connections_current %d\n"
               "# HELP hydrogen_http_requests_in_flight Current number of HTTP requests in flight\n"
               "# TYPE hydrogen_http_requests_in_flight gauge\n"
               "hydrogen_http_requests_in_flight %d\n"
               "# HELP hydrogen_http_contexts_current Current number of allocated HTTP request contexts by type\n"
               "# TYPE hydrogen_http_contexts_current gauge\n"
                "hydrogen_http_contexts_current{type=\"api_post_buffer\"} %d\n"
               "hydrogen_http_contexts_current{type=\"upload\"} %d\n"
               "# HELP hydrogen_http_request_bytes_received Total HTTP request bytes received\n"
               "# TYPE hydrogen_http_request_bytes_received counter\n"
               "hydrogen_http_request_bytes_received %zu\n"
               "# HELP hydrogen_http_request_bytes_sent Total HTTP response bytes sent\n"
               "# TYPE hydrogen_http_request_bytes_sent counter\n"
               "hydrogen_http_request_bytes_sent %zu\n"
               "# HELP hydrogen_http_static_file_requests_total Total static file requests\n"
               "# TYPE hydrogen_http_static_file_requests_total counter\n"
               "hydrogen_http_static_file_requests_total %zu\n"
               "# HELP hydrogen_http_api_requests_total Total API requests\n"
               "# TYPE hydrogen_http_api_requests_total counter\n"
               "hydrogen_http_api_requests_total %zu\n"
               "# HELP hydrogen_http_post_requests_total Total POST requests\n"
               "# TYPE hydrogen_http_post_requests_total counter\n"
               "hydrogen_http_post_requests_total %zu\n",
                metrics->webserver.threads.thread_count,
                metrics->webserver.threads.virtual_memory,
                metrics->webserver.threads.resident_memory,
                metrics->webserver.specific.webserver.active_requests,
                metrics->webserver.specific.webserver.total_requests,
                metrics->webserver.specific.webserver.current_connections,
                metrics->webserver.specific.webserver.active_requests,
                metrics->webserver.specific.webserver.api_post_contexts_current,
                metrics->webserver.specific.webserver.upload_contexts_current,
                metrics->webserver.specific.webserver.request_bytes_received,
                metrics->webserver.specific.webserver.request_bytes_sent,
                metrics->webserver.specific.webserver.static_file_requests,
                metrics->webserver.specific.webserver.api_requests,
                metrics->webserver.specific.webserver.post_requests);
    }

    if (metrics->websocket.enabled) {
        APPEND("hydrogen_service_threads{service=\"websocket\"} %d\n"
               "hydrogen_service_virtual_memory_bytes{service=\"websocket\"} %zu\n"
               "hydrogen_service_resident_memory_bytes{service=\"websocket\"} %zu\n"
               "# HELP hydrogen_websocket_uptime_seconds WebSocket server uptime\n"
               "# TYPE hydrogen_websocket_uptime_seconds counter\n"
               "hydrogen_websocket_uptime_seconds %ld\n"
               "# HELP hydrogen_websocket_active_connections Current number of active WebSocket connections\n"
               "# TYPE hydrogen_websocket_active_connections gauge\n"
               "hydrogen_websocket_active_connections %d\n"
               "# HELP hydrogen_websocket_connections_total Total number of WebSocket connections\n"
               "# TYPE hydrogen_websocket_connections_total counter\n"
               "hydrogen_websocket_connections_total %d\n"
               "# HELP hydrogen_websocket_requests_total Total number of WebSocket requests\n"
               "# TYPE hydrogen_websocket_requests_total counter\n"
               "hydrogen_websocket_requests_total %d\n",
               metrics->websocket.threads.thread_count,
               metrics->websocket.threads.virtual_memory,
               metrics->websocket.threads.resident_memory,
               metrics->websocket.specific.websocket.uptime,
               metrics->websocket.specific.websocket.active_connections,
               metrics->websocket.specific.websocket.total_connections,
               metrics->websocket.specific.websocket.total_requests);
    }

    // Database Metrics
    if (metrics->database.enabled) {
        APPEND("hydrogen_service_threads{service=\"database\"} %d\n"
               "hydrogen_service_virtual_memory_bytes{service=\"database\"} %zu\n"
               "hydrogen_service_resident_memory_bytes{service=\"database\"} %zu\n"
               "# HELP hydrogen_database_queries_executed_total Total number of database queries executed\n"
               "# TYPE hydrogen_database_queries_executed_total counter\n"
               "hydrogen_database_queries_executed_total %llu\n"
               "# HELP hydrogen_database_queries_successful Total number of successful database queries\n"
               "# TYPE hydrogen_database_queries_successful counter\n"
               "hydrogen_database_queries_successful %llu\n"
               "# HELP hydrogen_database_queries_failed Total number of failed database queries\n"
               "# TYPE hydrogen_database_queries_failed counter\n"
               "hydrogen_database_queries_failed %llu\n"
               "# HELP hydrogen_database_queries_prepared_executed Total number of prepared statement queries executed\n"
               "# TYPE hydrogen_database_queries_prepared_executed counter\n"
               "hydrogen_database_queries_prepared_executed %llu\n"
               "# HELP hydrogen_database_queries_direct_executed Total number of direct SQL queries executed\n"
               "# TYPE hydrogen_database_queries_direct_executed counter\n"
               "hydrogen_database_queries_direct_executed %llu\n"
               "# HELP hydrogen_database_bytes_sent_total Total bytes sent to database\n"
               "# TYPE hydrogen_database_bytes_sent_total counter\n"
               "hydrogen_database_bytes_sent_total %llu\n"
               "# HELP hydrogen_database_bytes_received_total Total bytes received from database\n"
               "# TYPE hydrogen_database_bytes_received_total counter\n"
               "hydrogen_database_bytes_received_total %llu\n"
               "# HELP hydrogen_database_prepared_statements_cached Total number of prepared statements cached\n"
               "# TYPE hydrogen_database_prepared_statements_cached counter\n"
               "hydrogen_database_prepared_statements_cached %llu\n"
               "# HELP hydrogen_database_prepared_statements_evicted Total number of prepared statements evicted from cache\n"
               "# TYPE hydrogen_database_prepared_statements_evicted counter\n"
               "hydrogen_database_prepared_statements_evicted %llu\n"
               "# HELP hydrogen_database_prepared_statement_cache_hits Total number of prepared statement cache hits\n"
               "# TYPE hydrogen_database_prepared_statement_cache_hits counter\n"
               "hydrogen_database_prepared_statement_cache_hits %llu\n"
               "# HELP hydrogen_database_prepared_statement_cache_misses Total number of prepared statement cache misses\n"
               "# TYPE hydrogen_database_prepared_statement_cache_misses counter\n"
               "hydrogen_database_prepared_statement_cache_misses %llu\n"
               "# HELP hydrogen_database_connections_created Total number of database connections created\n"
               "# TYPE hydrogen_database_connections_created counter\n"
               "hydrogen_database_connections_created %llu\n"
               "# HELP hydrogen_database_connections_closed Total number of database connections closed\n"
               "# TYPE hydrogen_database_connections_closed counter\n"
               "hydrogen_database_connections_closed %llu\n"
               "# HELP hydrogen_database_connection_errors Total number of database connection errors\n"
               "# TYPE hydrogen_database_connection_errors counter\n"
               "hydrogen_database_connection_errors %llu\n",
               metrics->database.threads.thread_count,
               metrics->database.threads.virtual_memory,
               metrics->database.threads.resident_memory,
               metrics->database.specific.database.queries_executed_total,
               metrics->database.specific.database.queries_successful,
               metrics->database.specific.database.queries_failed,
               metrics->database.specific.database.queries_prepared_executed,
               metrics->database.specific.database.queries_direct_executed,
               metrics->database.specific.database.bytes_sent_total,
               metrics->database.specific.database.bytes_received_total,
               metrics->database.specific.database.prepared_statements_cached,
               metrics->database.specific.database.prepared_statements_evicted,
               metrics->database.specific.database.prepared_statement_cache_hits,
               metrics->database.specific.database.prepared_statement_cache_misses,
               metrics->database.specific.database.connections_created,
               metrics->database.specific.database.connections_closed,
                metrics->database.specific.database.connection_errors);
    }

    APPEND("# HELP hydrogen_mcp_sessions_active Current MCP sessions\n"
           "# TYPE hydrogen_mcp_sessions_active gauge\n"
           "hydrogen_mcp_sessions_active %llu\n"
           "# HELP hydrogen_mcp_sessions_total Total MCP sessions created\n"
           "# TYPE hydrogen_mcp_sessions_total counter\n"
           "hydrogen_mcp_sessions_total %llu\n"
           "# HELP hydrogen_mcp_sessions_expired MCP sessions expired by reaper\n"
           "# TYPE hydrogen_mcp_sessions_expired counter\n"
           "hydrogen_mcp_sessions_expired %llu\n"
           "# HELP hydrogen_mcp_rpc_received JSON-RPC messages received\n"
           "# TYPE hydrogen_mcp_rpc_received counter\n"
           "hydrogen_mcp_rpc_received %llu\n"
           "# HELP hydrogen_mcp_rpc_succeeded JSON-RPC messages succeeded\n"
           "# TYPE hydrogen_mcp_rpc_succeeded counter\n"
           "hydrogen_mcp_rpc_succeeded %llu\n"
           "# HELP hydrogen_mcp_rpc_failed JSON-RPC messages failed\n"
           "# TYPE hydrogen_mcp_rpc_failed counter\n"
           "hydrogen_mcp_rpc_failed %llu\n"
           "# HELP hydrogen_mcp_rpc_in_flight In-flight MCP RPCs\n"
           "# TYPE hydrogen_mcp_rpc_in_flight gauge\n"
           "hydrogen_mcp_rpc_in_flight %llu\n"
           "# HELP hydrogen_mcp_auth_rejected Auth rejections by reason\n"
           "# TYPE hydrogen_mcp_auth_rejected counter\n"
           "hydrogen_mcp_auth_rejected{reason=\"missing\"} %llu\n"
           "hydrogen_mcp_auth_rejected{reason=\"malformed\"} %llu\n"
           "hydrogen_mcp_auth_rejected{reason=\"hydrogen_jwt\"} %llu\n"
           "hydrogen_mcp_auth_rejected{reason=\"oidc_idp\"} %llu\n"
           "hydrogen_mcp_auth_rejected{reason=\"oidc_rp\"} %llu\n"
           "hydrogen_mcp_auth_rejected{reason=\"aud\"} %llu\n"
           "hydrogen_mcp_auth_rejected{reason=\"scope\"} %llu\n"
           "hydrogen_mcp_auth_rejected{reason=\"claims\"} %llu\n"
           "# HELP hydrogen_mcp_origin_rejected Origin header rejections\n"
           "# TYPE hydrogen_mcp_origin_rejected counter\n"
           "hydrogen_mcp_origin_rejected %llu\n"
           "# HELP hydrogen_mcp_dispatch_timeouts Protocol job timeouts\n"
           "# TYPE hydrogen_mcp_dispatch_timeouts counter\n"
           "hydrogen_mcp_dispatch_timeouts %llu\n"
           "# HELP hydrogen_mcp_bytes_in Request body bytes\n"
           "# TYPE hydrogen_mcp_bytes_in counter\n"
           "hydrogen_mcp_bytes_in %llu\n"
           "# HELP hydrogen_mcp_bytes_out Response body bytes\n"
           "# TYPE hydrogen_mcp_bytes_out counter\n"
           "hydrogen_mcp_bytes_out %llu\n"
           "# HELP hydrogen_mcp_last_rpc_timestamp Unix time of last RPC\n"
           "# TYPE hydrogen_mcp_last_rpc_timestamp gauge\n"
           "hydrogen_mcp_last_rpc_timestamp %ld\n",
           metrics->mcp.specific.mcp.sessions_active,
           metrics->mcp.specific.mcp.sessions_total,
           metrics->mcp.specific.mcp.sessions_expired,
           metrics->mcp.specific.mcp.rpc_received,
           metrics->mcp.specific.mcp.rpc_succeeded,
           metrics->mcp.specific.mcp.rpc_failed,
           metrics->mcp.specific.mcp.rpc_in_flight,
           metrics->mcp.specific.mcp.auth_rejected_missing,
           metrics->mcp.specific.mcp.auth_rejected_malformed,
           metrics->mcp.specific.mcp.auth_rejected_hydrogen_jwt,
           metrics->mcp.specific.mcp.auth_rejected_oidc_idp,
           metrics->mcp.specific.mcp.auth_rejected_oidc_rp,
           metrics->mcp.specific.mcp.auth_rejected_aud,
           metrics->mcp.specific.mcp.auth_rejected_scope,
           metrics->mcp.specific.mcp.auth_rejected_claims,
           metrics->mcp.specific.mcp.origin_rejected,
           metrics->mcp.specific.mcp.dispatch_timeouts,
           metrics->mcp.specific.mcp.bytes_in,
           metrics->mcp.specific.mcp.bytes_out,
            (long)metrics->mcp.specific.mcp.last_rpc_at);

    APPEND("# HELP hydrogen_nats_enabled NATS subsystem enabled\n"
           "# TYPE hydrogen_nats_enabled gauge\n"
           "hydrogen_nats_enabled %d\n"
           "# HELP hydrogen_nats_up NATS link is up\n"
           "# TYPE hydrogen_nats_up gauge\n"
           "hydrogen_nats_up %d\n"
           "# HELP hydrogen_nats_published_total NATS messages published\n"
           "# TYPE hydrogen_nats_published_total counter\n"
           "hydrogen_nats_published_total %llu\n"
           "# HELP hydrogen_nats_received_total NATS messages received\n"
           "# TYPE hydrogen_nats_received_total counter\n"
           "hydrogen_nats_received_total %llu\n"
           "# HELP hydrogen_nats_reconnects_total NATS sessions dropped from up\n"
           "# TYPE hydrogen_nats_reconnects_total counter\n"
           "hydrogen_nats_reconnects_total %llu\n"
           "# HELP hydrogen_nats_peers NATS peers in the registry\n"
           "# TYPE hydrogen_nats_peers gauge\n"
           "hydrogen_nats_peers %d\n"
           "# HELP hydrogen_nats_alive NATS peers in Alive state\n"
           "# TYPE hydrogen_nats_alive gauge\n"
           "hydrogen_nats_alive %d\n",
           metrics->nats.enabled ? 1 : 0,
           metrics->nats.specific.nats.link == NATS_LINK_UP ? 1 : 0,
           metrics->nats.specific.nats.published,
           metrics->nats.specific.nats.received,
           metrics->nats.specific.nats.reconnects,
           metrics->nats.specific.nats.peers,
           metrics->nats.specific.nats.alive);

    APPEND("# HELP hydrogen_terminal_enabled Whether terminal subsystem is initialized (1) or not (0)\n"
           "# TYPE hydrogen_terminal_enabled gauge\n"
           "hydrogen_terminal_enabled %d\n"
           "# HELP hydrogen_terminal_sessions_active Current active terminal sessions\n"
           "# TYPE hydrogen_terminal_sessions_active gauge\n"
           "hydrogen_terminal_sessions_active %d\n"
           "# HELP hydrogen_terminal_sessions_max Maximum terminal sessions allowed\n"
           "# TYPE hydrogen_terminal_sessions_max gauge\n"
           "hydrogen_terminal_sessions_max %d\n",
           metrics->terminal.specific.terminal.enabled,
           metrics->terminal.specific.terminal.active_sessions,
           metrics->terminal.specific.terminal.max_sessions);

    // Queue Metrics
    APPEND("# HELP hydrogen_queue_entries Current number of entries in queue\n"
           "# TYPE hydrogen_queue_entries gauge\n"
           "hydrogen_queue_entries{queue=\"log\"} %d\n"
           "hydrogen_queue_entries{queue=\"print\"} %d\n"
           "# HELP hydrogen_queue_blocks Current number of memory blocks in queue\n"
           "# TYPE hydrogen_queue_blocks gauge\n"
           "hydrogen_queue_blocks{queue=\"log\"} %d\n"
           "hydrogen_queue_blocks{queue=\"print\"} %d\n"
           "# HELP hydrogen_queue_memory_bytes Memory usage per queue\n"
           "# TYPE hydrogen_queue_memory_bytes gauge\n"
           "hydrogen_queue_memory_bytes{queue=\"log\",type=\"virtual\"} %zu\n"
           "hydrogen_queue_memory_bytes{queue=\"log\",type=\"resident\"} %zu\n"
           "hydrogen_queue_memory_bytes{queue=\"print\",type=\"virtual\"} %zu\n"
           "hydrogen_queue_memory_bytes{queue=\"print\",type=\"resident\"} %zu\n",
           metrics->log_queue.entry_count,
           metrics->print_queue.entry_count,
           metrics->log_queue.block_count,
           metrics->print_queue.block_count,
           metrics->log_queue.virtual_bytes,
           metrics->log_queue.resident_bytes,
            metrics->print_queue.virtual_bytes,
            metrics->print_queue.resident_bytes);

    // Chat Metrics
    size_t chat_buffer_size = 8192;
    char* chat_buffer = malloc(chat_buffer_size);
    if (chat_buffer) {
        size_t chat_len = chat_metrics_generate_prometheus(chat_buffer, chat_buffer_size);
        if (chat_len > 0) {
            // Ensure we have room for chat metrics
            if (offset + chat_len >= buffer_size - 1) {
                size_t new_size = buffer_size + chat_len + 1024;
                char* new_buffer = realloc(output, new_size);
                if (new_buffer) {
                    output = new_buffer;
                    buffer_size = new_size;
                }
            }
            // Append chat metrics to output
            if (offset + chat_len < buffer_size) {
                memcpy(output + offset, chat_buffer, chat_len);
                offset += chat_len;
                output[offset] = '\0';
            }
        }
        free(chat_buffer);
    }

    // Mail Relay Metrics
    size_t mail_buffer_size = 4096;
    char* mail_buffer = malloc(mail_buffer_size);
    if (mail_buffer) {
        size_t mail_len = mailrelay_metrics_generate_prometheus(mail_buffer, mail_buffer_size);
        if (mail_len > 0) {
            if (offset + mail_len >= buffer_size - 1) {
                size_t new_size = buffer_size + mail_len + 1024;
                char* new_buffer = realloc(output, new_size);
                if (new_buffer) {
                    output = new_buffer;
                    buffer_size = new_size;
                }
            }
            if (offset + mail_len < buffer_size) {
                memcpy(output + offset, mail_buffer, mail_len);
                offset += mail_len;
                output[offset] = '\0';
            }
        }
        free(mail_buffer);
    }

    #undef APPEND
    return output;
}
