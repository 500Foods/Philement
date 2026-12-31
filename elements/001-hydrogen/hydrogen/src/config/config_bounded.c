/*
 * Strict integer configuration values.
 * Kept out of config_utils.c so that file stays under the 1000-line cap.
 */

#include <src/hydrogen.h>

#include "config_utils.h"

bool config_process_bounded_int(json_t *root, const char *section, const char *key,
                                int min_value, int max_value, int *out) {
    char path[96];
    json_t *section_obj = NULL;
    json_t *val = NULL;

    if (!section || !key || !out) {
        return false;
    }
    snprintf(path, sizeof(path), "%s.%s", section, key);
    if (root && json_is_object(root)) {
        section_obj = json_object_get(root, section);
    }
    if (section_obj && json_is_object(section_obj)) {
        val = json_object_get(section_obj, key);
    }
    if (val != NULL) {
        json_int_t number;

        if (!json_is_integer(val)) {
            log_this(SR_CONFIG, "%s must be an integer from %d to %d",
                     LOG_LEVEL_ERROR, 3, path, min_value, max_value);
            return false;
        }
        number = json_integer_value(val);
        if (number < (json_int_t)min_value || number > (json_int_t)max_value) {
            log_this(SR_CONFIG, "%s must be an integer from %d to %d",
                     LOG_LEVEL_ERROR, 3, path, min_value, max_value);
            return false;
        }
    }
    return process_config_value(root, (ConfigValue){.int_val = out},
                                CONFIG_TYPE_INT, path, section);
}
