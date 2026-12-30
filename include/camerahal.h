/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 Herman van Hazendonk <github.com@herrie.org>
 */

#ifndef CAMERAHAL_H
#define CAMERAHAL_H

#include <glib.h>

typedef struct _CameraHalTorch CameraHalTorch;

/**
 * Create a camera HAL torch backend.
 *
 * @return The initialized camera HAL torch instance.
 */
CameraHalTorch *
camera_hal_torch_new(void);

/**
 * Turn the camera HAL flashlight on or off.
 *
 * @param torch The camera HAL torch instance.
 * @param on TRUE to turn on the flashlight, FALSE to turn it off.
 * @return TRUE if the camera HAL handled the request, FALSE otherwise.
 */
gboolean
camera_hal_set_torch(CameraHalTorch *torch, gboolean on);

/**
 * Turn off the flashlight and free the camera HAL torch backend.
 *
 * @param torch The camera HAL torch instance.
 */
void
camera_hal_torch_free(CameraHalTorch *torch);

#endif /* CAMERAHAL_H */
