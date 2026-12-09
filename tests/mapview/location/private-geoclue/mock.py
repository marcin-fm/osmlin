#!/usr/bin/python3
import os
import sys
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

    @dbus.service.method(CLIENT, in_signature="", out_signature="")
    def Start(self):
        self.props[CLIENT]["Active"] = dbus.Boolean(True)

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

manager = Manager()
client = Client()
loop = GLib.MainLoop()
bus.add_signal_receiver(lambda: loop.quit(), signal_name="Disconnected",
                        dbus_interface="org.freedesktop.DBus.Local",
                        path="/org/freedesktop/DBus/Local")
print("mock-ready", flush=True)
loop.run()
