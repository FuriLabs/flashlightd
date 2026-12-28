/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef FLASHLIGHTD_H
#define FLASHLIGHTD_H

#include <gst/gst.h>
#include <gio/gio.h>

typedef struct _CameraHalTorch CameraHalTorch;

typedef struct {
    GDBusConnection *connection;
    guint registration_id;
    GSList *sysfs_path;
    GstElement *pipeline;
    CameraHalTorch *camera_hal;
    guint brightness;
    guint max_brightness;
    gboolean scalable;
    gboolean use_sysfs;
    gboolean force_sysfs;
    gchar *scalable_path;
    guint scalable_max_brightness;
} FlashlightServer;

/* sysfs.c */
void initialize_sysfs_paths(FlashlightServer *server);
void initialize_max_brightness(FlashlightServer *server);
gboolean set_flashlight_sysfs(FlashlightServer *server);

/* gstreamer.c */
void set_flashlight_gstreamer(FlashlightServer *server);

/* camera_hal.c */
CameraHalTorch *camera_hal_torch_new(void);
gboolean camera_hal_torch_set(CameraHalTorch *torch, gboolean on);
void camera_hal_torch_free(CameraHalTorch *torch);

#endif /* FLASHLIGHTD_H */
