"""Send one volatile provisioning packet after an explicit console tap."""
import argparse
from getpass import GetPassWarning, getpass
import json
import re
import sys
import time
import warnings

import serial

BANNER = b"AMUSLATE_SETUP_READY "
USB_TIMEOUT_SECONDS = 90


def validate_network(ssid, password):
    def printable(value, minimum, maximum):
        return minimum <= len(value.encode("utf-8")) <= maximum and all(
            ord(character) >= 32 and ord(character) != 127 for character in value
        )

    if not printable(ssid, 1, 32):
        raise ValueError("Use a Wi-Fi network name of 1 to 32 UTF-8 bytes.")
    if password and not printable(password, 8, 63):
        raise ValueError("Use an empty password for an open network or a passphrase of 8 to 63 UTF-8 bytes.")


def wait_for_mode(port):
    deadline = time.monotonic() + USB_TIMEOUT_SECONDS
    while time.monotonic() < deadline:
        line = port.read_until(expected=b"\n", size=128).strip()
        if line == BANNER + b"KEY":
            return True
        if line == BANNER + b"NETWORK":
            return False
    raise TimeoutError("The console did not open its USB setup prompt.")


def make_packet(ssid, password, setup_key=None):
    validate_network(ssid, password)
    packet = {"ssid": ssid, "password": password}
    if setup_key is not None:
        if re.fullmatch(r"[0-9a-f]{64}", setup_key) is None:
            raise ValueError("Use the 64-character setup key issued to this console.")
        packet["setup_key"] = setup_key
    data = json.dumps(packet, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    if len(data) > 480:
        raise ValueError("The local setup packet exceeds its size limit.")
    return data + b"\n"


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("port", help="The console USB serial port")
    options = args.parse_args()

    try:
        # Prompt before opening the serial input window so the console can time
        # out a half-finished setup without retaining the raw data.
        print("Enter an optional setup key now. Leave it blank to resume or verify a saved link.")
        ssid = input("Wi-Fi network name: ")
        with warnings.catch_warnings():
            warnings.simplefilter("error", GetPassWarning)
            password = getpass("Wi-Fi passphrase (blank for an open network): ")
            setup_key = getpass("Setup key (blank for saved setup): ").strip().lower()
        packet = make_packet(ssid, password, setup_key or None)

        with serial.Serial(port=None, baudrate=115200, timeout=0.4, write_timeout=2) as port:
            port.port = options.port
            port.dtr = False
            port.rts = False
            port.open()
            port.reset_input_buffer()
            print("On the console, open Console setup and tap the action that opens USB input.")
            needs_key = wait_for_mode(port)
            if needs_key != bool(setup_key):
                raise ValueError("The console requested a different setup mode. Reopen USB setup and try again.")
            if port.write(packet) != len(packet):
                raise IOError("Only part of the local setup packet was sent.")
            port.flush()
        print("Setup sent. Continue on the console screen.")
    except GetPassWarning:
        print("Use an interactive terminal that can hide credential input.", file=sys.stderr)
        return 1
    except (ValueError, TimeoutError, OSError, serial.SerialException) as error:
        print(str(error), file=sys.stderr)
        return 1
    except (EOFError, KeyboardInterrupt):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
