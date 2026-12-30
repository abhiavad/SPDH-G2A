"""Message ID: give every new command its own number.

The next free number is kept in next_id.txt, so it is not lost when the program closes.
"""
import os
import sys

import icd
from logbook import SCRIPT_FOLDER, show

ID_FILE = os.path.join(SCRIPT_FOLDER, "next_id.txt")


def read_next_id():
    """Return the number in next_id.txt. Stop the program if we cannot trust it."""
    # Never start at 0 without asking: the STM32 may still remember the old IDs.
    if not os.path.exists(ID_FILE):
        print("next_id.txt does not exist, so I don't know which ID is next.")
        print("Only start at 0 if the STM32 has no commands saved from before.")
        answer = input("Start a new session at ID 0? (y/n) ")
        if answer not in ["y", "Y"]:
            sys.exit("No new session. Nothing was sent.")
        return 0

    with open(ID_FILE) as file:
        text = file.read().strip()  # strip removes spaces and line ends

    # 255 is allowed in the file: it means that the last ID, 254, has been used.
    if not text.isdecimal() or int(text) > icd.LAST_MSG_ID + 1:
        print(f"next_id.txt contains '{text}', but it should be a number from 0 to 255.")
        print("Find the last SENT line in gs_log.csv and put its ID plus 1 in next_id.txt.")
        sys.exit("Nothing was sent.")
    return int(text)


def take_next_id():
    """Return the ID for a new command, and save the number after it."""
    msg_id = read_next_id()
    if msg_id > icd.LAST_MSG_ID:
        print(f"All message IDs up to {icd.LAST_MSG_ID} have been used.")
        print("Clear the history of both boards, then delete next_id.txt to start again.")
        sys.exit("Nothing was sent.")

    # Save first, send later. A crash can then waste an ID, but never use one twice.
    with open(ID_FILE, "w") as file:
        file.write(str(msg_id + 1))
    show(f"Message ID:       {msg_id} (hex {msg_id:02X}). Saved for next time: {msg_id + 1}")
    return msg_id
