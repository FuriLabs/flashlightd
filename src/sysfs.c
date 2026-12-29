/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#include "flashlightd.h"

static gboolean
read_file_contents(const gchar *path, gchar **content, gsize *length)
{
    g_debug("Reading file: %s", path);
    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        g_debug("File does not exist: %s", path);
        return FALSE;
    }

    return g_file_get_contents(path, content, length, NULL);
}

static gboolean
write_to_file(const char *path, const char *value)
{
    gboolean written = TRUE;

    g_debug("Writing to %s: %s", path, value);
    int fd = open(path, O_WRONLY);
    if (fd == -1) {
        perror("open");
        return FALSE;
    }

    if (write(fd, value, strlen(value)) == -1) {
        perror("write");
        written = FALSE;
    }

    close(fd);
    return written;
}

static guint
read_brightness_value(const gchar *path)
{
    gchar *content = NULL;
    gsize length = 0;
    guint value = 0;

    if (read_file_contents(path, &content, &length)) {
        value = atoi(g_strstrip(content));
        g_free(content);
    }

    return value;
}

static void
add_sysfs_paths(FlashlightServer *server, const gchar **paths, int count)
{
    for (int i = 0; i < count; i++) {
        server->sysfs_path = g_slist_append(server->sysfs_path, g_strdup(paths[i]));
    }
}

static void
load_custom_paths(FlashlightServer *server, const gchar *custom_file)
{
    gchar *content = NULL;
    gsize length = 0;

    if (read_file_contents(custom_file, &content, &length)) {
        g_debug("Reading custom paths from %s", custom_file);
        gchar **nodes = g_strsplit(content, ",", -1);
        int count = 0;

        for (int i = 0; nodes[i] != NULL; i++) {
            gchar *trimmed = g_strstrip(nodes[i]);
            if (strlen(trimmed) > 0) {
                server->sysfs_path = g_slist_append(server->sysfs_path, g_strdup(trimmed));
                count++;
                g_debug("Added custom path: %s", trimmed);
            }
        }

        g_debug("Added %d custom paths", count);
        g_strfreev(nodes);
        g_free(content);
    }
}

void
initialize_sysfs_paths(FlashlightServer *server)
{
    /* Default sysfs paths */
    const gchar *default_paths[] = {
        "/sys/class/leds/torch-light/brightness",
        "/sys/class/leds/flashlight/brightness",
        "/sys/class/leds/torch-light0/brightness",
        "/sys/class/leds/torch-light1/brightness",
        "/sys/class/leds/led:flash_torch/brightness",
        "/sys/class/leds/led:flash_0/brightness",
        "/sys/class/leds/led:flash_1/brightness",
        "/sys/class/leds/led:flash_2/brightness",
        "/sys/class/leds/led:flash_3/brightness",
        "/sys/class/leds/led:torch_0/brightness",
        "/sys/class/leds/led:torch_1/brightness",
        "/sys/class/leds/led:torch_2/brightness",
        "/sys/class/leds/led:torch_3/brightness",
        "/sys/class/leds/led:switch/brightness",
        "/sys/class/leds/led:switch_0/brightness",
        "/sys/class/leds/led:switch_1/brightness",
        "/sys/class/leds/led:switch_2/brightness",
        "/sys/devices/platform/soc/soc:i2c@1/i2c-23/23-0059/s2mpb02-led/leds/torch-sec1/brightness",
        "/sys/class/flashlight_core/flashlight/flashlight_torch"
    };

    add_sysfs_paths(server, default_paths, sizeof(default_paths) / sizeof(default_paths[0]));
    g_debug("Added %d default sysfs paths", g_slist_length(server->sysfs_path));

    /* Allow to override the sysfs list */
    const gchar *custom_nodes_file = "/usr/lib/furios/device/flashlightd-sysfs";
    if (g_file_test(custom_nodes_file, G_FILE_TEST_EXISTS))
        load_custom_paths(server, custom_nodes_file);
    else
        g_debug("No custom sysfs configuration file found at %s", custom_nodes_file);

    /* Count valid paths */
    int count = 0;
    GSList *current = server->sysfs_path;
    while (current != NULL) {
        const gchar *path = (const gchar *)current->data;
        if (g_file_test(path, G_FILE_TEST_EXISTS)) {
            g_debug("Found valid sysfs path: %s", path);
            count++;
        }
        current = current->next;
    }
    g_debug("Found %d valid sysfs paths out of %d total paths", count, g_slist_length(server->sysfs_path));
}

static gchar *
get_path_from_file(const gchar *file_path)
{
    if (!g_file_test(file_path, G_FILE_TEST_EXISTS)) {
        g_debug("Config file does not exist: %s", file_path);
        return NULL;
    }

    gchar *content = NULL;
    gsize length = 0;
    gchar *result = NULL;

    if (read_file_contents(file_path, &content, &length)) {
        g_strstrip(content);
        g_debug("Path from %s: '%s'", file_path, content);

        if (g_file_test(content, G_FILE_TEST_EXISTS)) {
            result = g_strdup(content);
            g_debug("Found valid path: %s", result);
        } else {
            g_debug("Path does not exist: %s", content);
        }
        g_free(content);
    }

    return result;
}

static void
load_scalable_config(FlashlightServer *server)
{
    const gchar *scalable_path_file = "/usr/lib/furios/device/flashlightd-scalable-path";
    gchar *scalable_path = get_path_from_file(scalable_path_file);

    if (scalable_path != NULL) {
        server->scalable_path = scalable_path;
        g_debug("Using custom scalable path: %s", server->scalable_path);

        /* Load max brightness value */
        const gchar *scalable_max_file = "/usr/lib/furios/device/flashlightd-scalable-max-path";
        gchar *max_path = get_path_from_file(scalable_max_file);

        if (max_path != NULL) {
            guint max_value = read_brightness_value(max_path);
            if (max_value > 0) {
                server->scalable_max_brightness = max_value;
                server->max_brightness = max_value;
                g_debug("Using custom max brightness: %u from file: %s",
                      server->scalable_max_brightness, max_path);
            }
            g_free(max_path);
        }
    }
}

void
initialize_max_brightness(FlashlightServer *server)
{
    server->max_brightness = 1;

    /* Find max brightness from LED sys files */
    GSList *current = server->sysfs_path;
    while (current != NULL) {
        const gchar *path = (const gchar *)current->data;
        gchar *max_path = g_strdup_printf("%s/../max_brightness", path);

        if (g_file_test(max_path, G_FILE_TEST_EXISTS)) {
            guint max_value = read_brightness_value(max_path);
            if (max_value > 0) {
                server->max_brightness = max_value;
                g_debug("Found max_brightness file: %s with value: %u", max_path, max_value);
                g_free(max_path);
                break;
            }
        }

        g_free(max_path);
        current = current->next;
    }

    if (server->max_brightness == 1)
        g_debug("No max_brightness file found, using default value: 1");

    /* Load scalable configuration */
    load_scalable_config(server);

    /* Determine if brightness is scalable */
    server->scalable = (server->max_brightness > 1);

    /* Allow to override scalable */
    if (g_file_test("/usr/lib/furios/device/flashlightd-no-scale", G_FILE_TEST_EXISTS))
        server->scalable = FALSE;
}

/* TRUE if one of the nodes took the value */
static gboolean
write_brightness_to_all_paths(FlashlightServer *server, guint value)
{
    gboolean written = FALSE;
    GSList *current = server->sysfs_path;
    while (current != NULL) {
        const gchar *path = (const gchar *)current->data;

        if (g_file_test(path, G_FILE_TEST_EXISTS)) {
            gchar *brightness_str = g_strdup_printf("%u\n", value);
            if (write_to_file(path, brightness_str))
                written = TRUE;
            g_debug("Writing %u to: %s", value, path);
            g_free(brightness_str);
        }

        current = current->next;
    }

    return written;
}

gboolean
set_flashlight_sysfs(FlashlightServer *server)
{
    gboolean success = FALSE;

    if (server->scalable_path != NULL && server->scalable) {
        /* Special case for devices with separate scaling node */
        if (server->brightness == 0) {
            success = write_brightness_to_all_paths(server, 0);
        } else {
            success = write_brightness_to_all_paths(server, 1);

            /* Set the brightness using the scaling node */
            if (g_file_test(server->scalable_path, G_FILE_TEST_EXISTS)) {
                guint scaled_value = server->brightness;
                if (scaled_value > server->scalable_max_brightness)
                    scaled_value = server->scalable_max_brightness;

                gchar *brightness_str = g_strdup_printf("%u\n", scaled_value);
                write_to_file(server->scalable_path, brightness_str);
                g_free(brightness_str);
                g_debug("Setting brightness - wrote %u to scaling path: %s",
                        scaled_value, server->scalable_path);
            }
        }
    } else {
        /* Single node for both turning on and scalable */
        GSList *current = server->sysfs_path;
        while (current != NULL) {
            const gchar *path = (const gchar *)current->data;

            if (g_file_test(path, G_FILE_TEST_EXISTS)) {
                guint value_to_write;

                if (server->scalable && server->brightness > 0) {
                    value_to_write = server->brightness;
                    if (value_to_write > server->max_brightness)
                        value_to_write = server->max_brightness;
                } else {
                    value_to_write = server->brightness > 0 ? 1 : 0;
                }

                gchar *brightness_str = g_strdup_printf("%u\n", value_to_write);
                if (write_to_file(path, brightness_str))
                    success = TRUE;
                g_debug("Writing %u to: %s", value_to_write, path);
                g_free(brightness_str);
            }

            current = current->next;
        }
    }

    return success;
}
