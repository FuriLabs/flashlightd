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
    gst_torch_free(server->gst);

    /* a torch that is on through sysfs stays on when the daemon is gone */
    if (server->brightness > 0)
        sysfs_set_flashlight(server->sysfs, FALSE, 0);

    sysfs_torch_free(server->sysfs);

    /* turns the torch off if it is on */
    camera_hal_torch_free(server->camera_hal);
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
    /* off goes to every backend */
    if (server->brightness == 0) {
        sysfs_set_flashlight(server->sysfs, FALSE, 0);
        camera_hal_set_torch(server->camera_hal, FALSE);
        gst_set_flashlight(server->gst, FALSE);
        return;
    }

    /* the backend that is closest to the hardware first */
    if (sysfs_set_flashlight(server->sysfs, TRUE, server->brightness))
        return;

    /*
     * not while the torch is on through GStreamer, which has the camera open.
     * the camera HAL is asked again every time, also after GStreamer was used
     */
    if (!gst_torch_is_active(server->gst) && camera_hal_set_torch(server->camera_hal, TRUE))
        return;

    gst_set_flashlight(server->gst, TRUE);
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
        return g_variant_new_uint32(sysfs_torch_get_max_brightness(server->sysfs));
    else if (g_strcmp0(property_name, "Scalable") == 0)
        return g_variant_new_boolean(sysfs_torch_is_scalable(server->sysfs));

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
    server->sysfs = sysfs_torch_init();
    server->gst = gst_torch_init();
    server->camera_hal = camera_hal_torch_new();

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
main(void)
{
    guint owner_id;
    GMainLoop *loop;

    g_debug("Starting flashlightd");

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
