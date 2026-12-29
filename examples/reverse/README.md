# USB reverse-engineering tools

Python 3, no dependency. They read pcap and pcapng files from Linux usbmon and from USBPcap (Windows).
Explained in [Chapter 14](../../docs/usb-stack-linux.md) of the book; checked by `../th1/lab/analyse.sh`.

| Tool | Use |
|---|---|
| `usbcap.py CAPTURE [--dev B.D] [--ep HEX]` | one line per transfer; library of the other tools |
| `usbdesc.py FILE` | decode raw descriptors (`/sys/bus/usb/devices/*/descriptors`), report anomalies |
| `usbclass.py` | classify the devices of this machine: structure, meaning of each interface, unusual combinations |
| `requests.py CAPTURE [--diff OTHER]` | inventory of control requests, or what is new between two captures |
| `fields.py CAPTURE --ep HEX` | constants, counters, 16-bit values and checksum of fixed-size reports |
| `hidrd.py FILE` | decode a HID report descriptor |
| `replay.py CAPTURE --dev B.D --id VID:PID` | generate a libusb program that replays the host's requests |
| `th1.lua` | Wireshark/tshark dissector for the TH-1 |

Replay captures on your own devices only, after reading the generated program.
