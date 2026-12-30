/*
 * Process Metrics Collection Implementation
 */

// Global includes 
#include <src/hydrogen.h>

// Local includes
#include "status_process.h"
#include <src/webserver/web_server_core.h>
#include <src/database/database.h>
#include <src/scripting/scoreboard_json.h>
#include <src/mcp/mcp_stats.h>
#include <src/nats/nats_stats.h>
#include <src/terminal/terminal.h>
#include <src/terminal/terminal_session.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>

// External service thread structures
extern ServiceThreads logging_threads;
extern ServiceThreads webserver_threads;
extern ServiceThreads websocket_threads;
extern ServiceThreads mdns_server_threads;
extern ServiceThreads print_threads;
extern ServiceThreads database_threads;
extern ServiceThreads scripting_threads;
extern ServiceThreads mcp_threads;
extern ServiceThreads nats_threads;

// External queue memory structures
extern QueueMemoryMetrics log_queue_memory;
extern QueueMemoryMetrics webserver_queue_memory;
extern QueueMemoryMetrics websocket_queue_memory;
extern QueueMemoryMetrics mdns_server_queue_memory;
extern QueueMemoryMetrics print_queue_memory;
extern QueueMemoryMetrics database_queue_memory;
extern QueueMemoryMetrics mail_relay_queue_memory;
extern QueueMemoryMetrics notify_queue_memory;

// Forward declarations
 bool status_collect_process_memory(size_t *vmsize, size_t *vmrss, size_t *vmswap);

// Helper function to safely truncate strings
// Exposed for testing - was previously static
char* safe_truncate(char* dest, size_t dest_size, const char* src) {
    size_t src_len = strlen(src);
    size_t copy_len = src_len < dest_size - 1 ? src_len : dest_size - 1;
    memcpy(dest, src, copy_len);
    dest[copy_len] = '\0';
    return dest;
}

// Collect process memory metrics from /proc/self/status
 bool status_collect_process_memory(size_t *vmsize, size_t *vmrss, size_t *vmswap) {
    *vmsize = 0;
    *vmrss = 0;
    *vmswap = 0;
    
    FILE *status = fopen("/proc/self/status", "r");
    if (!status) {
        log_this(SR_STATUS, "Failed to open /proc/self/status", LOG_LEVEL_ERROR, 0);
        return false;
    }
    
    char line[256];  // Fixed size for /proc/self/status entries
    while (fgets(line, sizeof(line), status)) {
        if (strncmp(line, "VmSize:", 7) == 0) {
            sscanf(line, "VmSize: %zu", vmsize);
        } else if (strncmp(line, "VmRSS:", 6) == 0) {
            sscanf(line, "VmRSS: %zu", vmrss);
        } else if (strncmp(line, "VmSwap:", 7) == 0) {
            sscanf(line, "VmSwap: %zu", vmswap);
        }
    }
    
    fclose(status);
    *vmsize *= 1024;
    *vmrss *= 1024;
    *vmswap *= 1024;
    return true;
}

// Get process memory metrics from /proc/self/status
bool get_process_memory(size_t *vmsize, size_t *vmrss, size_t *vmswap) {
    return status_collect_process_memory(vmsize, vmrss, vmswap);
}

// Get socket information from /proc/net files
void get_socket_info(ino_t inode, char *proto, int *port) {
    char path[64];  // System path buffer - fixed size for /proc paths
    const char *net_files[] = {
        "tcp", "tcp6", "udp", "udp6"
    };
    
    *port = 0;
    proto[0] = '\0';
    
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof(path), "/proc/net/%s", net_files[i]);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        
        char line[256];  // Fixed size for /proc/net entries
        if (!fgets(line, sizeof(line), f)) { // Skip header
            fclose(f);
            continue;
        }
        
        while (fgets(line, sizeof(line), f)) {
            unsigned local_port;
            ino_t socket_inode;
            if (sscanf(line, "%*x: %*x:%x %*x:%*x %*x %*x:%*x %*x:%*x %*x %*d %*d %lu",
                &local_port, &socket_inode) == 2) {
                if (socket_inode == inode) {
                    *port = (int)local_port;
                    snprintf(proto, 32, "%s", net_files[i]);  // 32 = size of proto buffer
                    fclose(f);
                    return;
                }
            }
        }
        fclose(f);
    }
}

// Get detailed information about a specific file descriptor
void get_fd_info(int fd, FileDescriptorInfo *info) {
    char path[64], target[256];  // System path buffers
    struct stat st;
    
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    ssize_t len = readlink(path, target, sizeof(target) - 1);
    if (len < 0) {
        safe_truncate(info->type, sizeof(info->type), "unknown");
        safe_truncate(info->description, sizeof(info->description), "error reading link");
        return;
    }
    target[len] = '\0';
    
    if (fstat(fd, &st) < 0) {
        safe_truncate(info->type, sizeof(info->type), "error");
        safe_truncate(info->description, sizeof(info->description), "fstat failed");
        return;
    }
    
    // Handle standard streams
    if (fd <= 2) {
        safe_truncate(info->type, sizeof(info->type), "stdio");
        const char *stream_name = (fd == 0) ? "stdin" : (fd == 1) ? "stdout" : "stderr";
        char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
        snprintf(temp, sizeof(temp), "%s: terminal", stream_name);
        safe_truncate(info->description, sizeof(info->description), temp);
        return;
    }

    // Handle socket
    if (S_ISSOCK(st.st_mode)) {
        char proto[32];
        int port;
        get_socket_info(st.st_ino, proto, &port);
        
        safe_truncate(info->type, sizeof(info->type), "socket");
        if (port > 0) {
            const char *service = "";
            if (port == app_config->webserver.port) service = SR_WEBSERVER;
            else if (port == app_config->websocket.port) service = SR_WEBSOCKET;
            else if (port == 5353) service = SR_MDNS_SERVER;
            
            char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
            if (service[0]) {
                snprintf(temp, sizeof(temp), "socket (%s port %d - %s)", proto, port, service);
            } else {
                snprintf(temp, sizeof(temp), "socket (%s port %d)", proto, port);
            }
            safe_truncate(info->description, sizeof(info->description), temp);
        } else if (strstr(target, "socket:[")) {
            struct sockaddr_storage addr;
            socklen_t addr_len = sizeof(addr);
            if (getsockname(fd, (struct sockaddr*)&addr, &addr_len) == 0) {
                if (addr.ss_family == AF_UNIX) {
                    const struct sockaddr_un *un = (struct sockaddr_un*)&addr;
                    if (un->sun_path[0]) {
                        char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
                        snprintf(temp, sizeof(temp), "Unix domain socket: %s", un->sun_path);
                        safe_truncate(info->description, sizeof(info->description), temp);
                    } else {
                        safe_truncate(info->description, sizeof(info->description), 
                                    "Unix domain socket: *");
                    }
                } else {
                    char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
                    snprintf(temp, sizeof(temp), "socket (inode: %lu)", st.st_ino);
                    safe_truncate(info->description, sizeof(info->description), temp);
                }
            } else {
                char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
                snprintf(temp, sizeof(temp), "socket (inode: %lu)", st.st_ino);
                safe_truncate(info->description, sizeof(info->description), temp);
            }
        }
        return;
    }
    
    // Handle anonymous inodes
    if (strncmp(target, "anon_inode:", 11) == 0) {
        safe_truncate(info->type, sizeof(info->type), "anon_inode");
        const char *anon_type = target + 11;
        if (strcmp(anon_type, "[eventfd]") == 0)
            safe_truncate(info->description, sizeof(info->description), "event notification channel");
        else if (strcmp(anon_type, "[eventpoll]") == 0)
            safe_truncate(info->description, sizeof(info->description), "epoll instance");
        else if (strcmp(anon_type, "[timerfd]") == 0)
            safe_truncate(info->description, sizeof(info->description), "timer notification");
        else {
            char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
            snprintf(temp, sizeof(temp), "anonymous inode: %s", anon_type);
            safe_truncate(info->description, sizeof(info->description), temp);
        }
        return;
    }
    
    // Handle regular files and other types
    if (S_ISREG(st.st_mode)) {
        safe_truncate(info->type, sizeof(info->type), "file");
        char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
        snprintf(temp, sizeof(temp), "file: %s", target);
        safe_truncate(info->description, sizeof(info->description), temp);
    } else if (strncmp(target, "/dev/", 5) == 0) {
        safe_truncate(info->type, sizeof(info->type), "device");
        if (strcmp(target, "/dev/urandom") == 0) {
            safe_truncate(info->description, sizeof(info->description), "random number source");
        } else {
            char temp[MAX_DESC_STRING * 2];  // Larger temp buffer
            snprintf(temp, sizeof(temp), "%s", target);
            safe_truncate(info->description, sizeof(info->description), temp);
        }
    } else {
        safe_truncate(info->type, sizeof(info->type), "other");
        safe_truncate(info->description, sizeof(info->description), target);
    }
}

// Collect file descriptor information.
// Single-pass grow: FDs can open/close between a count pass and a fill pass
// (common under multi-DB ASAN + concurrent HTTP), which previously overflowed
// a fixed calloc and could abort the prometheus/info handler mid-request.
bool collect_file_descriptors(FileDescriptorInfo **descriptors, int *count) {
    if (!descriptors || !count) {
        log_this(SR_STATUS, "NULL parameter passed to collect_file_descriptors", LOG_LEVEL_ERROR, 0);
        return false;
    }

    *descriptors = NULL;
    *count = 0;

    DIR *dir = opendir("/proc/self/fd");
    if (!dir) {
        log_this(SR_STATUS, "Failed to open /proc/self/fd", LOG_LEVEL_ERROR, 0);
        return false;
    }

    const struct dirent *ent;
    int capacity = 0;
    FileDescriptorInfo *list = NULL;

    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') {
            continue;
        }

        if (*count >= capacity) {
            int new_cap = capacity == 0 ? 64 : capacity * 2;
            FileDescriptorInfo *grown = realloc(list, (size_t)new_cap * sizeof(FileDescriptorInfo));
            if (!grown) {
                free(list);
                closedir(dir);
                *descriptors = NULL;
                *count = 0;
                return false;
            }
            list = grown;
            capacity = new_cap;
        }

        FileDescriptorInfo *info = &list[*count];
        memset(info, 0, sizeof(*info));
        info->fd = atoi(ent->d_name);
        get_fd_info(info->fd, info);
        (*count)++;
    }

    closedir(dir);
    *descriptors = list;
    return true;
}

// Count open FDs only (no per-FD /proc/net scans). Used by Prometheus which
// only exposes hydrogen_process_open_fds, not the detailed JSON file list.
bool count_open_file_descriptors(int *count) {
    if (!count) {
        return false;
    }
    *count = 0;

    DIR *dir = opendir("/proc/self/fd");
    if (!dir) {
        log_this(SR_STATUS, "Failed to open /proc/self/fd", LOG_LEVEL_ERROR, 0);
        return false;
    }

    const struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] != '.') {
            (*count)++;
        }
    }
    closedir(dir);
    return true;
}

// Convert ServiceThreads metrics to ServiceThreadMetrics
// Exposed for testing - was previously static
void convert_thread_metrics(const ServiceThreads *src, ServiceThreadMetrics *dest) {
    if (!src || !dest) return;
    
    dest->thread_count = src->thread_count;
    dest->thread_tids = malloc((size_t)src->thread_count * sizeof(pid_t));
    if (dest->thread_tids) {
        memcpy(dest->thread_tids, src->thread_tids, (size_t)src->thread_count * sizeof(pid_t));
    }
    dest->virtual_memory = src->virtual_memory;
    dest->resident_memory = src->resident_memory;
}

// Collect metrics for all services
bool collect_service_metrics(SystemMetrics *metrics, const WebSocketMetrics *ws_metrics) {
    HttpRuntimeMetrics http_metrics = {0};

    // Update all thread metrics first
    update_service_thread_metrics(&logging_threads);
    update_service_thread_metrics(&webserver_threads);
    update_service_thread_metrics(&websocket_threads);
    update_service_thread_metrics(&mdns_server_threads);
    update_service_thread_metrics(&print_threads);
    update_service_thread_metrics(&database_threads);

    get_http_runtime_metrics(&http_metrics);

    // Logging service
    metrics->logging.enabled = true;
    convert_thread_metrics(&logging_threads, &metrics->logging.threads);
    metrics->logging.specific.logging.message_count = (int)log_queue_memory.entry_count;

    // Web service
    metrics->webserver.enabled = (app_config->webserver.enable_ipv4 || app_config->webserver.enable_ipv6);
    convert_thread_metrics(&webserver_threads, &metrics->webserver.threads);
    metrics->webserver.specific.webserver.active_requests = (int)http_metrics.requests_in_flight;
    metrics->webserver.specific.webserver.total_requests = (int)http_metrics.requests_total;
    metrics->webserver.specific.webserver.current_connections = (int)http_metrics.current_connections;
    metrics->webserver.specific.webserver.api_post_contexts_current = (int)http_metrics.api_post_contexts_current;
    metrics->webserver.specific.webserver.upload_contexts_current = (int)http_metrics.upload_contexts_current;
    // New metrics for memory leak investigation
    metrics->webserver.specific.webserver.request_bytes_received = http_metrics.request_bytes_received;
    metrics->webserver.specific.webserver.request_bytes_sent = http_metrics.request_bytes_sent;
    metrics->webserver.specific.webserver.static_file_requests = http_metrics.static_file_requests;
    metrics->webserver.specific.webserver.api_requests = http_metrics.api_requests;
    metrics->webserver.specific.webserver.post_requests = http_metrics.post_requests;

    // WebSocket service
    metrics->websocket.enabled = (app_config->websocket.enable_ipv4 || app_config->websocket.enable_ipv6);
    convert_thread_metrics(&websocket_threads, &metrics->websocket.threads);
    if (ws_metrics) {
        metrics->websocket.specific.websocket.uptime = 
            time(NULL) - ws_metrics->server_start_time;
        metrics->websocket.specific.websocket.active_connections = 
            ws_metrics->active_connections;
        metrics->websocket.specific.websocket.total_connections = 
            ws_metrics->total_connections;
        metrics->websocket.specific.websocket.total_requests = 
            ws_metrics->total_requests;
    }

    // mDNS service
    metrics->mdns.enabled = (app_config->mdns_server.enable_ipv4 || app_config->mdns_server.enable_ipv6);
    convert_thread_metrics(&mdns_server_threads, &metrics->mdns.threads);
    metrics->mdns.specific.mdns.discovery_count = (int)mdns_server_queue_memory.entry_count;

    // Print service
    metrics->print.enabled = app_config->print.enabled;
    convert_thread_metrics(&print_threads, &metrics->print.threads);
    metrics->print.specific.print.queued_jobs = (int)print_queue_memory.entry_count;
    metrics->print.specific.print.completed_jobs = 0;

    // Database service metrics
    metrics->database.enabled = (app_config->databases.connection_count > 0);
    convert_thread_metrics(&database_threads, &metrics->database.threads);
    DatabaseMetrics db_metrics = {0};
    get_database_metrics(&db_metrics);
    metrics->database.specific.database.queries_executed_total = db_metrics.queries_executed_total;
    metrics->database.specific.database.queries_successful = db_metrics.queries_successful;
    metrics->database.specific.database.queries_failed = db_metrics.queries_failed;
    metrics->database.specific.database.queries_prepared_executed = db_metrics.queries_prepared_executed;
    metrics->database.specific.database.queries_direct_executed = db_metrics.queries_direct_executed;
    metrics->database.specific.database.bytes_sent_total = db_metrics.bytes_sent_total;
    metrics->database.specific.database.bytes_received_total = db_metrics.bytes_received_total;
    metrics->database.specific.database.prepared_statements_cached = db_metrics.prepared_statements_cached;
    metrics->database.specific.database.prepared_statements_evicted = db_metrics.prepared_statements_evicted;
    metrics->database.specific.database.prepared_statement_cache_hits = db_metrics.prepared_statement_cache_hits;
    metrics->database.specific.database.prepared_statement_cache_misses = db_metrics.prepared_statement_cache_misses;
    metrics->database.specific.database.connections_created = db_metrics.connections_created;
    metrics->database.specific.database.connections_closed = db_metrics.connections_closed;
    metrics->database.specific.database.connection_errors = db_metrics.connection_errors;

    // Update queue metrics
    metrics->log_queue.entry_count = (int)log_queue_memory.entry_count;
    metrics->log_queue.block_count = (int)log_queue_memory.block_count;
    metrics->log_queue.total_allocation = log_queue_memory.total_allocation;
    metrics->log_queue.virtual_bytes = log_queue_memory.metrics.virtual_bytes;
    metrics->log_queue.resident_bytes = log_queue_memory.metrics.resident_bytes;

    metrics->webserver_queue.entry_count = (int)webserver_queue_memory.entry_count;
    metrics->webserver_queue.block_count = (int)webserver_queue_memory.block_count;
    metrics->webserver_queue.total_allocation = webserver_queue_memory.total_allocation;
    metrics->webserver_queue.virtual_bytes = webserver_queue_memory.metrics.virtual_bytes;
    metrics->webserver_queue.resident_bytes = webserver_queue_memory.metrics.resident_bytes;

    metrics->websocket_queue.entry_count = (int)websocket_queue_memory.entry_count;
    metrics->websocket_queue.block_count = (int)websocket_queue_memory.block_count;
    metrics->websocket_queue.total_allocation = websocket_queue_memory.total_allocation;
    metrics->websocket_queue.virtual_bytes = websocket_queue_memory.metrics.virtual_bytes;
    metrics->websocket_queue.resident_bytes = websocket_queue_memory.metrics.resident_bytes;

    metrics->mdns_server_queue.entry_count = (int)mdns_server_queue_memory.entry_count;
    metrics->mdns_server_queue.block_count = (int)mdns_server_queue_memory.block_count;
    metrics->mdns_server_queue.total_allocation = mdns_server_queue_memory.total_allocation;
    metrics->mdns_server_queue.virtual_bytes = mdns_server_queue_memory.metrics.virtual_bytes;
    metrics->mdns_server_queue.resident_bytes = mdns_server_queue_memory.metrics.resident_bytes;

    metrics->print_queue.entry_count = (int)print_queue_memory.entry_count;
    metrics->print_queue.block_count = (int)print_queue_memory.block_count;
    metrics->print_queue.total_allocation = print_queue_memory.total_allocation;
    metrics->print_queue.virtual_bytes = print_queue_memory.metrics.virtual_bytes;
    metrics->print_queue.resident_bytes = print_queue_memory.metrics.resident_bytes;

    metrics->database_queue.entry_count = (int)database_queue_memory.entry_count;
    metrics->database_queue.block_count = (int)database_queue_memory.block_count;
    metrics->database_queue.total_allocation = database_queue_memory.total_allocation;
    metrics->database_queue.virtual_bytes = database_queue_memory.metrics.virtual_bytes;
    metrics->database_queue.resident_bytes = database_queue_memory.metrics.resident_bytes;

    metrics->mail_relay_queue.entry_count = (int)mail_relay_queue_memory.entry_count;
    metrics->mail_relay_queue.block_count = (int)mail_relay_queue_memory.block_count;
    metrics->mail_relay_queue.total_allocation = mail_relay_queue_memory.total_allocation;
    metrics->mail_relay_queue.virtual_bytes = mail_relay_queue_memory.metrics.virtual_bytes;
    metrics->mail_relay_queue.resident_bytes = mail_relay_queue_memory.metrics.resident_bytes;

    metrics->notify_queue.entry_count = (int)notify_queue_memory.entry_count;
    metrics->notify_queue.block_count = (int)notify_queue_memory.block_count;
    metrics->notify_queue.total_allocation = notify_queue_memory.total_allocation;
    metrics->notify_queue.virtual_bytes = notify_queue_memory.metrics.virtual_bytes;
    metrics->notify_queue.resident_bytes = notify_queue_memory.metrics.resident_bytes;

    // Scripting service metrics
    ScriptingMetrics scripting_metrics;
    scripting_collect_metrics(&scripting_metrics);
    metrics->scripting.enabled = scripting_metrics.enabled;
    metrics->scripting.threads.thread_count = scripting_metrics.worker_threads;
    metrics->scripting.specific.scripting.enabled = scripting_metrics.enabled;
    metrics->scripting.specific.scripting.worker_threads = scripting_metrics.worker_threads;
    metrics->scripting.specific.scripting.http_worker_threads = scripting_metrics.http_worker_threads;
    metrics->scripting.specific.scripting.total_jobs = scripting_metrics.total_jobs;
    metrics->scripting.specific.scripting.pending_jobs = scripting_metrics.pending_jobs;
    metrics->scripting.specific.scripting.running_jobs = scripting_metrics.running_jobs;
    metrics->scripting.specific.scripting.completed_jobs = scripting_metrics.completed_jobs;
    metrics->scripting.specific.scripting.failed_jobs = scripting_metrics.failed_jobs;
    metrics->scripting.specific.scripting.killed_jobs = scripting_metrics.killed_jobs;

    update_service_thread_metrics(&mcp_threads);
    {
        McpMetrics mcp_metrics;
        mcp_collect_metrics(&mcp_metrics);
        metrics->mcp.enabled = mcp_metrics.enabled;
        convert_thread_metrics(&mcp_threads, &metrics->mcp.threads);
        metrics->mcp.specific.mcp.sessions_active = mcp_metrics.sessions_active;
        metrics->mcp.specific.mcp.sessions_total = mcp_metrics.sessions_total;
        metrics->mcp.specific.mcp.sessions_expired = mcp_metrics.sessions_expired;
        metrics->mcp.specific.mcp.rpc_received = mcp_metrics.rpc_received;
        metrics->mcp.specific.mcp.rpc_succeeded = mcp_metrics.rpc_succeeded;
        metrics->mcp.specific.mcp.rpc_failed = mcp_metrics.rpc_failed;
        metrics->mcp.specific.mcp.rpc_in_flight = mcp_metrics.rpc_in_flight;
        metrics->mcp.specific.mcp.auth_rejected = mcp_metrics.auth_rejected;
        metrics->mcp.specific.mcp.auth_rejected_missing = mcp_metrics.auth_rejected_missing;
        metrics->mcp.specific.mcp.auth_rejected_malformed = mcp_metrics.auth_rejected_malformed;
        metrics->mcp.specific.mcp.auth_rejected_hydrogen_jwt = mcp_metrics.auth_rejected_hydrogen_jwt;
        metrics->mcp.specific.mcp.auth_rejected_oidc_idp = mcp_metrics.auth_rejected_oidc_idp;
        metrics->mcp.specific.mcp.auth_rejected_oidc_rp = mcp_metrics.auth_rejected_oidc_rp;
        metrics->mcp.specific.mcp.auth_rejected_aud = mcp_metrics.auth_rejected_aud;
        metrics->mcp.specific.mcp.auth_rejected_scope = mcp_metrics.auth_rejected_scope;
        metrics->mcp.specific.mcp.auth_rejected_claims = mcp_metrics.auth_rejected_claims;
        metrics->mcp.specific.mcp.origin_rejected = mcp_metrics.origin_rejected;
        metrics->mcp.specific.mcp.dispatch_timeouts = mcp_metrics.dispatch_timeouts;
         metrics->mcp.specific.mcp.bytes_in = mcp_metrics.bytes_in;
         metrics->mcp.specific.mcp.bytes_out = mcp_metrics.bytes_out;
         metrics->mcp.specific.mcp.last_rpc_at = mcp_metrics.last_rpc_at;
     }

    update_service_thread_metrics(&nats_threads);
    {
        NatsMetrics nats_metrics;

        nats_stats_collect(&nats_metrics);
        metrics->nats.enabled = nats_metrics.enabled;
        convert_thread_metrics(&nats_threads, &metrics->nats.threads);
        metrics->nats.specific.nats.published = nats_metrics.published;
        metrics->nats.specific.nats.received = nats_metrics.received;
        metrics->nats.specific.nats.reconnects = nats_metrics.reconnects;
        metrics->nats.specific.nats.peers = nats_metrics.peers;
        metrics->nats.specific.nats.alive = nats_metrics.alive;
        metrics->nats.specific.nats.link = nats_metrics.link;
    }

    // Terminal service metrics
    metrics->terminal.enabled = is_terminal_subsystem_initialized();
    metrics->terminal.specific.terminal.enabled = 
        is_terminal_subsystem_initialized() ? 1 : 0;
    size_t terminal_active = 0, terminal_max = 0;
    if (get_session_manager_stats(&terminal_active, &terminal_max)) {
        metrics->terminal.specific.terminal.max_sessions = (int)terminal_max;
        metrics->terminal.specific.terminal.active_sessions = (int)terminal_active;
    } else {
        metrics->terminal.specific.terminal.max_sessions = 0;
        metrics->terminal.specific.terminal.active_sessions = 0;
    }

    return true;
}
