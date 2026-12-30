/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef SYSFS_H
#define SYSFS_H

#include <glib.h>

typedef struct _SysfsTorch SysfsTorch;

/**
 * Initialize the sysfs torch backend.
 *
 * @return The initialized sysfs torch instance.
 */
SysfsTorch *
sysfs_torch_init(void);

/**
 * Turn the sysfs flashlight on or off.
 *
 * @param torch The sysfs torch instance.
 * @param on TRUE to turn on the flashlight, FALSE to turn it off.
 * @param brightness Requested brightness when turning on.
 * @return TRUE if at least one torch node accepted the write, FALSE otherwise.
 */
gboolean
sysfs_set_flashlight(SysfsTorch *torch, gboolean on, guint brightness);

/**
 * Get the maximum supported brightness.
 *
 * @param torch The sysfs torch instance.
 * @return The maximum brightness value.
 */
guint
sysfs_torch_get_max_brightness(SysfsTorch *torch);

/**
 * Check whether the flashlight supports adjustable brightness.
 *
 * @param torch The sysfs torch instance.
 * @return TRUE if brightness is scalable, FALSE otherwise.
 */
gboolean
sysfs_torch_is_scalable(SysfsTorch *torch);

/**
 * Free the sysfs torch backend.
 *
 * @param torch The sysfs torch instance.
 */
void
sysfs_torch_free(SysfsTorch *torch);

#endif /* SYSFS_H */
