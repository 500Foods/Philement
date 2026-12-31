/*
 * Mock libmicrohttpd (MHD) functions implementation for unit testing
 */

#include "mock_libmicrohttpd.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <microhttpd.h>

// Project headers for TerminalConfig
#include <src/config/config_terminal.h>

// Mock state variables
static const char* mock_mhd_lookup_result = NULL;
static const union MHD_ConnectionInfo* mock_mhd_connection_info = NULL;
static bool mock_mhd_create_response_should_fail = false;
static bool mock_mhd_create_callback_response_should_fail = false;
static bool mock_mhd_add_header_should_fail = false;
static enum MHD_Result mock_mhd_queue_response_result = MHD_YES;
static unsigned int mock_mhd_last_status_code = 0;
static char *mock_mhd_last_body = NULL;
static bool mock_mhd_start_daemon_should_fail = false;
static const union MHD_DaemonInfo* mock_mhd_daemon_info_result = NULL;
static bool mock_mhd_suspend_should_fail = false;
static int mock_mhd_suspend_count = 0;
static int mock_mhd_resume_count = 0;
static enum MHD_Result mock_mhd_epoll_supported = MHD_YES;
static unsigned int mock_mhd_last_daemon_flags = 0;
static int mock_mhd_last_connection_limit = -1;
static int mock_mhd_last_per_ip_limit = -1;
static int mock_mhd_last_connection_timeout = -1;
static MHD_ContentReaderCallback mock_mhd_cr_callback = NULL;
static MHD_ContentReaderFreeCallback mock_mhd_cr_free = NULL;
static void *mock_mhd_cr_cls = NULL;

#define MOCK_MHD_MAX_HEADERS 32
static char mock_header_names[MOCK_MHD_MAX_HEADERS][64];
static char mock_header_values[MOCK_MHD_MAX_HEADERS][256];
static int mock_header_count = 0;

// For key-based lookup
typedef struct {
    const char* key;
    const char* value;
} MockLookupEntry;

static MockLookupEntry mock_lookup_entries[10];
static int mock_lookup_count = 0;

// For MHD_get_connection_values iteration
#define MOCK_MHD_MAX_VALUES 64
typedef struct {
    enum MHD_ValueKind kind;
    const char *key;
    const char *value;
} MockValueEntry;

static MockValueEntry mock_value_entries[MOCK_MHD_MAX_VALUES];
static int mock_value_count = 0;

/*
 * Mock implementation of MHD_get_connection_values
 * Iterates over pre-configured key-value pairs matching the requested kind,
 * invoking the provided iterator callback for each entry.
 */
__attribute__((weak))
int MHD_get_connection_values(struct MHD_Connection *connection,
                              enum MHD_ValueKind kind,
                              MHD_KeyValueIterator iterator,
                              void *iterator_cls) {
    (void)connection;
    int count = 0;
    if (!iterator) {
        return 0;
    }
    for (int i = 0; i < mock_value_count; i++) {
        if (mock_value_entries[i].kind == kind) {
            if (iterator(iterator_cls, kind,
                         mock_value_entries[i].key,
                         mock_value_entries[i].value) == MHD_YES) {
                count++;
            }
        }
    }
    return count;
}

/*
 * Mock implementation of MHD_lookup_connection_value
 * Use weak linkage to avoid conflicts with other test files
 */
__attribute__((weak))
const char* MHD_lookup_connection_value(struct MHD_Connection *connection,
                                         enum MHD_ValueKind kind,
                                         const char *key) {
    (void)connection; // Suppress unused parameter warning
    (void)kind;       // Suppress unused parameter warning

    // First check key-based lookups
    for (int i = 0; i < mock_lookup_count; i++) {
        if (strcmp(mock_lookup_entries[i].key, key) == 0) {
            return mock_lookup_entries[i].value;
        }
    }

    // Fall back to global mock if no key match
    return mock_mhd_lookup_result;
}

/*
 * Mock implementation of MHD_get_connection_info
 * Matches the actual microhttpd.h signature
 */
__attribute__((weak))
const union MHD_ConnectionInfo* MHD_get_connection_info(struct MHD_Connection *connection,
                                                        enum MHD_ConnectionInfoType info_type,
                                                        ...) {
    (void)connection; // Suppress unused parameter warning
    (void)info_type;  // Suppress unused parameter warning

    // Return the mock connection info
    return mock_mhd_connection_info;
}

/*
 * Mock implementation of MHD_get_daemon_info
 * Matches the actual microhttpd.h signature
 */
__attribute__((weak))
const union MHD_DaemonInfo* MHD_get_daemon_info(struct MHD_Daemon *daemon,
                                               enum MHD_DaemonInfoType info_type,
                                               ...) {
    (void)daemon;     // Suppress unused parameter warning
    (void)info_type;  // Suppress unused parameter warning


    // Return the mock daemon info
    return mock_mhd_daemon_info_result;
}

/*
 * Mock implementation of MHD_create_response_from_buffer
 */
__attribute__((weak))
// cppcheck-suppress[constParameterPointer] - libmicrohttpd requires void *buffer
struct MHD_Response* MHD_create_response_from_buffer(size_t size, void *buffer,
                                                    enum MHD_ResponseMemoryMode mode) {
    (void)mode;

    if (mock_mhd_create_response_should_fail) {
        return NULL;
    }

    free(mock_mhd_last_body);
    mock_mhd_last_body = NULL;
    if (buffer && size > 0) {
        mock_mhd_last_body = malloc(size + 1);
        if (mock_mhd_last_body) {
            memcpy(mock_mhd_last_body, buffer, size);
            mock_mhd_last_body[size] = '\0';
        }
    } else {
        mock_mhd_last_body = calloc(1, 1);
    }

    // Return a dummy non-NULL pointer to simulate success
    return (struct MHD_Response*)0xDEADBEEF;
}

/*
 * Mock implementation of MHD_create_response_from_fd
 */
__attribute__((weak))
struct MHD_Response* MHD_create_response_from_fd(size_t size, int fd) {
    (void)size; (void)fd;

    if (mock_mhd_create_response_should_fail) {
        return NULL;
    }

    // Return a dummy non-NULL pointer to simulate success
    return (struct MHD_Response*)0xDEADBEEF;
}

__attribute__((weak))
struct MHD_Response* MHD_create_response_from_callback(uint64_t size,
                                                       size_t block_size,
                                                       MHD_ContentReaderCallback crc,
                                                       void *crc_cls,
                                                       MHD_ContentReaderFreeCallback crfc) {
    (void)size;
    (void)block_size;
    if (mock_mhd_create_response_should_fail || mock_mhd_create_callback_response_should_fail) {
        return NULL;
    }
    mock_mhd_cr_callback = crc;
    mock_mhd_cr_free = crfc;
    mock_mhd_cr_cls = crc_cls;
    return (struct MHD_Response*)0xDEADBEEF;
}

/*
 * Mock implementation of MHD_add_response_header
 */
__attribute__((weak))
enum MHD_Result MHD_add_response_header(struct MHD_Response *response,
                                       const char *header, const char *content) {
    (void)response;

    if (header && content && mock_header_count < MOCK_MHD_MAX_HEADERS) {
        snprintf(mock_header_names[mock_header_count],
                 sizeof(mock_header_names[0]), "%s", header);
        snprintf(mock_header_values[mock_header_count],
                 sizeof(mock_header_values[0]), "%s", content);
        mock_header_count++;
    }

    return mock_mhd_add_header_should_fail ? MHD_NO : MHD_YES;
}

/*
 * Mock implementation of MHD_queue_response
 */
__attribute__((weak))
enum MHD_Result MHD_queue_response(struct MHD_Connection *connection,
                                  unsigned int status_code,
                                  struct MHD_Response *response) {
    (void)connection; (void)response;
    mock_mhd_last_status_code = status_code;

    return mock_mhd_queue_response_result;
}

/*
 * Mock implementation of MHD_destroy_response
 */
__attribute__((weak))
void MHD_destroy_response(struct MHD_Response *response) {
    (void)response;
    // Mock cleanup - do nothing
}

/*
 * Read the options both Hydrogen daemons pass. An unknown option stops the
 * walk so a new option cannot pull the next argument off the stack.
 */
static void mock_mhd_consume_options(va_list ap) {
    for (;;) {
        int opt = va_arg(ap, int);
        if (opt == MHD_OPTION_END) {
            return;
        }
        switch (opt) {
            case MHD_OPTION_CONNECTION_MEMORY_LIMIT:
            case MHD_OPTION_CONNECTION_MEMORY_INCREMENT:
            case MHD_OPTION_THREAD_STACK_SIZE:
                (void)va_arg(ap, size_t);
                break;
            case MHD_OPTION_CONNECTION_LIMIT:
                mock_mhd_last_connection_limit = (int)va_arg(ap, unsigned int);
                break;
            case MHD_OPTION_CONNECTION_TIMEOUT:
                mock_mhd_last_connection_timeout = (int)va_arg(ap, unsigned int);
                break;
            case MHD_OPTION_PER_IP_CONNECTION_LIMIT:
                mock_mhd_last_per_ip_limit = (int)va_arg(ap, unsigned int);
                break;
            case MHD_OPTION_THREAD_POOL_SIZE:
            case MHD_OPTION_LISTENING_ADDRESS_REUSE:
                (void)va_arg(ap, unsigned int);
                break;
            case MHD_OPTION_NOTIFY_COMPLETED:
            case MHD_OPTION_EXTERNAL_LOGGER:
            case MHD_OPTION_URI_LOG_CALLBACK:
                (void)va_arg(ap, void *);
                (void)va_arg(ap, void *);
                break;
            case MHD_OPTION_SOCK_ADDR:
                (void)va_arg(ap, void *);
                break;
            default:
                return;
        }
    }
}

/*
 * Mock implementation of MHD_start_daemon
 */
__attribute__((weak))
struct MHD_Daemon* MHD_start_daemon(unsigned int flags, uint16_t port,
                                   MHD_AcceptPolicyCallback apc, void *apc_cls,
                                   MHD_AccessHandlerCallback dh, void *dh_cls, ...) {
    va_list ap;

    (void)port; (void)apc; (void)apc_cls; (void)dh; (void)dh_cls;
    mock_mhd_last_daemon_flags = flags;
    va_start(ap, dh_cls);
    mock_mhd_consume_options(ap);
    va_end(ap);

    if (mock_mhd_start_daemon_should_fail) {
        return NULL;
    }

    // Return a dummy non-NULL pointer to simulate success
    return (struct MHD_Daemon*)0xCAFEBABE;
}

/*
 * Mock implementation of MHD_stop_daemon
 */
__attribute__((weak))
void MHD_stop_daemon(struct MHD_Daemon *daemon) {
    (void)daemon;
}

__attribute__((weak))
void MHD_suspend_connection(struct MHD_Connection *connection) {
    (void)connection;
    if (mock_mhd_suspend_should_fail) {
        return;
    }
    mock_mhd_suspend_count++;
}

__attribute__((weak))
void MHD_resume_connection(struct MHD_Connection *connection) {
    (void)connection;
    mock_mhd_resume_count++;
}

__attribute__((weak))
enum MHD_Result MHD_is_feature_supported(enum MHD_FEATURE feature) {
    if (feature == MHD_FEATURE_EPOLL) {
        return mock_mhd_epoll_supported;
    }
    return MHD_NO;
}

/*
 * Reset all mock state
 */
void mock_mhd_reset_all(void) {
    if (mock_mhd_lookup_result) {
        free((void*)mock_mhd_lookup_result);
        mock_mhd_lookup_result = NULL;
    }
    mock_mhd_connection_info = NULL;
    mock_mhd_create_response_should_fail = false;
    mock_mhd_create_callback_response_should_fail = false;
    mock_mhd_add_header_should_fail = false;
    mock_mhd_queue_response_result = MHD_YES;
    mock_mhd_last_status_code = 0;
    free(mock_mhd_last_body);
    mock_mhd_last_body = NULL;
    mock_mhd_start_daemon_should_fail = false;
    mock_mhd_daemon_info_result = NULL;
    mock_mhd_suspend_count = 0;
    mock_mhd_resume_count = 0;
    mock_mhd_suspend_should_fail = false;
    mock_mhd_epoll_supported = MHD_YES;
    mock_mhd_last_daemon_flags = 0;
    mock_mhd_last_connection_limit = -1;
    mock_mhd_last_per_ip_limit = -1;
    mock_mhd_last_connection_timeout = -1;
    mock_mhd_cr_callback = NULL;
    mock_mhd_cr_free = NULL;
    mock_mhd_cr_cls = NULL;

    // Reset key-based lookups
    for (int i = 0; i < mock_lookup_count; i++) {
        if (mock_lookup_entries[i].key) free((void*)mock_lookup_entries[i].key);
        if (mock_lookup_entries[i].value) free((void*)mock_lookup_entries[i].value);
    }
    mock_lookup_count = 0;
    mock_header_count = 0;
    mock_mhd_clear_values();
}

const char *mock_mhd_get_last_body(void) {
    return mock_mhd_last_body;
}

bool mock_mhd_header_was_added(const char *header, const char *content) {
    int i;

    if (!header || !content) {
        return false;
    }
    for (i = 0; i < mock_header_count; i++) {
        if (strcmp(mock_header_names[i], header) == 0 &&
            strcmp(mock_header_values[i], content) == 0) {
            return true;
        }
    }
    return false;
}

bool mock_mhd_header_name_added(const char *header) {
    int i;

    if (!header) {
        return false;
    }
    for (i = 0; i < mock_header_count; i++) {
        if (strcmp(mock_header_names[i], header) == 0) {
            return true;
        }
    }
    return false;
}

void *mock_mhd_get_callback_cls(void) {
    return mock_mhd_cr_cls;
}

MHD_ContentReaderCallback mock_mhd_get_content_reader(void) {
    return mock_mhd_cr_callback;
}

MHD_ContentReaderFreeCallback mock_mhd_get_content_reader_free(void) {
    return mock_mhd_cr_free;
}

/*
 * Set the result that MHD_lookup_connection_value should return
 */
void mock_mhd_set_lookup_result(const char *result) {
    if (mock_mhd_lookup_result) {
        free((void*)mock_mhd_lookup_result);
    }

    if (result) {
        mock_mhd_lookup_result = strdup(result);
    } else {
        mock_mhd_lookup_result = NULL;
    }
}

/*
 * Add a key-value pair for lookup
 */
void mock_mhd_add_lookup(const char* key, const char* value) {
    if (mock_lookup_count >= 10) {
        return; // Max entries reached
    }

    mock_lookup_entries[mock_lookup_count].key = strdup(key);
    mock_lookup_entries[mock_lookup_count].value = value ? strdup(value) : NULL;
    mock_lookup_count++;
}

/*
 * Get the current mock lookup result
 */
const char* mock_mhd_get_lookup_result(void) {
    return mock_mhd_lookup_result;
}

/*
 * Set the mock connection info result
 */
void mock_mhd_set_connection_info(const union MHD_ConnectionInfo *info) {
    mock_mhd_connection_info = info;
}

/*
 * Add a key-value pair that MHD_get_connection_values will expose for the
 * given value kind (e.g., MHD_POSTDATA_KIND, MHD_GET_ARGUMENT_KIND).
 */
void mock_mhd_add_value(enum MHD_ValueKind kind, const char *key, const char *value) {
    if (mock_value_count >= MOCK_MHD_MAX_VALUES) {
        return;
    }
    mock_value_entries[mock_value_count].kind = kind;
    mock_value_entries[mock_value_count].key = key ? strdup(key) : NULL;
    mock_value_entries[mock_value_count].value = value ? strdup(value) : NULL;
    mock_value_count++;
}

/*
 * Clear all key-value entries registered via mock_mhd_add_value
 */
void mock_mhd_clear_values(void) {
    for (int i = 0; i < mock_value_count; i++) {
        if (mock_value_entries[i].key) free((void*)mock_value_entries[i].key);
        if (mock_value_entries[i].value) free((void*)mock_value_entries[i].value);
    }
    mock_value_count = 0;
}

int mock_mhd_get_value_count(void) {
    return mock_value_count;
}

// Session management mock state variables
static bool mock_session_has_capacity = true;
static TerminalSession *mock_session_create_result = NULL;
static int mock_session_send_result = 0;
static bool mock_session_resize_result = true;
static size_t mock_session_connections = 0;
static size_t mock_session_max_connections = 10;

/*
 * Mock implementation of session_manager_has_capacity
 */
__attribute__((weak))
bool session_manager_has_capacity(void) {
    return mock_session_has_capacity;
}

/*
 * Mock implementation of create_terminal_session
 */
__attribute__((weak))
TerminalSession* create_terminal_session(const char *shell_command, int rows, int cols) {
    (void)shell_command; // Suppress unused parameter warning
    (void)rows;          // Suppress unused parameter warning
    (void)cols;          // Suppress unused parameter warning

    return mock_session_create_result;
}

/*
 * Mock implementation of remove_terminal_session
 */
__attribute__((weak))
bool remove_terminal_session(TerminalSession *session) {
    (void)session; // Suppress unused parameter warning
    // Mock cleanup - return success
    return true;
}

/*
 * Mock implementation of send_data_to_session
 */
__attribute__((weak))
int send_data_to_session(TerminalSession *session, const char *data, size_t data_size) {
    (void)session;  // Suppress unused parameter warning
    (void)data;     // Suppress unused parameter warning
    (void)data_size; // Suppress unused parameter warning

    return mock_session_send_result;
}

/*
 * Mock implementation of update_session_activity
 */
__attribute__((weak))
void update_session_activity(TerminalSession *session) {
    (void)session; // Suppress unused parameter warning
    // Mock activity update - do nothing
}

/*
 * Mock implementation of resize_terminal_session
 */
__attribute__((weak))
bool resize_terminal_session(TerminalSession *session, int rows, int cols) {
    (void)session; // Suppress unused parameter warning
    (void)rows;    // Suppress unused parameter warning
    (void)cols;    // Suppress unused parameter warning

    return mock_session_resize_result;
}

/*
 * Mock implementation of get_session_manager_stats
 */
#ifdef USE_MOCK_LIBMICROHTTPD
bool get_session_manager_stats(size_t *connections, size_t *max_connections) {
    if (connections) {
        *connections = mock_session_connections;
    }
    if (max_connections) {
        *max_connections = mock_session_max_connections;
    }
    return true;
}
#endif

/*
 * Reset all session mock state
 */
void mock_session_reset_all(void) {
    mock_session_has_capacity = true;
    mock_session_create_result = NULL;
    mock_session_send_result = 0;
    mock_session_resize_result = true;
    mock_session_connections = 0;
    mock_session_max_connections = 10;
}

/*
 * Set the mock result for session_manager_has_capacity
 */
void mock_session_set_has_capacity(bool capacity) {
    mock_session_has_capacity = capacity;
}

/*
 * Set the mock result for create_terminal_session
 */
void mock_session_set_create_result(TerminalSession *session) {
    mock_session_create_result = session;
}

/*
 * Set the mock result for send_data_to_session
 */
void mock_session_set_send_result(int result) {
    mock_session_send_result = result;
}

/*
 * Set the mock result for resize_terminal_session
 */
void mock_session_set_resize_result(bool result) {
    mock_session_resize_result = result;
}

/*
 * Set the mock stats for get_session_manager_stats
 */
void mock_session_set_stats(size_t connections, size_t max_connections) {
    mock_session_connections = connections;
    mock_session_max_connections = max_connections;
}

/*
 * Set whether MHD_create_response_from_buffer should fail
 */
void mock_mhd_set_create_response_should_fail(bool should_fail) {
    mock_mhd_create_response_should_fail = should_fail;
}

void mock_mhd_set_create_callback_response_should_fail(bool should_fail) {
    mock_mhd_create_callback_response_should_fail = should_fail;
}

/*
 * Set whether MHD_add_response_header should fail
 */
void mock_mhd_set_add_header_should_fail(bool should_fail) {
    mock_mhd_add_header_should_fail = should_fail;
}

/*
 * Set the result that MHD_queue_response should return
 */
void mock_mhd_set_queue_response_result(enum MHD_Result result) {
    mock_mhd_queue_response_result = result;
}

unsigned int mock_mhd_get_last_status_code(void) {
    return mock_mhd_last_status_code;
}

/*
 * Set whether MHD_start_daemon should fail
 */
void mock_mhd_set_start_daemon_should_fail(bool should_fail) {
    mock_mhd_start_daemon_should_fail = should_fail;
}

/*
 * Set the result that MHD_get_daemon_info should return
 */
void mock_mhd_set_daemon_info_result(const union MHD_DaemonInfo *info) {
    mock_mhd_daemon_info_result = info;
}

int mock_mhd_get_suspend_count(void) {
    return mock_mhd_suspend_count;
}

int mock_mhd_get_resume_count(void) {
    return mock_mhd_resume_count;
}

void mock_mhd_set_suspend_should_fail(bool should_fail) {
    mock_mhd_suspend_should_fail = should_fail;
}

void mock_mhd_set_epoll_supported(bool supported) {
    mock_mhd_epoll_supported = supported ? MHD_YES : MHD_NO;
}

unsigned int mock_mhd_get_last_daemon_flags(void) {
    return mock_mhd_last_daemon_flags;
}

int mock_mhd_get_last_connection_limit(void) {
    return mock_mhd_last_connection_limit;
}

int mock_mhd_get_last_per_ip_limit(void) {
    return mock_mhd_last_per_ip_limit;
}

int mock_mhd_get_last_connection_timeout(void) {
    return mock_mhd_last_connection_timeout;
}
