/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#include "flashlightd.h"

void
set_flashlight_gstreamer(FlashlightServer *server)
{
    if (server->brightness == 0) {
        if (server->pipeline != NULL) {
            g_debug("Turning flashlight off via GStreamer");
            gst_element_set_state(server->pipeline, GST_STATE_NULL);
            gst_object_unref(server->pipeline);
            server->pipeline = NULL;
        }
    } else {
        if (server->pipeline == NULL) {
            g_debug("Turning flashlight on via GStreamer");
            GError *error = NULL;
            server->pipeline = gst_parse_launch("droidcamsrc video-torch=true mode=2 ! fakesink", &error);

            if (error != NULL) {
                g_warning("Failed to create GStreamer pipeline: %s", error->message);
                g_error_free(error);

                /* gst_parse_launch may return a partial pipeline with the error */
                if (server->pipeline != NULL) {
                    gst_object_unref(server->pipeline);
                    server->pipeline = NULL;
                }

                server->use_sysfs = TRUE;
                g_debug("Falling back to sysfs method");
                set_flashlight_sysfs(server);
                return;
            }

            GstStateChangeReturn ret = gst_element_set_state(server->pipeline, GST_STATE_PLAYING);
            if (ret == GST_STATE_CHANGE_FAILURE) {
                g_warning("Failed to set GStreamer pipeline to PLAYING state");
                /* its elements are only let go from the NULL state */
                gst_element_set_state(server->pipeline, GST_STATE_NULL);
                gst_object_unref(server->pipeline);
                server->pipeline = NULL;
                server->use_sysfs = TRUE;
                g_debug("Falling back to sysfs method");
                set_flashlight_sysfs(server);
            }
        }
    }
}
