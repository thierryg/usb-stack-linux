# USB forensic tools

Explained in [Chapter 28](../../docs/usb-stack-linux.md) of the book. Use them only on systems and media you are
authorised to examine.

| Tool | Use | Changes the system? |
|---|---|---|
| `usb_evidence.sh DIR` | record the USB state of a live system, with hashes | no: reads sysfs, procfs and logs, sends no transfer |
| `usb_history.py LOG` | list past connections from kernel logs (text, `journalctl`) | no |
| `usb_acquire.sh /dev/sdX DIR` | verified image of a USB disk | sets the kernel's read-only flag, drops the page cache |
| `hid_keys.py CAPTURE` | decode keystrokes from a capture, detect injection by its rhythm | no |
| `msc_carve.py CAPTURE -o IMG` | rebuild a USB disk from captured READ and WRITE commands | no |
| `99-usb-readonly.rules` | udev rule for an acquisition workstation | yes: every USB disk becomes read-only |

`hid_keys.py` and `msc_carve.py` use `../reverse/usbcap.py`.
