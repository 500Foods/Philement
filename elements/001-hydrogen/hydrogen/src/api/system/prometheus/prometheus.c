/*
 * System Prometheus API Endpoint Implementation
 * 
 * Implements the /api/system/prometheus endpoint that provides system information
 * in a format compatible with Prometheus monitoring system.
 */

// Project includes 
#include <src/hydrogen.h>
#include <src/api/api_utils.h>
#include <src/api/system/system_service.h>
#include <src/status/status_formatters.h>
#include <src/websocket/websocket_server_internal.h>

// Local includes
#include "prometheus.h"

// External variables
extern WebSocketServerContext *ws_context;
extern volatile sig_atomic_t server_running;
extern volatile sig_atomic_t server_stopping;
extern volatile sig_atomic_t web_server_shutdown;
extern volatile sig_atomic_t print_queue_shutdown;
extern volatile sig_atomic_t log_queue_shutdown;
extern volatile sig_atomic_t mdns_server_system_shutdown;
extern volatile sig_atomic_t websocket_server_shutdown;

// Extract WebSocket metrics in a testable way
// This function can be mocked in unit tests
void extract_websocket_metrics_prometheus(WebSocketMetrics *metrics) {
    if (!metrics) return;

    // Initialize metrics to zero
    *metrics = (WebSocketMetrics){0};

    // Get WebSocket metrics if available
    if (ws_context) {
        pthread_mutex_lock(&ws_context->mutex);
        metrics->server_start_time = ws_context->start_time;
        metrics->active_connections = ws_context->active_connections;
        metrics->total_connections = ws_context->total_connections;
        metrics->total_requests = ws_context->total_requests;
        pthread_mutex_unlock(&ws_context->mutex);
    }
}

// Handle GET /api/system/prometheus requests
// Returns system metrics as Prometheus text (Content-Type: text/plain; charset=utf-8)
// This is not JSON and is not the same payload as /api/system/info.
// Success: 200 OK with Prometheus text
// Error: 500 Internal Server Error with error details
// Includes CORS headers for cross-origin access
enum MHD_Result handle_system_prometheus_request(struct MHD_Connection *connection)
{
    log_this(SR_API, "Handling prometheus endpoint request", LOG_LEVEL_DEBUG, 0);

    WebSocketMetrics metrics = {0};

    // Get WebSocket metrics using the testable function
    extract_websocket_metrics_prometheus(&metrics);

    // Get metrics in Prometheus format
#ifdef UNITY_TEST_MODE
    // In test mode, create a simple mock response
    char *prometheus_output = strdup("# HELP hydrogen_server_status Server status\n# TYPE hydrogen_server_status gauge\nhydrogen_server_status 1\n");
#else
    char *prometheus_output = get_system_status_prometheus(ws_context ? &metrics : NULL);
#endif
    if (!prometheus_output) {
        log_this(SR_API, "Failed to get metrics in Prometheus format", LOG_LEVEL_ERROR, 0);
        return MHD_NO;
    }

    log_this(SR_API, "Prometheus output length: %zu bytes", LOG_LEVEL_DEBUG, 1, strlen(prometheus_output));

    // Send response
    struct MHD_Response *response = MHD_create_response_from_buffer(
        strlen(prometheus_output),
        prometheus_output,
        MHD_RESPMEM_MUST_FREE  // MHD will free prometheus_output
    );

    if (!response) {
        log_this(SR_API, "MHD_create_response_from_buffer returned NULL for prometheus", LOG_LEVEL_ERROR, 0);
        free(prometheus_output);
        return MHD_NO;
    }

    // Set content type to text/plain for Prometheus
    MHD_add_response_header(response, "Content-Type", "text/plain; charset=utf-8");
    
    // Add CORS headers
    MHD_add_response_header(response, "Access-Control-Allow-Origin", "*");
    MHD_add_response_header(response, "Access-Control-Allow-Methods", "GET, OPTIONS");
    MHD_add_response_header(response, "Access-Control-Allow-Headers", "*");
    
    enum MHD_Result result = MHD_queue_response(connection, MHD_HTTP_OK, response);
    if (result == MHD_NO) {
        log_this(SR_API, "MHD_queue_response returned MHD_NO for prometheus endpoint", LOG_LEVEL_ERROR, 0);
    } else {
        log_this(SR_API, "Prometheus response queued successfully (MHD_YES)", LOG_LEVEL_DEBUG, 0);
    }
    MHD_destroy_response(response);
    
    return result;
}
