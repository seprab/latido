#!/usr/bin/env python3
"""Logs a Core2's serial output to a file with wall-clock timestamps, forever.
Opens the port without toggling DTR/RTS so the device is not reset, and
reopens it if the cable is unplugged.
Usage: serial_log.py /dev/cu.usbserial-XXXX logs/hijo.log"""
import sys, time, datetime, serial

port, path = sys.argv[1], sys.argv[2]
with open(path, "a", buffering=1) as out:
    while True:
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = port, 115200, 1
            s.dtr = False
            s.rts = False
            s.open()
            out.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} --- port open\n")
            buf = b""
            while True:
                buf += s.read(512)
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    out.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} {line.decode(errors='replace').rstrip()}\n")
        except (serial.SerialException, OSError) as e:
            out.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} --- port error: {e}\n")
            time.sleep(5)
