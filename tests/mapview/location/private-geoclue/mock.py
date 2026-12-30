#!/usr/bin/python3
import os
import sys
import time
import dbus
import dbus.service
import dbus.mainloop.glib
from gi.repository import GLib

dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
name = dbus.service.BusName("org.freedesktop.GeoClue2", bus, do_not_queue=True)
MANAGER = "org.freedesktop.GeoClue2.Manager"
CLIENT = "org.freedesktop.GeoClue2.Client"
LOCATION = "org.freedesktop.GeoClue2.Location"
PROPS = "org.freedesktop.DBus.Properties"
CONTROL = "org.osmlin.TestControl"
client_path = "/org/freedesktop/GeoClue2/Client/1"
desktop = "/org/freedesktop/portal/desktop"
def own_portal():
    return dbus.service.BusName("org.freedesktop.portal.Desktop", dbus.SessionBus(private=True),
                                do_not_queue=True)

portal_name = own_portal()
PORTAL = "org.freedesktop.portal.Location"
REQUEST = "org.freedesktop.portal.Request"
SESSION = "org.freedesktop.portal.Session"

class Properties(dbus.service.Object):
    @dbus.service.method(PROPS, in_signature="s", out_signature="a{sv}")
    def GetAll(self, interface):
        return self.props.get(interface, {})

    @dbus.service.method(PROPS, in_signature="ss", out_signature="v")
    def Get(self, interface, prop):
        if interface == CLIENT and prop == "Location":
            self.initial_location_read = True
        return self.props[interface][prop]

    @dbus.service.method(PROPS, in_signature="ssv", out_signature="")
    def Set(self, interface, prop, value):
        self.props[interface][prop] = value
        self.PropertiesChanged(interface, {prop: value}, [])

    @dbus.service.signal(PROPS, signature="sa{sv}as")
    def PropertiesChanged(self, interface, changed, invalidated):
        pass

class Manager(Properties):
    def __init__(self):
        super().__init__(name, "/org/freedesktop/GeoClue2/Manager")
        self.props = {MANAGER: {"AvailableAccuracyLevel": dbus.UInt32(8), "InUse": dbus.Boolean(False)}}

    @dbus.service.method(MANAGER, in_signature="", out_signature="o")
    def GetClient(self):
        return dbus.ObjectPath(client_path)

    @dbus.service.method(MANAGER, out_signature="o")
    def CreateClient(self):
        client.props[CLIENT]["RequestedAccuracyLevel"] = dbus.UInt32(0)
        return dbus.ObjectPath(client_path)

    @dbus.service.method(MANAGER, in_signature="o")
    def DeleteClient(self, path):
        assert path == client_path
        client.deleted += 1

class Location(Properties):
    def __init__(self, path, sec, usec, lat, lon, accuracy):
        super().__init__(name, path)
        self.props = {LOCATION: {
            "Latitude": dbus.Double(lat), "Longitude": dbus.Double(lon),
            "Accuracy": dbus.Double(accuracy), "Altitude": dbus.Double(-1.7976931348623157e308),
            "Speed": dbus.Double(-1), "Heading": dbus.Double(-1),
            "Timestamp": dbus.Struct((dbus.UInt64(sec), dbus.UInt64(usec)), signature="tt"),
            "Description": dbus.String("synthetic")}}

class Client(Properties):
    def __init__(self):
        super().__init__(name, client_path)
        self.props = {CLIENT: {"Location": dbus.ObjectPath("/"), "DesktopId": dbus.String(""),
                               "TimeThreshold": dbus.UInt32(0), "DistanceThreshold": dbus.UInt32(0),
                               "RequestedAccuracyLevel": dbus.UInt32(0), "Active": dbus.Boolean(False)}}
        self.fake_locations = []
        self.initial_location_read = False
        self.deny = False
        self.deleted = 0

    @dbus.service.method(CLIENT, in_signature="", out_signature="")
    def Start(self):
        if self.deny:
            self.deny = False
            raise dbus.exceptions.DBusException("denied", name="org.freedesktop.DBus.Error.AccessDenied")
        self.props[CLIENT]["Active"] = dbus.Boolean(True)

    @dbus.service.method(CONTROL, in_signature="s", out_signature="u")
    def Control(self, action):
        global portal_name, portal
        if action == "coarse":
            manager.props[MANAGER]["AvailableAccuracyLevel"] = dbus.UInt32(4)
            self.deny = True
        if action == "revoke":
            self.Set(CLIENT, "Active", dbus.Boolean(False))
        if action == "portal":
            return portal.closed
        if action == "hold":
            portal.hold = True
        if action == "pending":
            return portal.pending
        if action == "cancelled":
            return portal.cancelled
        if action == "close":
            portal.session.Closed({})
        if action == "release":
            portal_name.get_bus().set_exit_on_disconnect(False)
            portal_name.get_bus().close()
        if action == "acquire":
            sequence = portal.sequence
            portal_name = own_portal()
            portal = Portal()
            portal.sequence = sequence
            portal.deny = False
        if action == "old":
            portal.delayed.Response(0, {})
            portal.LocationUpdated(portal.old_path, dict(portal.values, Latitude=6.0))
            portal.old_session.Closed({})
        if action == "update":
            portal.LocationUpdated(portal.path, dict(portal.values, Latitude=7.0))
        if action == "reset":
            portal.deny = False
            portal.closed = portal.cancelled = portal.pending = 0
        return self.deleted

    @dbus.service.method(CLIENT, in_signature="", out_signature="")
    def Stop(self):
        self.props[CLIENT]["Active"] = dbus.Boolean(False)

    @dbus.service.signal(CLIENT, signature="oo")
    def LocationUpdated(self, old, new):
        pass

    @dbus.service.method(CONTROL, in_signature="s", out_signature="bsub")
    def Status(self, token):
        if token != os.environ["OSMLIN_MOCK_TOKEN"]:
            raise dbus.exceptions.DBusException("invalid token")
        p = self.props[CLIENT]
        return p["Active"], p["DesktopId"], p["RequestedAccuracyLevel"], self.initial_location_read

    @dbus.service.method(CONTROL, in_signature="sttddd", out_signature="")
    def Emit(self, token, sec, usec, lat, lon, accuracy):
        if token != os.environ["OSMLIN_MOCK_TOKEN"]:
            raise dbus.exceptions.DBusException("invalid token")
        old = self.props[CLIENT]["Location"]
        path = dbus.ObjectPath("/org/freedesktop/GeoClue2/Location/" + str(len(self.fake_locations) + 1))
        self.fake_locations.append(Location(path, sec, usec, lat, lon, accuracy))
        self.props[CLIENT]["Location"] = path
        self.PropertiesChanged(CLIENT, {"Location": path}, [])
        self.LocationUpdated(old, path)

class Request(dbus.service.Object):
    @dbus.service.signal(REQUEST, signature="ua{sv}")
    def Response(self, result, values):
        pass

    @dbus.service.method(REQUEST)
    def Close(self):
        portal.cancelled += 1


class Session(dbus.service.Object):
    @dbus.service.signal(SESSION, signature="a{sv}")
    def Closed(self, details):
        pass

    @dbus.service.method(SESSION)
    def Close(self):
        portal.closed += 1


class Portal(dbus.service.Object):
    def __init__(self):
        super().__init__(portal_name, desktop)
        self.closed = 0
        self.deny = True
        self.hold = False
        self.cancelled = self.pending = self.sequence = 0

    @dbus.service.method(PORTAL, in_signature="a{sv}", out_signature="o", sender_keyword="sender")
    def CreateSession(self, options, sender=None):
        assert options["accuracy"] == 5
        self.sender = sender[1:].replace(".", "_")
        self.path = desktop + "/session/" + self.sender + "/" + options["session_handle_token"]
        self.session = Session(portal_name, self.path)
        return self.path

    @dbus.service.signal(PORTAL, signature="oa{sv}")
    def LocationUpdated(self, path, values):
        pass

    @dbus.service.method(PORTAL, in_signature="osa{sv}", out_signature="o")
    def Start(self, path, parent, options):
        assert path == self.path
        handle = desktop + "/request/" + self.sender + "/" + options["handle_token"]
        self.request = Request(portal_name, handle)
        self.sequence += 1
        values = {"Latitude": 3.0, "Longitude": 4.0, "Accuracy": 3500.0,
                  "Speed": 0.0, "Heading": 0.0, "Altitude": -5.0,
                  "Timestamp": dbus.Struct((dbus.UInt64(time.time_ns() // 10**9),
                                            dbus.UInt64(123456 + self.sequence * 1000)), signature="tt")}
        self.values = values
        self.LocationUpdated(path, values)
        if self.hold:
            self.hold = False
            self.pending += 1
            self.delayed, self.old_path, self.old_session = self.request, path, self.session
            return handle
        self.request.Response(int(self.deny), {})
        self.deny = False
        self.LocationUpdated("/another/session", dict(values, Latitude=5.0))
        self.LocationUpdated(path, dict(values, Accuracy=-1.0))
        self.LocationUpdated(path, {key: value for key, value in values.items() if key != "Accuracy"})
        self.LocationUpdated(path, dict(values, Timestamp="broken"))
        return handle


portal = Portal()
manager = Manager()
client = Client()
loop = GLib.MainLoop()
bus.add_signal_receiver(lambda: loop.quit(), signal_name="Disconnected",
                        dbus_interface="org.freedesktop.DBus.Local",
                        path="/org/freedesktop/DBus/Local")
print("mock-ready", flush=True)
loop.run()
