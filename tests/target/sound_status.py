"""Read the emulated sound device status from the local monitor socket."""

import json
import socket
import sys


def command(stream, name, **arguments):
    message = {"execute": name, "arguments": arguments}
    stream.write(json.dumps(message).encode() + b"\n")
    while line := stream.readline():
        response = json.loads(line)
        if "return" in response:
            return response["return"]
        if "error" in response:
            raise ValueError(response["error"]["desc"])
    raise ValueError("monitor closed the connection")


with socket.socket(socket.AF_UNIX) as monitor:
    monitor.settimeout(5)
    monitor.connect(sys.argv[1])
    with monitor.makefile("rwb", buffering=0) as stream:
        if "QMP" not in json.loads(stream.readline()):
            raise ValueError("monitor greeting missing")
        command(stream, "qmp_capabilities")
        devices = command(stream, "x-query-virtio")
        paths = [device["path"] for device in devices if device["name"] == "virtio-sound"]
        if len(paths) != 1:
            raise ValueError("expected one sound device")
        status = command(stream, "x-query-virtio-status", path=paths[0])
        flags = status["status"]["statuses"]
        if not flags:
            print("reset")
        elif any(flag.startswith("VIRTIO_CONFIG_S_DRIVER_OK:") for flag in flags):
            print("ready")
        else:
            print("other")
