/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 Herman van Hazendonk <github.com@herrie.org>
 */

#include <gbinder.h>

#include "flashlightd.h"

/*
 * The flash LED through the Android camera HAL: ICameraDevice.setTorchMode()
 * on the camera provider, over binder. This is for devices that have no sysfs
 * node for the flash, and unlike the GStreamer backend it does not open the
 * camera.
 */

/*
 * AIDL transaction codes follow the method order in the .aidl files and HIDL
 * ones the order in the .hal files, so the enums below must stay in that
 * order. A later HIDL minor version answers for the methods of the version
 * it extends, so provider@2.4 and device@3.2 cover every later one.
 */

#define CAMERA_AIDL_PROVIDER    "android.hardware.camera.provider.ICameraProvider"
#define CAMERA_AIDL_DEVICE      "android.hardware.camera.device.ICameraDevice"

#define CAMERA_HIDL_PROVIDER    "android.hardware.camera.provider@2.4::ICameraProvider"
#define CAMERA_HIDL_DEVICE      "android.hardware.camera.device@3.2::ICameraDevice"

/* android.hardware.camera.provider.ICameraProvider */
enum CameraProviderAidlFunctions {
    PROVIDER_AIDL_SET_CALLBACK = GBINDER_FIRST_CALL_TRANSACTION, /* 1 */
    PROVIDER_AIDL_GET_VENDOR_TAGS,                          /* 2 */
    PROVIDER_AIDL_GET_CAMERA_ID_LIST,                       /* 3 */
    PROVIDER_AIDL_GET_CAMERA_DEVICE_INTERFACE,              /* 4 */
};

/* android.hardware.camera.device.ICameraDevice */
enum CameraDeviceAidlFunctions {
    DEVICE_AIDL_GET_CAMERA_CHARACTERISTICS = GBINDER_FIRST_CALL_TRANSACTION, /* 1 */
    DEVICE_AIDL_GET_PHYSICAL_CAMERA_CHARACTERISTICS,        /* 2 */
    DEVICE_AIDL_GET_RESOURCE_COST,                          /* 3 */
    DEVICE_AIDL_IS_STREAM_COMBINATION_SUPPORTED,            /* 4 */
    DEVICE_AIDL_OPEN,                                       /* 5 */
    DEVICE_AIDL_OPEN_INJECTION_SESSION,                     /* 6 */
    DEVICE_AIDL_SET_TORCH_MODE,                             /* 7 */
};

/* android.hardware.camera.provider@2.4::ICameraProvider */
enum CameraProviderHidlFunctions {
    PROVIDER_HIDL_SET_CALLBACK = 1,
    PROVIDER_HIDL_GET_VENDOR_TAGS = 2,
    PROVIDER_HIDL_GET_CAMERA_ID_LIST = 3,
    PROVIDER_HIDL_IS_SET_TORCH_MODE_SUPPORTED = 4,
    PROVIDER_HIDL_GET_CAMERA_DEVICE_INTERFACE_V1_X = 5,
    PROVIDER_HIDL_GET_CAMERA_DEVICE_INTERFACE_V3_X = 6,
};

/* android.hardware.camera.device@3.2::ICameraDevice */
enum CameraDeviceHidlFunctions {
    DEVICE_HIDL_GET_RESOURCE_COST = 1,
    DEVICE_HIDL_GET_CAMERA_CHARACTERISTICS = 2,
    DEVICE_HIDL_SET_TORCH_MODE = 3,
};

/* android.hardware.camera.common Status, the same values in HIDL and AIDL */
#define CAMERA_STATUS_METHOD_NOT_SUPPORTED 4

/* AIDL exception code that is followed by a service specific error */
#define AIDL_EX_SERVICE_SPECIFIC (-8)

#define CAMERA_REPLY_FAILED (-1)

struct _CameraHalTorch {
    gboolean hidl;
    GBinderServiceManager *sm;
    GBinderRemoteObject *provider;
    gulong death_id;
    GBinderClient *device;
    gboolean on;
    gboolean no_flash;
};

/*
 * The status at the start of a reply: 0 for success, a positive camera HAL
 * Status if the HAL refused, negative if the reply could not be used.
 */
static gint
camera_hal_reply_status(gboolean hidl, GBinderReader *reader)
{
    gint32 code = 0;

    if (!gbinder_reader_read_int32(reader, &code))
        return CAMERA_REPLY_FAILED;

    if (hidl) {
        /* the transport status, then the Status the method returns */
        guint32 status = 0;

        if (code != 0) {
            g_debug("Camera HAL transport status: %d", code);
            return CAMERA_REPLY_FAILED;
        }

        if (!gbinder_reader_read_uint32(reader, &status))
            return CAMERA_REPLY_FAILED;

        return status > G_MAXINT ? CAMERA_REPLY_FAILED : (gint)status;
    }

    /* an exception code, 0 if the call went through */
    if (code == 0)
        return 0;

    gchar *message = gbinder_reader_read_string16(reader);
    gint32 stack_size = 0;
    gint32 error = 0;

    gbinder_reader_read_int32(reader, &stack_size);
    if (code == AIDL_EX_SERVICE_SPECIFIC)
        gbinder_reader_read_int32(reader, &error);

    g_debug("Camera HAL exception %d, error %d: %s", code, error, message != NULL ? message : "");
    g_free(message);

    return error > 0 ? error : CAMERA_REPLY_FAILED;
}

static gint
camera_hal_set_torch_mode(gboolean hidl, GBinderClient *device, gboolean on)
{
    GBinderLocalRequest *request = gbinder_client_new_request(device);
    GBinderRemoteReply *reply;
    GBinderWriter writer;
    GBinderReader reader;
    gint status = 0;
    gint result;

    if (request == NULL)
        return CAMERA_REPLY_FAILED;

    gbinder_local_request_init_writer(request, &writer);
    if (hidl)
        gbinder_writer_append_int32(&writer, on ? 1 : 0); /* TorchMode */
    else
        gbinder_writer_append_bool(&writer, on);

    reply = gbinder_client_transact_sync_reply(device,
                                               hidl ? DEVICE_HIDL_SET_TORCH_MODE : DEVICE_AIDL_SET_TORCH_MODE,
                                               request, &status);
    gbinder_local_request_unref(request);

    if (reply == NULL || status != GBINDER_STATUS_OK) {
        g_debug("setTorchMode transaction failed: %d", status);
        gbinder_remote_reply_unref(reply);
        return CAMERA_REPLY_FAILED;
    }

    gbinder_remote_reply_init_reader(reply, &reader);
    result = camera_hal_reply_status(hidl, &reader);
    gbinder_remote_reply_unref(reply);

    return result;
}

static GBinderClient *
camera_hal_get_device(gboolean hidl, GBinderClient *provider, const gchar *camera)
{
    GBinderLocalRequest *request = gbinder_client_new_request(provider);
    GBinderRemoteReply *reply;
    GBinderWriter writer;
    GBinderReader reader;
    GBinderClient *device = NULL;
    gint status = 0;

    if (request == NULL)
        return NULL;

    gbinder_local_request_init_writer(request, &writer);
    if (hidl)
        gbinder_writer_append_hidl_string(&writer, camera);
    else
        gbinder_writer_append_string16(&writer, camera);

    reply = gbinder_client_transact_sync_reply(provider,
                                               hidl ? PROVIDER_HIDL_GET_CAMERA_DEVICE_INTERFACE_V3_X
                                                    : PROVIDER_AIDL_GET_CAMERA_DEVICE_INTERFACE,
                                               request, &status);
    gbinder_local_request_unref(request);

    if (reply == NULL || status != GBINDER_STATUS_OK) {
        gbinder_remote_reply_unref(reply);
        return NULL;
    }

    gbinder_remote_reply_init_reader(reply, &reader);
    if (camera_hal_reply_status(hidl, &reader) == 0) {
        GBinderRemoteObject *object = gbinder_reader_read_object(&reader);

        if (object != NULL) {
            device = gbinder_client_new(object, hidl ? CAMERA_HIDL_DEVICE : CAMERA_AIDL_DEVICE);
            gbinder_remote_object_unref(object);
        }
    }

    gbinder_remote_reply_unref(reply);
    return device;
}

static gchar **
camera_hal_get_cameras(gboolean hidl, GBinderClient *provider)
{
    GBinderRemoteReply *reply;
    GBinderReader reader;
    GPtrArray *cameras = g_ptr_array_new();
    gint status = 0;

    reply = gbinder_client_transact_sync_reply(provider,
                                               hidl ? PROVIDER_HIDL_GET_CAMERA_ID_LIST
                                                    : PROVIDER_AIDL_GET_CAMERA_ID_LIST,
                                               NULL, &status);
    if (reply != NULL && status == GBINDER_STATUS_OK) {
        gbinder_remote_reply_init_reader(reply, &reader);
        if (camera_hal_reply_status(hidl, &reader) == 0) {
            if (hidl) {
                gchar **names = gbinder_reader_read_hidl_string_vec(&reader);

                /* only device@3.x has a getCameraDeviceInterface_V3_x */
                for (gint i = 0; names != NULL && names[i] != NULL; i++) {
                    if (g_str_has_prefix(names[i], "device@3."))
                        g_ptr_array_add(cameras, g_strdup(names[i]));
                }

                g_strfreev(names);
            } else {
                gint32 count = 0;

                gbinder_reader_read_int32(&reader, &count);
                for (gint32 i = 0; i < count; i++) {
                    gchar *name = gbinder_reader_read_string16(&reader);

                    if (name == NULL)
                        break;

                    g_ptr_array_add(cameras, name);
                }
            }
        }
    }

    gbinder_remote_reply_unref(reply);
    g_ptr_array_add(cameras, NULL);

    return (gchar **)g_ptr_array_free(cameras, FALSE);
}

static void
camera_hal_torch_drop(CameraHalTorch *torch)
{
    if (torch->device != NULL) {
        gbinder_client_unref(torch->device);
        torch->device = NULL;
    }

    if (torch->provider != NULL) {
        if (torch->death_id != 0)
            gbinder_remote_object_remove_handler(torch->provider, torch->death_id);

        gbinder_remote_object_unref(torch->provider);
        torch->provider = NULL;
    }

    if (torch->sm != NULL) {
        gbinder_servicemanager_unref(torch->sm);
        torch->sm = NULL;
    }

    torch->death_id = 0;
    torch->on = FALSE;
}

static void
camera_hal_provider_died(GBinderRemoteObject *provider, void *user_data)
{
    CameraHalTorch *torch = (CameraHalTorch *)user_data;

    g_debug("Camera provider died");

    if (torch->provider == provider)
        camera_hal_torch_drop(torch);
}

/*
 * Set the torch of the first camera of this provider that takes it. The
 * provider and the camera are kept for the next call. cameras and refused
 * count the cameras asked and those that answered that they have no flash.
 */
static gboolean
camera_hal_try_provider(CameraHalTorch *torch, gboolean hidl, GBinderServiceManager *sm,
                        const gchar *name, gboolean on, guint *cameras, guint *refused)
{
    GBinderRemoteObject *provider;
    GBinderClient *client;
    gchar **names;
    gboolean found = FALSE;
    gint status = 0;

    /* the service manager keeps the reference to this one */
    provider = gbinder_servicemanager_get_service_sync(sm, name, &status);
    if (provider == NULL) {
        g_debug("No camera provider %s: %d", name, status);
        return FALSE;
    }

    client = gbinder_client_new(provider, hidl ? CAMERA_HIDL_PROVIDER : CAMERA_AIDL_PROVIDER);
    if (client == NULL)
        return FALSE;

    names = camera_hal_get_cameras(hidl, client);
    for (gint i = 0; names[i] != NULL && !found; i++) {
        GBinderClient *device = camera_hal_get_device(hidl, client, names[i]);
        gint result;

        if (device == NULL) {
            g_debug("No device interface for camera %s", names[i]);
            continue;
        }

        (*cameras)++;
        result = camera_hal_set_torch_mode(hidl, device, on);
        if (result == 0) {
            g_debug("Using the flash of camera %s on %s", names[i], name);
            torch->hidl = hidl;
            torch->sm = gbinder_servicemanager_ref(sm);
            torch->provider = gbinder_remote_object_ref(provider);
            torch->death_id = gbinder_remote_object_add_death_handler(provider,
                                                                      camera_hal_provider_died, torch);
            torch->device = device;
            found = TRUE;
        } else {
            g_debug("Camera %s refused setTorchMode: %d", names[i], result);
            if (result == CAMERA_STATUS_METHOD_NOT_SUPPORTED)
                (*refused)++;

            gbinder_client_unref(device);
        }
    }

    g_strfreev(names);
    gbinder_client_unref(client);

    return found;
}

static gboolean
camera_hal_find_torch(CameraHalTorch *torch, gboolean hidl, gboolean on,
                      guint *cameras, guint *refused)
{
    const gchar *binder_device = hidl ? GBINDER_DEFAULT_HWBINDER : GBINDER_DEFAULT_BINDER;
    GBinderServiceManager *sm = gbinder_servicemanager_new(binder_device);
    const gchar *prefix;
    gchar **services;
    gboolean found = FALSE;

    if (sm == NULL) {
        g_debug("No service manager on %s", binder_device);
        return FALSE;
    }

    /* internal/0 on most devices, legacy/0 on older ones */
    prefix = hidl ? CAMERA_HIDL_PROVIDER "/" : CAMERA_AIDL_PROVIDER "/";
    services = gbinder_servicemanager_list_sync(sm);
    for (gint i = 0; services != NULL && services[i] != NULL && !found; i++) {
        if (g_str_has_prefix(services[i], prefix))
            found = camera_hal_try_provider(torch, hidl, sm, services[i], on, cameras, refused);
    }

    g_strfreev(services);
    gbinder_servicemanager_unref(sm);

    return found;
}

CameraHalTorch *
camera_hal_torch_new(void)
{
    return g_new0(CameraHalTorch, 1);
}

/*
 * Returns TRUE if the camera HAL took the call. FALSE means that the torch
 * is not lit through the camera HAL and that another backend has to do it.
 */
gboolean
camera_hal_torch_set(CameraHalTorch *torch, gboolean on)
{
    guint cameras = 0;
    guint refused = 0;

    if (torch->no_flash)
        return FALSE;

    /* nothing of ours to turn off */
    if (!on && !torch->on)
        return FALSE;

    if (torch->device != NULL) {
        gint result = camera_hal_set_torch_mode(torch->hidl, torch->device, on);

        if (result == 0) {
            torch->on = on;
            return TRUE;
        }

        /* the provider may have been restarted, look for it again */
        g_debug("setTorchMode failed: %d", result);
    }

    /* AIDL on /dev/binder, then HIDL on /dev/hwbinder */
    camera_hal_torch_drop(torch);
    if (camera_hal_find_torch(torch, FALSE, on, &cameras, &refused) ||
        camera_hal_find_torch(torch, TRUE, on, &cameras, &refused)) {
        torch->on = on;
        return TRUE;
    }

    /* don't ask again once every camera said that it has no flash */
    if (cameras > 0 && refused == cameras) {
        g_debug("No camera with a flash on the camera HAL");
        torch->no_flash = TRUE;
    }

    return FALSE;
}

void
camera_hal_torch_free(CameraHalTorch *torch)
{
    if (torch == NULL)
        return;

    if (torch->on && torch->device != NULL)
        camera_hal_set_torch_mode(torch->hidl, torch->device, FALSE);

    camera_hal_torch_drop(torch);
    g_free(torch);
}
