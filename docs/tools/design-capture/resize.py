"""Resize an X11 client on the enclosing private capture display."""

import ctypes
import sys

x11 = ctypes.CDLL("libX11.so.6")
x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
x11.XOpenDisplay.restype = ctypes.c_void_p
x11.XResizeWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_uint, ctypes.c_uint]
x11.XCloseDisplay.argtypes = [ctypes.c_void_p]

window, width, height = sys.argv[1:]
display = x11.XOpenDisplay(None)
if not display:
    raise SystemExit("Cannot open the private X11 display")
try:
    x11.XResizeWindow(display, int(window, 16), int(width), int(height))
finally:
    x11.XCloseDisplay(display)
