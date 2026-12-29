# Step 1: send one PING packet over UART and read the bytes back.
import serial

PORT = "loop://"  # pretend port, no hardware. Later: a real one, such as "COM3"

ping = bytes.fromhex("02 01 00 00 01 10 07 98 4D 03")

link = serial.serial_for_url(
    PORT,
    baudrate=115200,
    bytesize=serial.EIGHTBITS,
    parity=serial.PARITY_EVEN,
    stopbits=serial.STOPBITS_ONE,
    timeout=1,
)

link.write(ping)
reply = link.read(len(ping))
link.close()

print("Sent:    ", ping.hex(" ").upper())
print("Received:", reply.hex(" ").upper())
print("Same bytes?", reply == ping)
