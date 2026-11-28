/*
  * MySQL Database Engine - Transaction Management Implementation
  *
  * Implements MySQL transaction management functions.
  */

// Project includes
#include <src/hydrogen.h>
#include <src/database/database.h>
#include <src/database/dbqueue/dbqueue.h>
#include <src/utils/utils_uuid.h>

// Local includes
#include "types.h"
#include "connection.h"
#include "transaction.h"

// External declarations for timeout checking (defined in connection.c)
extern bool mysql_check_timeout_expired(time_t start_time, int timeout_seconds);

// External declarations for libmysqlclient function pointers (defined in connection.c)
extern mysql_query_t mysql_query_ptr;
extern mysql_autocommit_t mysql_autocommit_ptr;
extern mysql_commit_t mysql_commit_ptr;
extern mysql_rollback_t mysql_rollback_ptr;
extern mysql_error_t mysql_error_ptr;

/*
 * Transaction Management
 */

bool mysql_begin_transaction(DatabaseHandle* connection, DatabaseIsolationLevel level, Transaction** transaction) {
    if (!connection || !transaction || connection->engine_type != DB_ENGINE_MYSQL) {
        return false;
    }

    MySQLConnection* mysql_conn = (MySQLConnection*)connection->connection_handle;
    if (!mysql_conn || !mysql_conn->connection) {
        return false;
    }

    // Determine isolation level string
    const char* isolation_str;
    switch (level) {
        case DB_ISOLATION_READ_UNCOMMITTED:
            isolation_str = "READ UNCOMMITTED";
            break;
        case DB_ISOLATION_READ_COMMITTED:
            isolation_str = "READ COMMITTED";
            break;
        case DB_ISOLATION_REPEATABLE_READ:
            isolation_str = "REPEATABLE READ";
            break;
        case DB_ISOLATION_SERIALIZABLE:
            isolation_str = "SERIALIZABLE";
            break;
        default:
            isolation_str = "REPEATABLE READ"; // MySQL default
    }

    // Set isolation level with timeout protection
    if (mysql_query_ptr) {
        char query[256];
        snprintf(query, sizeof(query), "SET SESSION TRANSACTION ISOLATION LEVEL %s", isolation_str);
        
        time_t start_time = time(NULL);
        int result = mysql_query_ptr(mysql_conn->connection, query);
        
        // Check if operation took too long
        if (mysql_check_timeout_expired(start_time, database_transaction_timeout_seconds(connection))) {
            log_this(SR_DATABASE, "MySQL SET ISOLATION LEVEL execution time exceeded %d seconds", LOG_LEVEL_ERROR, 1, database_transaction_timeout_seconds(connection));
            return false;
        }
        
        if (result != 0) {
            log_this(SR_DATABASE, "MySQL SET ISOLATION LEVEL failed", LOG_LEVEL_ERROR, 0);
            if (mysql_error_ptr) {
                const char* error_msg = mysql_error_ptr(mysql_conn->connection);
                if (error_msg && strlen(error_msg) > 0) {
                    log_this(SR_DATABASE, error_msg, LOG_LEVEL_ERROR, 0);
                }
            }
            return false;
        }
    }

    // Begin transaction with timeout protection
    time_t begin_time = time(NULL);
    if (mysql_autocommit_ptr) {
        if (mysql_autocommit_ptr(mysql_conn->connection, 0) != 0) {
            log_this(SR_DATABASE, "MySQL BEGIN TRANSACTION failed", LOG_LEVEL_ERROR, 0);
            if (mysql_error_ptr) {
                const char* error_msg = mysql_error_ptr(mysql_conn->connection);
                if (error_msg && strlen(error_msg) > 0) {
                    log_this(SR_DATABASE, error_msg, LOG_LEVEL_ERROR, 0);
                }
            }
            return false;
        }
    } else if (mysql_query_ptr) {
        if (mysql_query_ptr(mysql_conn->connection, "START TRANSACTION") != 0) {
            log_this(SR_DATABASE, "MySQL START TRANSACTION failed", LOG_LEVEL_ERROR, 0);
            if (mysql_error_ptr) {
                const char* error_msg = mysql_error_ptr(mysql_conn->connection);
                if (error_msg && strlen(error_msg) > 0) {
                    log_this(SR_DATABASE, error_msg, LOG_LEVEL_ERROR, 0);
                }
            }
            return false;
        }
    }
    
    // Check if begin transaction took too long
    if (mysql_check_timeout_expired(begin_time, database_transaction_timeout_seconds(connection))) {
        log_this(SR_DATABASE, "MySQL BEGIN TRANSACTION execution time exceeded %d seconds", LOG_LEVEL_ERROR, 1, database_transaction_timeout_seconds(connection));
        // Try to restore autocommit
        if (mysql_autocommit_ptr) {
            mysql_autocommit_ptr(mysql_conn->connection, 1);
        }
        return false;
    }

    // Create transaction structure
    Transaction* tx = calloc(1, sizeof(Transaction));
    if (!tx) {
        // Rollback on failure
        if (mysql_autocommit_ptr) {
            mysql_autocommit_ptr(mysql_conn->connection, 1);
        } else if (mysql_query_ptr) {
            mysql_query_ptr(mysql_conn->connection, "ROLLBACK");
        }
        return false;
    }

    {
        char uuid_buf[UUID_STR_LEN];
        generate_uuid(uuid_buf);
        tx->transaction_id = strdup(uuid_buf);
    }
    if (!tx->transaction_id) {
        if (mysql_autocommit_ptr) {
            mysql_autocommit_ptr(mysql_conn->connection, 1);
        } else if (mysql_query_ptr) {
            mysql_query_ptr(mysql_conn->connection, "ROLLBACK");
        }
        free(tx);
        return false;
    }
    tx->isolation_level = level;
    tx->started_at = time(NULL);
    tx->active = true;

    *transaction = tx;
    connection->current_transaction = tx;

    log_this(SR_DATABASE, "MySQL transaction started", LOG_LEVEL_TRACE, 0);
    return true;
}

bool mysql_commit_transaction(DatabaseHandle* connection, Transaction* transaction) {
    if (!connection || !transaction || connection->engine_type != DB_ENGINE_MYSQL) {
        return false;
    }

    MySQLConnection* mysql_conn = (MySQLConnection*)connection->connection_handle;
    if (!mysql_conn || !mysql_conn->connection) {
        return false;
    }

    // Commit transaction with timeout protection
    time_t start_time = time(NULL);
    if (mysql_commit_ptr) {
        if (mysql_commit_ptr(mysql_conn->connection) != 0) {
            log_this(SR_DATABASE, "MySQL COMMIT failed", LOG_LEVEL_ERROR, 0);
            if (mysql_error_ptr) {
                const char* error_msg = mysql_error_ptr(mysql_conn->connection);
                if (error_msg && strlen(error_msg) > 0) {
                    log_this(SR_DATABASE, error_msg, LOG_LEVEL_ERROR, 0);
                }
            }
            return false;
        }
    } else if (mysql_query_ptr) {
        if (mysql_query_ptr(mysql_conn->connection, "COMMIT") != 0) {
            log_this(SR_DATABASE, "MySQL COMMIT failed", LOG_LEVEL_ERROR, 0);
            if (mysql_error_ptr) {
                const char* error_msg = mysql_error_ptr(mysql_conn->connection);
                if (error_msg && strlen(error_msg) > 0) {
                    log_this(SR_DATABASE, error_msg, LOG_LEVEL_ERROR, 0);
                }
            }
            return false;
        }
    }
    
    // Check if commit took too long
    if (mysql_check_timeout_expired(start_time, database_transaction_timeout_seconds(connection))) {
        log_this(SR_DATABASE, "MySQL COMMIT execution time exceeded %d seconds", LOG_LEVEL_ERROR, 1, database_transaction_timeout_seconds(connection));
        return false;
    }

    // Re-enable autocommit
    if (mysql_autocommit_ptr) {
        mysql_autocommit_ptr(mysql_conn->connection, 1);
    }

    transaction->active = false;
    connection->current_transaction = NULL;

    log_this(SR_DATABASE, "MySQL transaction committed", LOG_LEVEL_TRACE, 0);
    return true;
}

bool mysql_rollback_transaction(DatabaseHandle* connection, Transaction* transaction) {
    if (!connection || !transaction || connection->engine_type != DB_ENGINE_MYSQL) {
        return false;
    }

    MySQLConnection* mysql_conn = (MySQLConnection*)connection->connection_handle;
    if (!mysql_conn || !mysql_conn->connection) {
        return false;
    }

    // Rollback transaction with timeout protection
    time_t start_time = time(NULL);
    if (mysql_rollback_ptr) {
        if (mysql_rollback_ptr(mysql_conn->connection) != 0) {
            log_this(SR_DATABASE, "MySQL ROLLBACK failed", LOG_LEVEL_ERROR, 0);
            if (mysql_error_ptr) {
                const char* error_msg = mysql_error_ptr(mysql_conn->connection);
                if (error_msg && strlen(error_msg) > 0) {
                    log_this(SR_DATABASE, error_msg, LOG_LEVEL_ERROR, 0);
                }
            }
            return false;
        }
    } else if (mysql_query_ptr) {
        if (mysql_query_ptr(mysql_conn->connection, "ROLLBACK") != 0) {
            log_this(SR_DATABASE, "MySQL ROLLBACK failed", LOG_LEVEL_ERROR, 0);
            if (mysql_error_ptr) {
                const char* error_msg = mysql_error_ptr(mysql_conn->connection);
                if (error_msg && strlen(error_msg) > 0) {
                    log_this(SR_DATABASE, error_msg, LOG_LEVEL_ERROR, 0);
                }
            }
            return false;
        }
    }
    
    // Check if rollback took too long
    if (mysql_check_timeout_expired(start_time, database_transaction_timeout_seconds(connection))) {
        log_this(SR_DATABASE, "MySQL ROLLBACK execution time exceeded %d seconds", LOG_LEVEL_ERROR, 1, database_transaction_timeout_seconds(connection));
        return false;
    }

    // Re-enable autocommit
    if (mysql_autocommit_ptr) {
        mysql_autocommit_ptr(mysql_conn->connection, 1);
    }

    transaction->active = false;
    connection->current_transaction = NULL;

    log_this(SR_DATABASE, "MySQL transaction rolled back", LOG_LEVEL_TRACE, 0);
    return true;
}