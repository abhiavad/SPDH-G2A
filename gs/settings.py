"""Settings: the values you change yourself."""

#PORT = "loop://"  # pretend port, no hardware. Later: a real one, such as "COM3"
PORT = "socket://127.0.0.1:5000" #this is so it works with the fake STM32
MSG_ID = 0         # message ID, set by hand for now
SHOW_STEPS = True  # set to False to hide the explanation prints
