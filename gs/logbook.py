"""Logbook: screen prints and the log file."""
import os
from datetime import datetime

import settings

# Keep the log file in the same folder as the scripts.
SCRIPT_FOLDER = os.path.dirname(os.path.abspath(__file__))
LOG_FILE = os.path.join(SCRIPT_FOLDER, "gs_log.csv")


def hex_text(data):
    """Turn bytes into readable hex, such as '02 01 00'."""
    return data.hex(" ").upper()


def show(text):
    """Print an explanation line, but only if SHOW_STEPS is True."""
    if settings.SHOW_STEPS:
        print(text)


def log(direction, msg_id, packet, payload, meaning):
    """Add one line to the log file."""
    time = datetime.now().isoformat(sep=" ", timespec="milliseconds")
    is_new_file = not os.path.exists(LOG_FILE)

    with open(LOG_FILE, "a") as file:
        if is_new_file:
            file.write("time;direction;message ID;packet bytes;decoded payload;meaning\n")
        fields = [time, direction, str(msg_id), hex_text(packet), hex_text(payload), meaning]
        file.write(";".join(fields) + "\n")

    show(f"Saved in {LOG_FILE}: {direction} at {time}")


def reject(raw, reason):
    """Print and log why a packet is rejected. Always returns None."""
    print("Rejected:", reason)
    log("ERROR", settings.MSG_ID, raw, b"", reason)
    return None
