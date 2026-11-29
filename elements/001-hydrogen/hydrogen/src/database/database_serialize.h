/*
 * Database JSON Utilities - Shared JSON formatting functions
 *
 * Provides consistent JSON formatting across all database engines.
 */

#ifndef DATABASE_SERIALIZE_H
#define DATABASE_SERIALIZE_H

#include <stdbool.h>
#include <stddef.h>

// JSON escaping function - shared across all engines
int database_json_escape_string(const char* input, char* output, size_t output_size);

// JSON value formatting functions
bool database_json_format_value(const char* column_name, const char* value, bool is_numeric, bool is_null,
                               char* output, size_t output_size, size_t* written);

// JSON buffer management
bool database_json_ensure_buffer_capacity(char** buffer, size_t current_size,
                                         size_t* capacity, size_t needed_size);

// Append len bytes at offset *size (no strlen/strcat on the growing buffer),
// growing geometrically and keeping the buffer NUL-terminated
bool database_json_buffer_append(char** buffer, size_t* size, size_t* capacity,
                                 const char* piece, size_t len);

#endif // DATABASE_SERIALIZE_H