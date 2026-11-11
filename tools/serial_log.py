#!/usr/bin/env python3
"""Logs a Core2's serial output to a file with wall-clock timestamps, forever.
Opens the port without toggling DTR/RTS so the device is not reset, and
reopens it if the cable is unplugged.
Lines appended to <log>.cmd are sent to the device (firmware test hook:
"a", "b", "c", "down X Y", "up X Y"); the file is consumed as it is read.
Usage: serial_log.py /dev/cu.usbserial-XXXX logs/hijo.log"""
import os, sys, time, datetime, serial

port, path = sys.argv[1], sys.argv[2]
with open(path, "a", buffering=1) as out:
    while True:
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = port, 115200, 0.2
            s.dtr = False
            s.rts = False
            s.open()
            out.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} --- port open\n")
            buf = b""
            cmd = path + ".cmd"
            while True:
                if os.path.exists(cmd):
                    tmp = cmd + ".sending"
                    os.replace(cmd, tmp)
                    with open(tmp, "rb") as f:
                        s.write(f.read())
                    os.remove(tmp)
                buf += s.read(512)
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    out.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} {line.decode(errors='replace').rstrip()}\n")
        except (serial.SerialException, OSError) as e:
            out.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} --- port error: {e}\n")
            time.sleep(5)
