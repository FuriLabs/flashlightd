/**
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2025 Bardia Moshiri <bardia@furilabs.com>
 */

#include <glib-unix.h>

#include "flashlightd.h"

#define FLASHLIGHTD_BUS_NAME "io.furios.Flashlightd"
#define FLASHLIGHTD_OBJECT_PATH "/io/furios/Flashlightd"
#define FLASHLIGHTD_INTERFACE "io.furios.Flashlightd"
#define PROPERTIES_INTERFACE "org.freedesktop.DBus.Properties"

static const gchar *introspection_xml =
  "<node>"
  "  <interface name='io.furios.Flashlightd'>"
  "    <method name='SetBrightness'>"
  "      <arg type='u' name='brightness' direction='in'/>"
  "    </method>"
  "    <property name='Brightness' type='u' access='read'/>"
  "    <property name='MaxBrightness' type='u' access='read'/>"
  "    <property name='Scalable' type='b' access='read'/>"
  "  </interface>"
  "</node>";

static FlashlightServer *server = NULL;

static void
cleanup_server(FlashlightServer *server)
{
    if (server->pipeline != NULL) {
        gst_element_set_state(server->pipeline, GST_STATE_NULL);
        gst_object_unref(server->pipeline);
    }

    /* turns the torch off if it is on */
    camera_hal_torch_free(server->camera_hal);

    GSList *current = server->sysfs_path;
    while (current != NULL) {
        g_free(current->data);
        current = current->next;
    }

    g_slist_free(server->sysfs_path);
    g_free(server->scalable_path);
    g_free(server);
}

static void
emit_property_changed(FlashlightServer *server, const gchar *property_name, GVariant *value)
{
    GVariantBuilder *builder;
    GVariantBuilder *invalidated_builder;

    builder = g_variant_builder_new(G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(builder, "{sv}", property_name, value);

    invalidated_builder = g_variant_builder_new(G_VARIANT_TYPE("as"));

    g_dbus_connection_emit_signal(server->connection,
                                  NULL,
                                  FLASHLIGHTD_OBJECT_PATH,
                                  PROPERTIES_INTERFACE,
                                  "PropertiesChanged",
                                  g_variant_new("(sa{sv}as)",
                                                FLASHLIGHTD_INTERFACE,
                                                builder,
                                                invalidated_builder),
                                  NULL);

    g_variant_builder_unref(builder);
    g_variant_builder_unref(invalidated_builder);
}

static void
set_flashlight(FlashlightServer *server)
{
    /*
     * the camera HAL first, unless the torch is on through GStreamer. it is
     * asked again every time, also after a fallback to sysfs: the camera
     * provider may not have been up yet. the other backend is turned off
     * as well, it has the torch if the camera HAL was not there before
     */
    if (!server->force_sysfs) {
        if (server->brightness == 0)
            camera_hal_torch_set(server->camera_hal, FALSE);
        else if (server->pipeline == NULL && camera_hal_torch_set(server->camera_hal, TRUE))
            return;
    }

    if (server->use_sysfs)
        set_flashlight_sysfs(server);
    else
        set_flashlight_gstreamer(server);
}

static void
handle_method_call(GDBusConnection *connection,
                   const gchar *sender,
                   const gchar *object_path,
                   const gchar *interface_name,
                   const gchar *method_name,
                   GVariant *parameters,
                   GDBusMethodInvocation *invocation,
                   gpointer user_data)
{
    FlashlightServer *server = (FlashlightServer *)user_data;

    if (g_strcmp0(method_name, "SetBrightness") == 0) {
        guint brightness;
        g_variant_get(parameters, "(u)", &brightness);

        server->brightness = brightness;
        set_flashlight(server);

        emit_property_changed(server, "Brightness", g_variant_new_uint32(server->brightness));
        g_dbus_method_invocation_return_value(invocation, NULL);
    } else {
        g_dbus_method_invocation_return_error(invocation,
                                              G_DBUS_ERROR,
                                              G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method: %s", method_name);
    }
}

static GVariant *
handle_get_property(GDBusConnection *connection,
                    const gchar *sender,
                    const gchar *object_path,
                    const gchar *interface_name,
                    const gchar *property_name,
                    GError **error,
                    gpointer user_data)
{
    FlashlightServer *server = (FlashlightServer *)user_data;

    if (g_strcmp0(property_name, "Brightness") == 0)
        return g_variant_new_uint32(server->brightness);
    else if (g_strcmp0(property_name, "MaxBrightness") == 0)
        return g_variant_new_uint32(server->max_brightness);
    else if (g_strcmp0(property_name, "Scalable") == 0)
        return g_variant_new_boolean(server->scalable);

    g_set_error(error,
                G_DBUS_ERROR,
                G_DBUS_ERROR_UNKNOWN_PROPERTY,
                "Unknown property: %s", property_name);
    return NULL;
}

static gboolean
handle_set_property(GDBusConnection *connection,
                    const gchar *sender,
                    const gchar *object_path,
                    const gchar *interface_name,
                    const gchar *property_name,
                    GVariant *value,
                    GError **error,
                    gpointer user_data)
{
    g_set_error(error,
                G_DBUS_ERROR,
                G_DBUS_ERROR_PROPERTY_READ_ONLY,
                "Property %s is read-only", property_name);
    return FALSE;
}

static const GDBusInterfaceVTable interface_vtable = {
    handle_method_call,
    handle_get_property,
    handle_set_property
};

static void
initialize_server(GDBusConnection *connection)
{
    GError *error = NULL;
    server = g_new0(FlashlightServer, 1);
    server->connection = connection;
    server->brightness = 0;
    server->force_sysfs = g_file_test("/usr/lib/furios/device/flashlightd-sysfs", G_FILE_TEST_EXISTS);
    server->use_sysfs = server->force_sysfs;
    server->camera_hal = camera_hal_torch_new();

    initialize_sysfs_paths(server);
    initialize_max_brightness(server);

    GDBusNodeInfo *introspection_data = g_dbus_node_info_new_for_xml(introspection_xml, &error);
    if (error != NULL) {
        g_critical("Error parsing introspection XML: %s", error->message);
        g_error_free(error);
        return;
    }

    server->registration_id = g_dbus_connection_register_object(connection,
                                                                FLASHLIGHTD_OBJECT_PATH,
                                                                introspection_data->interfaces[0],
                                                                &interface_vtable,
                                                                server,
                                                                NULL,
                                                                &error);

    g_dbus_node_info_unref(introspection_data);

    if (error != NULL) {
        g_critical("Error registering object: %s", error->message);
        g_error_free(error);
        return;
    }

    g_debug("Flashlightd service registered on D-Bus");
}

static void
on_bus_acquired(GDBusConnection *connection,
                const gchar *name,
                gpointer user_data)
{
    initialize_server(connection);
}

static void
on_name_lost(GDBusConnection *connection,
             const gchar *name,
             gpointer user_data)
{
    g_debug("Flashlightd D-Bus name lost");
    if (server != NULL) {
        cleanup_server(server);
        server = NULL;
    }
}

static gboolean
on_signal(gpointer user_data)
{
    g_debug("Stopping flashlightd");
    g_main_loop_quit((GMainLoop *)user_data);

    return G_SOURCE_CONTINUE;
}

int
main(int argc, char *argv[])
{
    guint owner_id;
    GMainLoop *loop;

    g_debug("Starting flashlightd");

    gboolean force_sysfs = g_file_test("/usr/lib/furios/device/flashlightd-sysfs", G_FILE_TEST_EXISTS);
    if (force_sysfs)
        g_debug("Sysfs mode is forced by configuration file");

    if (!force_sysfs) {
        g_debug("Initializing GStreamer");
        gst_init(&argc, &argv);
    }

    g_debug("Registering on D-Bus as %s", FLASHLIGHTD_BUS_NAME);

    owner_id = g_bus_own_name(G_BUS_TYPE_SESSION,
                              FLASHLIGHTD_BUS_NAME,
                              G_BUS_NAME_OWNER_FLAGS_ALLOW_REPLACEMENT | G_BUS_NAME_OWNER_FLAGS_REPLACE,
                              on_bus_acquired,
                              NULL,
                              on_name_lost,
                              NULL,
                              NULL);

    loop = g_main_loop_new(NULL, FALSE);

    /* leave through cleanup_server, a torch on the camera HAL stays on otherwise */
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);

    g_main_loop_run(loop);

    g_bus_unown_name(owner_id);
    g_main_loop_unref(loop);

    if (server != NULL)
        cleanup_server(server);

    return 0;
}
