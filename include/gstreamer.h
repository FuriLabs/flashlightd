/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef GSTREAMER_H
#define GSTREAMER_H

#include <glib.h>

typedef struct _GstTorch GstTorch;

/**
 * Initialize the GStreamer torch backend.
 *
 * @return The initialized GStreamer torch instance.
 */
GstTorch *
gst_torch_init(void);

/**
 * Turn the GStreamer flashlight on or off.
 *
 * @param torch The GStreamer torch instance.
 * @param on TRUE to turn on the flashlight, FALSE to turn it off.
 */
void
gst_set_flashlight(GstTorch *torch, gboolean on);

/**
 * Check whether the GStreamer torch pipeline is active.
 *
 * @param torch The GStreamer torch instance.
 * @return TRUE if the torch pipeline exists, FALSE otherwise.
 */
gboolean
gst_torch_is_active(GstTorch *torch);

/**
 * Turn off the flashlight and free the GStreamer torch backend.
 *
 * @param torch The GStreamer torch instance.
 */
void
gst_torch_free(GstTorch *torch);

#endif /* GSTREAMER_H */
