/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#include <gst/gst.h>

#include "gstreamer.h"

struct _GstTorch {
    GstElement *pipeline;
};

GstTorch *
gst_torch_init(void)
{
    return g_new0(GstTorch, 1);
}

void
gst_set_flashlight(GstTorch *torch, gboolean on)
{
    if (!on) {
        if (torch->pipeline != NULL) {
            g_debug("Turning flashlight off via GStreamer");
            gst_element_set_state(torch->pipeline, GST_STATE_NULL);
            gst_object_unref(torch->pipeline);
            torch->pipeline = NULL;
        }
    } else {
        if (torch->pipeline == NULL) {
            /* only devices that get here need GStreamer */
            if (!gst_is_initialized()) {
                g_debug("Initializing GStreamer");
                gst_init(NULL, NULL);
            }

            g_debug("Turning flashlight on via GStreamer");
            GError *error = NULL;
            torch->pipeline = gst_parse_launch("droidcamsrc video-torch=true mode=2 ! fakesink", &error);

            if (error != NULL) {
                g_warning("Failed to create GStreamer pipeline: %s", error->message);
                g_error_free(error);

                /* gst_parse_launch may return a partial pipeline with the error */
                if (torch->pipeline != NULL) {
                    gst_object_unref(torch->pipeline);
                    torch->pipeline = NULL;
                }

                return;
            }

            GstStateChangeReturn ret = gst_element_set_state(torch->pipeline, GST_STATE_PLAYING);
            if (ret == GST_STATE_CHANGE_FAILURE) {
                g_warning("Failed to set GStreamer pipeline to PLAYING state");
                /* its elements are only let go from the NULL state */
                gst_element_set_state(torch->pipeline, GST_STATE_NULL);
                gst_object_unref(torch->pipeline);
                torch->pipeline = NULL;
            }
        }
    }
}

gboolean
gst_torch_is_active(GstTorch *torch)
{
    return torch->pipeline != NULL;
}

void
gst_torch_free(GstTorch *torch)
{
    if (torch == NULL)
        return;

    gst_set_flashlight(torch, FALSE);
    g_free(torch);
}
