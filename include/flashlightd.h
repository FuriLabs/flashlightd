/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef FLASHLIGHTD_H
#define FLASHLIGHTD_H

#include <gio/gio.h>

#include "sysfs.h"
#include "gstreamer.h"
#include "camerahal.h"

typedef struct {
    GDBusConnection *connection;
    guint registration_id;
    SysfsTorch *sysfs;
    GstTorch *gst;
    CameraHalTorch *camera_hal;
    guint brightness;
} FlashlightServer;

#endif /* FLASHLIGHTD_H */
