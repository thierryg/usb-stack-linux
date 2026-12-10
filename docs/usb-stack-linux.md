---
title: "The Linux USB Stack"
subtitle: "Architecture, kernel drivers, tooling, capture and security — a complete reference"
date: 2026
lang: en-US
---

# About This Edition

This is a single, self-contained reference on **USB under Linux**: how the bus
works, how the **kernel stack and its drivers** are organised, every tool you can
use to **enumerate, investigate and capture** USB from user space, the role and
structure of **udev rules**, the techniques for **capturing USB traffic** (usbmon
and Wireshark — and the alternatives: hardware analyzers, Facedancer/Raw Gadget,
ftrace, eBPF), and a deep **security** treatment: the threat model, known **CVEs**
and their **countermeasures**, plus the ecosystem of useful projects
(USBGuard, **usbkill**, **USB2Shell / CVE-2026-98232**, Cynthion/LUNA, and more).

It is a companion volume to the Bluetooth-on-Linux and Wi-Fi-on-Linux references
and follows the same shape: narrative chapters, diagrams and sequence diagrams,
runnable commands, and a reference section.

**Audience.** System engineers and administrators, kernel and embedded
developers, security engineers / DevSecOps, and CISOs/RSSIs who need an accurate
model of the USB attack surface. Commands target a modern Linux (kernel ≥ 6.x,
`systemd`-`udev`, `usbutils`). Where a feature's kernel version matters it is
noted.

**How it is organised.**

- **Part I** — the bus and protocol: history, topology, transfers, descriptors,
  enumeration.
- **Part II** — the Linux kernel USB stack and its drivers in depth.
- **Part III** — the tools: enumeration and investigation from user space,
  graphical tools, udev, and traffic capture.
- **Part IV** — the device side (gadget, raw-gadget, USB/IP) and programming.
- **Part V** — security: threat model, CVE catalog, countermeasures, USBGuard,
  the USB2Shell case study, usbkill, and a catalog of useful projects.
- **Part VI** — reference: cheat-sheets, tables, a udev-key reference, a CVE
  table, links and a glossary.

**A note on scope.** "USB" spans a radio-free wire protocol, a sprawling kernel
subsystem, dozens of class drivers, a device (gadget) role, and a rich security
story. This document connects them: you should finish able to enumerate any
device, read its descriptors, trace its traffic four different ways, write a udev
rule that governs it, and reason precisely about whether it can harm the host.

---

# Part I — The Bus and the Protocol

# 1. A Short History of USB

USB replaced a drawer of incompatible ports (PS/2, serial, parallel, SCSI, ADB)
with one tiered, hot-pluggable, host-driven bus. Each generation raised speed and
added roles, while the Linux stack tracked it closely.

![Figure 1.1: USB specifications, the Linux stack, and landmark security events](diagrams/usb-timeline.svg)

| Era | What arrived |
|---|---|
| 1996 | **USB 1.0**: Low Speed 1.5 Mb/s, Full Speed 12 Mb/s; UHCI (Intel) and OHCI (Compaq) host controllers |
| 2000 | **USB 2.0**: High Speed 480 Mb/s, the **EHCI** controller; Linux 2.4 `usbcore` + `usbdevfs` |
| 2002 | Linux 2.5/2.6 modern `usbcore`, the **URB** model, hotplug |
| 2008 | **USB 3.0** SuperSpeed 5 Gb/s, the **xHCI** controller (one controller for all speeds) |
| 2013 | **USB 3.1** (10 Gb/s); Linux **configfs** gadgets |
| 2014 | **USB Type-C** connector and **USB Power Delivery**; **BadUSB** disclosed |
| 2017 | **USB 3.2** (20 Gb/s over two lanes); syzkaller USB fuzzing era |
| 2019 | **USB4** (40 Gb/s, built on Thunderbolt 3); DMA-attack research |
| 2022 | **USB4 v2.0** (80 Gb/s); open analyzers (Cynthion/LUNA, Packetry) |

Three ideas persist across every generation and matter for everything below:

1. **Host-driven.** The host initiates every transfer; devices only respond. A
   device cannot "call" the host unsolicited — it can only answer a poll or an
   `IN` token. This shapes both the drivers and the capture tooling.
2. **Enumeration by descriptors.** A device *describes itself* (vendor, class,
   endpoints) and the host binds a driver accordingly — which is also why a
   device can *lie* about what it is (BadUSB).
3. **Tiered star.** One host, up to seven tiers of hubs, 127 addresses.

# 2. Architecture and Topology

![Figure 2.1: USB is a tiered-star bus — one host, up to 7 tiers, 127 addresses](diagrams/usb-topology.svg)

## 2.1 Hosts, hubs and devices

- **Host** — exactly one per bus. It owns a **host controller** (xHCI/EHCI/…) and
  an integrated **root hub**, assigns addresses, schedules all traffic, and runs
  the driver stack. On Linux the host controller is driven by an **HCD** (host
  controller driver).
- **Hub** — fans out ports; may be bus- or self-powered. The **root hub** is
  tier 1; external hubs add tiers (max 7, so max 5 external hubs in a chain).
- **Device (function)** — the peripheral. It presents one or more **interfaces**,
  each bound to a driver.

Addresses run 1–127 per bus (address 0 is the transient default during
enumeration). A PC typically has several buses (one per controller/root hub), so
you routinely see `Bus 001`, `Bus 002`, … in `lsusb`.

## 2.2 Speeds and signalling

| Speed | Rate | Spec |
|---|---|---|
| Low Speed (LS) | 1.5 Mb/s | USB 1.x — HID |
| Full Speed (FS) | 12 Mb/s | USB 1.x |
| High Speed (HS) | 480 Mb/s | USB 2.0 |
| SuperSpeed (SS) | 5 Gb/s | USB 3.0 (Gen 1) |
| SuperSpeed+ | 10 / 20 Gb/s | USB 3.1 / 3.2 |
| USB4 | 40 / 80 Gb/s | USB4 / v2.0 (tunnels PCIe, DisplayPort) |

LS/FS/HS share one differential pair (D+/D−); SuperSpeed adds dedicated
SuperSpeed lanes (which is why a USB-2 analyzer cannot see SuperSpeed traffic).

## 2.3 Roles, Type-C, Power Delivery and USB4

Modern USB separates the **connector** (Type-A, Type-B, Type-C) from the
**role**:

- **Host (DRD/OTG)** — a Type-C port can be host or device and negotiate roles
  (Dual-Role Device). Linux drives the device side with its **gadget** subsystem
  (Part IV).
- **Power Delivery (PD)** — a side-band protocol negotiating up to 240 W and
  "alternate modes" (DisplayPort, Thunderbolt). Linux exposes PD/Type-C under
  `/sys/class/typec` and the `tcpm`/`ucsi` drivers.
- **USB4 / Thunderbolt** — tunnels PCIe over the cable. That PCIe tunnel is a
  **DMA path** and therefore a serious security surface (Part V); Linux gates it
  with Thunderbolt **security levels** and the IOMMU.

# 3. The USB Protocol

A USB driver, a capture trace and an exploit all speak the same primitives:
**endpoints**, **transfers**, **requests** and **descriptors**.

## 3.1 Endpoints and transfer types

An **endpoint** is a one-directional data sink/source on the device. Endpoint 0
(`ep0`) is bidirectional and mandatory — it carries control transfers and
enumeration. Other endpoints are `IN` (to host) or `OUT` (from host). Each has a
**transfer type**:

![Figure 3.1: the four USB transfer types and what each is for](diagrams/transfer-types.svg)

| Type | Guarantee | Used by |
|---|---|---|
| **Control** | reliable, structured (SETUP/DATA/STATUS) | enumeration, class requests — always on ep0 |
| **Bulk** | reliable, no timing guarantee, uses spare bandwidth | mass storage, serial, network |
| **Interrupt** | bounded latency, small, host-polled | HID (keyboard/mouse), status |
| **Isochronous** | guaranteed bandwidth, **no** retransmission | audio, video (UVC) |

## 3.2 A control transfer

Control transfers have three stages: a **SETUP** packet (an 8-byte request), an
optional **DATA** stage, and a **STATUS** stage. The 8-byte setup packet is
`bmRequestType, bRequest, wValue, wIndex, wLength` — the shape of every standard
and class request (e.g. `GET_DESCRIPTOR`, `SET_ADDRESS`, `SET_CONFIGURATION`,
HID `SET_REPORT`). This is exactly what you see decoded in a usbmon capture
(Chapter 11).

## 3.3 The descriptor hierarchy

During enumeration the device reports a tree of **descriptors**:

![Figure 3.2: the USB descriptor hierarchy reported during enumeration](diagrams/descriptor-tree.svg)

- **Device descriptor** — `idVendor`, `idProduct`, `bcdUSB`, `bDeviceClass`,
  `bMaxPacketSize0`, number of configurations.
- **Configuration descriptor** — power (`bmAttributes`, `MaxPower`), number of
  interfaces.
- **Interface descriptor** — `bInterfaceClass`/`SubClass`/`Protocol` (this is
  what binds a driver), with **alternate settings** (e.g. audio bandwidth).
- **Endpoint descriptor** — address, type, `wMaxPacketSize`, polling interval.
- **String descriptors** — human-readable manufacturer/product/serial (by index).

## 3.4 Class codes

The **class** triplet decides which driver claims an interface. The ones you meet
constantly:

| Class | Hex | Driver(s) |
|---|---|---|
| HID | `03` | `usbhid` (+ `hid-*`) |
| Mass Storage | `08` | `usb-storage`, `uas` |
| Audio | `01` | `snd-usb-audio` |
| Video (UVC) | `0e` | `uvcvideo` |
| CDC (comm) / CDC-Data | `02` / `0a` | `cdc-acm`, `cdc_ether`, `cdc_ncm` |
| Hub | `09` | `hub` (built into usbcore) |
| Vendor-specific | `ff` | a vendor driver, or libusb from user space |

A device can be a **composite** device (several interfaces, several drivers at
once) — a headset that is audio + HID, or a phone that is storage + ADB + MTP.
Class can be declared at the device level or per interface (`bDeviceClass=00`
means "see the interfaces").

# 4. Enumeration: What Happens When You Plug In

Enumeration is the handshake that turns a freshly attached device into a bound,
usable one. Watching it (with `udevadm monitor` and a usbmon trace) is the single
best way to understand the stack.

![Figure 4.1: USB enumeration — what happens when a device is plugged in](diagrams/seq-enumeration.svg)

1. **Attach & reset.** The device's pull-up resistor tells the hub a device is
   present; the hub reports a port-status change; the host resets the port and
   detects the speed.
2. **Address & describe.** On the default address 0, the host reads the start of
   the device descriptor (to learn `bMaxPacketSize0`), assigns a unique address
   with **`SET_ADDRESS`**, then reads the full descriptor tree.
3. **Configure & bind.** The host issues **`SET_CONFIGURATION`**; `usbcore`
   matches each interface against registered drivers (by VID:PID or class) and
   calls the driver's **`probe()`**, which creates the character/block/input/net
   device. A **uevent** is emitted and **udev** applies its rules.

Everything after this — a `/dev/sdb`, an `/dev/input/eventX`, an `hci0`, a
`/dev/ttyUSB0` — is a driver's `probe()` having succeeded. When a device "does
nothing" on plug-in, the question is always *which of these steps failed*, and
`dmesg`/`udevadm monitor` tell you which (Chapters 8–10).

# 5. Connectors, Power and Electrical Characteristics

USB is a *connector* standard as much as a protocol. The plug shape, pin count,
and power rules differ across generations, and several of them have direct
security consequences.

![Figure 5.1: USB connector families and the power each tier can deliver](diagrams/connectors-power.svg)

## 5.1 The connector families

| Connector | Pins | Typical use | Notes |
|---|---|---|---|
| **Type-A** | 4 (USB2) / 9 (USB3) | host ports on PCs, chargers | the flat rectangular plug; USB3 adds a second row of 5 SuperSpeed pins (blue tongue) |
| **Type-B** | 4 / 9 | printers, scanners, audio interfaces | the square "device" plug |
| **Mini-A / Mini-B** | 5 | legacy cameras, older phones | mostly obsolete |
| **Micro-A / Micro-B** | 5 | phones, tablets (pre-2016) | Micro-B adds an **ID pin** for OTG role detection |
| **Micro-B SuperSpeed** | 10 | USB3 external drives | the wide "double" micro plug |
| **Type-C** | **24** | everything modern | reversible, role-agile, carries USB + PD + alternate modes |

**USB 2 Type-A pinout** (the one worth memorising): `VBUS (+5V)`, `D−`, `D+`,
`GND`. SuperSpeed adds two differential pairs (`SSTX±`, `SSRX±`) and a ground.

## 5.2 Type-C: 24 pins and why it is different

Type-C is reversible because its 24 pins are symmetric (A-side and B-side
mirror). Beyond USB data it carries:

- **CC1/CC2 (Configuration Channel)** — detects attach, orientation, and the
  host/device **role**; advertises available current via a pull-up resistor
  (Rp) value, and carries the PD communication.
- **SBU1/SBU2 (sideband)** — used by **alternate modes** (DisplayPort,
  Thunderbolt).
- **VBUS/GND** (multiple) and two full SuperSpeed lanes.

The role negotiation (DFP = host, UFP = device, DRP = either) happens over CC
*before* any USB enumeration — a layer most people never see but which the
`tcpm`/`typec` Linux drivers implement, exposed under `/sys/class/typec`.

## 5.3 Voltage, current and power

USB power rides on **VBUS**, nominally **5 V** except under Power Delivery.
Current entitlements evolved:

| Standard | Voltage | Max current | Max power | Mechanism |
|---|---|---|---|---|
| USB 2.0 | 5 V | 500 mA | **2.5 W** | configured (after enumeration); 100 mA before |
| USB 3.x | 5 V | 900 mA | **4.5 W** | 150 mA unit load, up to 6 loads |
| Battery Charging (BC1.2) | 5 V | 1.5 A | **7.5 W** | dedicated charging port (DCP) |
| Type-C current | 5 V | 1.5 A / 3 A | **7.5 / 15 W** | CC pull-up resistor (Rp) advertises the level |
| USB PD 3.0 | up to 20 V | 5 A | **100 W** | PD contract over CC |
| USB PD 3.1 EPR | up to **48 V** | 5 A | **240 W** | Extended Power Range (PD 3.1, 2021) |

Key points:

- A plain USB 2.0 port **may deliver only 100 mA until the device is enumerated
  and requests more** (up to 500 mA). A device that pulls more can be refused —
  some hubs/ports report over-current (`dmesg`: "over-current change").
- **Type-C without PD** signals current purely by resistor (no negotiation):
  1.5 A or 3 A at 5 V.
- **USB PD** is a full digital negotiation (structured messages over CC). Higher
  voltages (9/15/20/28/36/48 V) require a PD contract; a non-PD device never
  sees more than 5 V.

## 5.4 Security capabilities and risks by type

Power and connector capability translate into attack surface:

| Capability | Where | Security implication |
|---|---|---|
| **Data pins on every port** | all USB | "juice jacking": a charging port can also move data — use a **data-blocker** ("USB condom") or charge-only cable at untrusted ports |
| **Role agility (DRD/OTG)** | Micro-OTG, Type-C | a "charger" can become a **host** and drive your device, or vice-versa; a malicious peripheral can claim the host role |
| **Alternate modes / Thunderbolt tunnelling** | Type-C / USB4 | tunnels **PCIe → DMA**: a malicious dock can read/write system memory (**Thunderspy** class). Defend with IOMMU + Thunderbolt security levels |
| **PD firmware & high voltage** | PD chargers | a compromised PD source could push wrong voltages; "USB Killer" devices inject high-voltage spikes to destroy ports (physical) |
| **No authentication of power source** | all | the host cannot cryptographically trust a charger (USB-C Authentication exists in spec but is rarely deployed) |

Practical rules: at kiosks/airports use **charge-only** cables or a data
blocker; on laptops that expose **Thunderbolt/USB4**, keep the **IOMMU on** and
the Thunderbolt security level at `user`/`secure` (Part V); never plug an unknown
Type-C dock into a sensitive machine.

---

# Part II — The Linux Kernel USB Stack

# 6. The Stack at a Glance

The Linux USB subsystem lives under `drivers/usb/` and is layered so that one
core mediates between many host controllers below and many class drivers above.

![Figure 6.1: the Linux USB stack, host side and gadget side](diagrams/kernel-stack.svg)

| Layer | Role | Where |
|---|---|---|
| **HCD** (host controller driver) | talk to the silicon; schedule transfers | `xhci-hcd`, `ehci-hcd`, `ohci-hcd`, `uhci-hcd`, `dwc3`, … |
| **usbcore** | enumeration, the URB abstraction, the hub driver, sysfs, usbfs, usbmon, power management | `drivers/usb/core/` |
| **class/function drivers** | turn a USB interface into a block/input/sound/net/tty device | `usb-storage`, `usbhid`, `snd-usb-audio`, `cdc_*`, … |
| **gadget subsystem** | the *device* role — make Linux present itself as a USB device | `drivers/usb/gadget/`, UDC drivers, `dummy_hcd`, `raw-gadget` |

The design goal is that a class driver (say `usbhid`) never touches a host
controller directly: it submits **URBs** to `usbcore`, which hands them to
whatever HCD owns the device. The same `usbhid` therefore works on xHCI, EHCI,
a Raspberry Pi's dwc2, or a virtual `dummy_hcd` with no change.

# 7. Kernel Drivers and Bricks in Depth

This chapter details the kernel pieces that manage USB — the question "which
driver/brick does what" — because diagnosing a USB problem, writing a driver, or
reasoning about the attack surface all require it.

## 7.1 usbcore and the driver model

`usbcore` (`usbcore.ko`) is the heart. It registers the **USB bus type** with the
Linux driver model, so devices and drivers match the same way as PCI or
platform devices. A USB driver is a `struct usb_driver` with:

- a **`.id_table`** of `struct usb_device_id` entries (match by VID:PID, by
  class/subclass/protocol, or by interface class). `MODULE_DEVICE_TABLE(usb, …)`
  exports it so that **modalias** + udev can autoload the module on hotplug.
- a **`.probe()`** called when a matching interface appears, and a
  **`.disconnect()`** on removal.
- `.suspend`/`.resume` for power management.

Matching is **per interface** (a composite device binds several drivers at
once). The flow: device appears → `usbcore` reads descriptors → for each
interface it searches registered `usb_driver`s → calls `probe()` → the driver
claims the interface and creates its user-visible device.

```
# the modalias that drives autoloading:
cat /sys/bus/usb/devices/1-1/modalias
#  usb:v046DpC52Bd...dc00dsc00dp00icFFiscFFipFFin00
# which module handles a modalias?
modprobe -R 'usb:v046DpC52B...'          # or: usbhid, via the class match
```

## 7.2 The URB — the unit of USB I/O

Every transfer is a **URB** (USB Request Block, `struct urb`): it names the
endpoint, a buffer, a length, a completion callback, and flags. A driver fills a
URB and calls **`usb_submit_urb()`**; `usbcore` queues it to the HCD; on
completion the HCD calls back. Synchronous helpers wrap this:
`usb_control_msg()` (control transfers), `usb_bulk_msg()`, `usb_interrupt_msg()`.
URBs are the exact objects a usbmon capture mirrors, and `usb_submit_urb` /
`usb_control_msg` are the natural kprobe points for eBPF tracing (Chapter 12).

## 7.3 Host Controller Drivers (HCDs)

The HCD abstracts the controller hardware behind a common interface so usbcore is
hardware-agnostic:

| HCD | Hardware | Speeds |
|---|---|---|
| **xhci-hcd** | eXtensible HCI — the modern controller | all speeds, incl. SuperSpeed/USB4 |
| **ehci-hcd** | Enhanced HCI | High Speed (USB 2.0) |
| **ohci-hcd / uhci-hcd** | legacy USB 1.1 controllers | LS/FS |
| **dwc3 / dwc2** | Synopsys DesignWare (SoCs, Raspberry Pi) | host + **gadget** (dual-role) |
| **musb-hdrc** | Mentor (older TI/OMAP SoCs) | dual-role |
| **chipidea, isp1760, …** | embedded IP blocks | varies |

On a PC today it is almost always `xhci-hcd` (one controller handles every
speed). `lsusb -t` shows which driver backs each bus.

## 7.4 The hub driver

The **hub driver** (built into usbcore) is itself a USB class driver (class 09).
It owns the root hub and every external hub, polls their status endpoints, and
drives the **port state machine**: debounce, reset, speed detection, and the
power/over-current logic. Nearly all enumeration messages in `dmesg`
("new high-speed USB device number N using xhci_hcd") come from the hub driver.
It also implements **per-port power control** and the `authorized` attribute used
for security policy (Part V).

## 7.5 The class and function drivers

This is the broad catalogue — the drivers that turn a USB interface into
something usable:

| Subsystem | Driver(s) | Produces |
|---|---|---|
| **Mass storage** | `usb-storage` (BBB transport), `uas` (USB Attached SCSI) | a SCSI device → `/dev/sdX` |
| **HID** | `usbhid` + `hid-generic`/`hid-*` | `/dev/input/eventX`, `hidraw` |
| **Audio** | `snd-usb-audio` | an ALSA card |
| **Video** | `uvcvideo` | `/dev/videoX` (V4L2) |
| **Serial** | `usbserial` + `ftdi_sio`, `cp210x`, `pl2303`, `ch341`, `option` (WWAN) | `/dev/ttyUSBx`, `/dev/ttyACMx` |
| **Communications** | `cdc-acm` (modems/serial), `cdc_ether`, `cdc_ncm`, `cdc_mbim` | `/dev/ttyACMx`, a net iface |
| **Networking** | `usbnet`, `r8152`, `ax88179_178a`, `rndis_host` | `ethX`/`usbX` |
| **Bluetooth** | `btusb` | an `hci` device |
| **Printers** | `usblp` | `/dev/usb/lpX` |
| **Hub** | `hub` (in usbcore) | child ports |

`usb-storage` vs `uas`: `uas` is the newer, faster SCSI-over-USB transport used
by SuperSpeed drives (command queueing); `usb-storage` is the classic
Bulk-Only Transport. Both feed the kernel **SCSI** layer — which is exactly the
path CVE-2026-98232 ("USB2Shell") abuses (Part V).

## 7.6 usbfs, usbmon and debug bricks

- **usbfs** (`/dev/bus/usb/BBB/DDD`, the old `/proc/bus/usb`) — the character
  interface that lets **user-space drivers** (libusb, PyUSB) claim an interface
  and do I/O without a kernel driver. This is how `lsusb -v`, firmware tools and
  many vendor utilities work.
- **usbmon** — the kernel's traffic-capture facility (Chapter 12): it mirrors
  every URB to `/dev/usbmonN` and a text view in `debugfs`.
- **`/sys/kernel/debug/usb/devices`** — a legacy text dump of the device tree
  (when `debugfs` + `CONFIG_USB_DEBUG`-era support is present).

## 7.7 Quirks and module parameters

Real devices misbehave, so usbcore carries a **quirks** table
(`struct usb_device_id` + quirk flags) and a boot/runtime override:

```
# tell usbcore a device needs a specific workaround (e.g. no LPM, reset-resume):
usbcore.quirks=046d:c52b:k            # kernel cmdline, VID:PID:flags
# per-driver params, e.g. usb-storage:
usb-storage.delay_use=0
# disable autosuspend globally or per device:
usbcore.autosuspend=-1
echo on > /sys/bus/usb/devices/1-1/power/control
```

## 7.8 Power management

usbcore implements **USB autosuspend**: idle devices are suspended to save power,
controlled per device under `/sys/bus/usb/devices/*/power/`
(`control` = `auto`/`on`, `autosuspend_delay_ms`). It matters operationally
(a mouse that "lags" after idle is often an autosuspend quirk) and is tunable per
device via udev `ATTR{power/control}`. Selective suspend interacts with remote
wakeup (a device signalling the host to resume).

## 7.9 How the bricks fit for a plugged-in flash drive

Tracing one device end-to-end ties it together: hub driver detects the port
change → usbcore resets, addresses, reads descriptors → matches
`bInterfaceClass=08` to **`usb-storage`/`uas`** → the driver registers a SCSI
host → the SCSI layer probes the LUN → the block layer creates `/dev/sdb` →
usbcore emits a uevent → **udev** names it, sets permissions, maybe auto-mounts.
Six kernel bricks (hub, usbcore, usb-storage, SCSI, block, driver core) plus
user-space udev, for one plug-in — and every one of them is a place to observe
(Chapters 8–12) or to harden (Part V).

# 8. USB Hardware and How the System Drives It

To reason about performance, failures and the DMA attack surface you need the
hardware picture: the controller, the PHY, the hubs and the wire, and how the
kernel and udev turn electrical events into `/dev` nodes.

![Figure 8.1: the hardware-to-user-space chain for one USB device](diagrams/hw-chain.svg)

## 8.1 The host controller (xHCI) up close

The **host controller** is a PCI(e) device. The modern one, **xHCI**, presents a
register interface (MMIO) and three kinds of **ring** in system RAM that the
driver and controller share:

- a **command ring** (driver → controller: configure endpoint, address device…),
- an **event ring** (controller → driver: transfer completed, port changed…),
- per-endpoint **transfer rings** holding TRBs (Transfer Request Blocks) that
  point at data buffers.

The controller **DMAs** data to/from those buffers and raises **MSI-X
interrupts**; the HCD's interrupt handler drains the event ring and completes the
matching URBs. The controller also runs the **frame scheduler**: a 1 ms frame
(USB2) / 125 µs microframe (USB2 HS and USB3), emitting **SOF** (Start-of-Frame)
and apportioning the bus among periodic (interrupt/isochronous) and asynchronous
(bulk/control) transfers. This scheduling is why interrupt and isochronous
endpoints get latency/bandwidth guarantees and bulk does not.

Earlier controllers (**EHCI** for HS, **OHCI/UHCI** for FS/LS) used different
descriptor structures (queue heads, iTDs) but the same idea: shared DMA
structures + interrupts. xHCI unified all speeds into one model.

## 8.2 PHYs and signalling

Between controller and connector sits a **PHY** (physical layer):

- **UTMI+/ULPI** for USB 2.0, **PIPE** for SuperSpeed. On SoCs the PHY is a
  separate IP block with its own Linux driver (`drivers/phy/`), which is why an
  embedded board can enumerate nothing if its USB PHY driver is missing.
- On the wire, USB 2.x encodes bits with **NRZI** plus **bit-stuffing**, framed
  into **packets** that begin with a **PID** (token: `IN`/`OUT`/`SETUP`/`SOF`;
  data: `DATA0/1`; handshake: `ACK`/`NAK`/`STALL`). SuperSpeed uses 8b/10b (Gen 1)
  or 128b/132b (Gen 2) line coding on dedicated lanes and a packetised,
  connection-oriented protocol.

A practical consequence: software capture (usbmon) sees **URBs/transfers**, not
these wire packets — to see NRZI, PIDs, link-layer SuperSpeed traffic or malformed
signalling you need a **hardware analyzer** (Chapter 13).

## 8.3 Hubs and transaction translators

A hub is active electronics, not a splitter. A **High-Speed hub** that has
Low/Full-Speed devices below it runs a **Transaction Translator (TT)** that
brokers between the 480 Mb/s upstream and the slow downstream device, so the fast
bus is not held hostage by a slow mouse. Hubs also implement **per-port power
switching** and **over-current** reporting (`dmesg`: "over-current condition"),
and it is the hub + the kernel hub driver that generate the port-state events that
begin enumeration.

## 8.4 DMA, the IOMMU and the USB4/Thunderbolt surface

Because the controller performs **DMA** into system memory, a controller — or a
peripheral that can reach a DMA engine — can in principle read or write RAM. For
plain USB the device cannot DMA (only the host controller does), but **USB4 /
Thunderbolt tunnels PCIe over the cable**, and a PCIe device *can* DMA. That makes
a malicious USB4 dock a potential **arbitrary-memory read/write** device
(the Thunderspy class). The defence is the **IOMMU** (Intel VT-d / AMD-Vi /
ARM SMMU), which confines what any DMA-capable device may address, plus
Thunderbolt **security levels** (Chapter 16). Keep the IOMMU enabled
(`intel_iommu=on`/`amd_iommu=on` where not default) on machines exposing USB4.

## 8.5 From electrical event to /dev node — the whole path

Reading Figure 8.1 top to bottom for a plugged-in keyboard:

1. **Electrical:** the device PHY asserts its pull-up; the hub detects it and
   signals a port-status change on its interrupt endpoint.
2. **Controller/HCD:** the hub driver (via usbcore and the HCD rings) resets the
   port, detects the speed, and runs enumeration control transfers.
3. **usbcore:** reads the descriptor tree, assigns the address, issues
   `SET_CONFIGURATION`, and matches `bInterfaceClass=03` to `usbhid`.
4. **Class driver:** `usbhid.probe()` claims the interface, parses the HID report
   descriptor, and registers an input device → `/dev/input/eventX` + `hidraw`.
5. **uevent → udev:** usbcore emits a netlink uevent; `systemd-udevd` matches
   rules and creates the symlinks, sets permissions/ownership, assigns the device
   to the seat, and may run programs.

Every box in that chain is observable and most are hardenable — the subject of
Parts III and V. The **sysfs model** (next chapter) is the stable window into the
kernel half of this path; **udev** (Chapter 12) is the policy engine for the
user-space half.

---

# Part III — Enumerating, Investigating and Capturing

# 9. The sysfs, procfs and debugfs Windows

Before the tools, know the files they read. The kernel exposes the entire USB
topology as a stable ABI; every `lsusb` field comes from here.

## 9.1 /sys/bus/usb — the device model

```
/sys/bus/usb/devices/
  usb1, usb2, ...        # root hubs (one per bus)
  1-1, 1-1.2, ...        # devices: BUS-PORT[.PORT...] path = physical position
  1-1:1.0                # an interface (DEV:CONFIG.INTERFACE)
```

Per-device attributes (read-only unless noted) — the raw descriptor fields:

| File | Meaning |
|---|---|
| `idVendor`, `idProduct` | the VID:PID |
| `manufacturer`, `product`, `serial` | string descriptors |
| `bDeviceClass`, `bDeviceSubClass`, `bDeviceProtocol` | device-level class |
| `bcdUSB`, `bMaxPacketSize0`, `bNumConfigurations` | device descriptor |
| `speed` | 1.5 / 12 / 480 / 5000 … (Mb/s) |
| `busnum`, `devnum`, `devpath` | bus, address, physical path |
| `authorized` (rw) | 1 = enumerate, 0 = refuse — **security knob** (Part V) |
| `power/control`, `power/autosuspend_delay_ms` (rw) | autosuspend |
| `descriptors` | the raw binary descriptor blob |
| `product`/`interface`/`bInterfaceClass` (on `:C.I`) | per-interface class |

```
# the position-stable path and class of every device, one line each:
for d in /sys/bus/usb/devices/[0-9]*-*; do
  [ -e "$d/idVendor" ] && echo "$(basename "$d")  $(cat "$d/idVendor"):$(cat "$d/idProduct")  cls=$(cat "$d/bDeviceClass")  $(cat "$d/product" 2>/dev/null)"
done
```

## 9.2 usbfs: /dev/bus/usb

`/dev/bus/usb/BBB/DDD` is the character device per USB device (the modern
`usbfs`). Tools like `lsusb -v`, `libusb` apps and firmware flashers open it to
issue control transfers directly. Permissions on these nodes are what a udev rule
adjusts so a non-root user can talk to a device (Chapter 12).

## 9.3 debugfs

- `/sys/kernel/debug/usb/devices` — a human-readable dump of the whole tree
  (topology, descriptors) when available.
- `/sys/kernel/debug/usb/usbmon/` — the **usbmon** text interface (Chapter 13).

## 9.4 procfs (legacy)

`/proc/bus/usb/` was the old mount point (deprecated, replaced by `/dev/bus/usb`);
`cat /proc/bus/input/devices` still lists input devices (useful for HID).

# 10. Enumerating and Investigating From User Space

This is the tool catalog the question "what tools can I use with USB to
enumerate and investigate" asks for. They all read the ABIs of Chapter 9.

![Figure 10.1: which tool answers which USB question, by layer](diagrams/tooling-map.svg)

## 10.1 The core: usbutils

| Tool | Package | Use |
|---|---|---|
| **`lsusb`** | usbutils | list devices (`-t` tree, `-v` verbose descriptors, `-d VID:PID`, `-s BUS:DEV`) |
| **`usb-devices`** | usbutils | a scriptable text dump of every device (reads sysfs) |
| **`lsusb.py`** | usbutils / usbutils-python | a colourised tree with more detail than `lsusb -t` |

```
lsusb                        # one line per device
lsusb -t                     # the bus/hub/device tree, with drivers
lsusb -v -d 046d:c52b        # full descriptor dump of one device
lsusb -D /dev/bus/usb/001/005  # decode a specific device node
usb-devices                  # scriptable per-device records
```

`lsusb -v` is the workhorse for investigation: it prints the device,
configuration, interface and endpoint descriptors, the class-specific descriptors
(HID report size, audio formats), and the string descriptors — the whole of
Chapter 3 for a real device.

## 10.2 Live event watching

| Tool | Use |
|---|---|
| **`udevadm monitor`** | watch kernel uevents and udev events in real time as you plug/unplug |
| **`dmesg -w`** / **`journalctl -kf`** | the kernel's own narration of enumeration, resets, errors |
| **`udevadm info`** | dump all properties/attributes of a device (`-a` walks the parent chain — the keys for writing rules) |
| **`usbtop`** | per-device bus **bandwidth** in real time (reads usbmon) |

```
udevadm monitor --udev --property           # see ACTION/DEVPATH/ID_* per event
udevadm info -a -n /dev/sdb                  # every ATTRS{} you can match in a rule
udevadm info -q property -n /dev/ttyUSB0     # the ENV{} properties
dmesg -w                                     # live kernel log while you plug in
```

## 10.3 Device-specific investigation

| Tool | For |
|---|---|
| **`usbhid-dump`** | dump HID report descriptors (what a keyboard/mouse/gamepad reports) |
| **`lsinput` / `evtest`** | inspect input devices an HID produced |
| **`sg_inq`, `sg_vpd`, `sg3_utils`** | SCSI INQUIRY/VPD of a USB storage device |
| **`lsblk -o +VENDOR,MODEL,SERIAL,TRAN`**, **`smartctl -d sat`** | storage topology & SMART over USB |
| **`hwinfo --usb`**, **`lshw -class bus`** | alternative inventories with extra detail |
| **`usbreset`** (ioctl `USBDEVFS_RESET`) | re-enumerate a wedged device without unplugging |

## 10.4 A read-only recon script

A dependency-light sweep that combines the tree, per-device sysfs attributes and
the authorization policy, for a quick inventory or a baseline snapshot:

<!-- include-code: bash ../examples/shell/usb-recon.sh -->

# 11. Graphical and External Tools

For desktops and for less CLI-centric users, several GUIs enumerate and detect
USB devices.

| Tool | Platform | What it shows |
|---|---|---|
| **usbview** | Linux (GTK) | the classic graphical device tree with full descriptors (the GUI twin of `lsusb -t -v`) |
| **GNOME Disks (`gnome-disks`)** | Linux | USB storage devices, partitions, SMART, benchmarks |
| **KDE Info Center → USB Devices** | Linux | the USB tree in a KDE panel |
| **Wireshark (GUI)** | Linux/Win/mac | live USB capture + dissection via usbmon (Chapter 13) |
| **Cynthion / Packetry / ViewSB** | cross-platform | GUIs for the Great Scott Gadgets hardware analyzer and generic USB analysis |
| **USBView (usbtreeview)** | Windows / Linux port | detailed device-tree + descriptor viewer |
| **GNOME/KDE device notifiers, `udiskie`** | Linux | tray notifications and auto-mount of USB media |

For headless or remote systems the CLI tools of Chapter 10 are preferable; the
GUIs matter for field diagnostics and for operators who watch for *unexpected*
devices appearing (a quick visual "what just got added"). Pair any of them with
the live `udevadm monitor` to correlate a GUI appearance with the kernel event.

# 12. udev and USB Device Management

**udev** is the user-space half of hot-plug. When the kernel enumerates a device
and emits a **uevent**, `systemd-udevd` receives it and applies **rules** that
create `/dev` nodes and symlinks, set ownership and permissions, tag the device,
set properties, and run programs. For USB it is where *policy* lives: naming,
access, auto-mount, power, and security.

![Figure 12.1: hotplug — from a kernel uevent to a udev rule action](diagrams/seq-udev.svg)

## 12.1 How it works

1. The kernel sends a **uevent** over a netlink socket, carrying
   `ACTION` (`add`/`remove`/`change`/`bind`), `SUBSYSTEM` (`usb`, `block`, `tty`,
   `net`, `input`, `hidraw`…), `DEVPATH`, and a `MODALIAS`.
2. `systemd-udevd` reads the rules from `/usr/lib/udev/rules.d/` (shipped) and
   `/etc/udev/rules.d/` (local, higher priority), processed in **lexical order of
   filename** (hence the `NN-name.rules` convention).
3. Matching rules apply their assignments: create symlinks, set `MODE/OWNER/GROUP`,
   add `TAG`s, set `ENV{}`, and schedule `RUN+=` programs.

Reload after editing: `sudo udevadm control --reload`; re-trigger existing
devices with `sudo udevadm trigger`.

## 12.2 Rule structure — match keys and operators

A rule is a comma-separated list of **match** clauses and **assignment** clauses.

**Operators:** `==` (match equal), `!=` (match not-equal), `=` (assign),
`+=` (append to a list), `:=` (assign and forbid later change).

**The crucial ATTR vs ATTRS distinction:**

| Key | Scope |
|---|---|
| `KERNEL`, `SUBSYSTEM`, `DRIVER`, `ATTR{file}` | **this** device only |
| `KERNELS`, `SUBSYSTEMS`, `DRIVERS`, `ATTRS{file}` | **any parent** in the device chain (walks up) |

Because a `tty` or `block` device is a *child* of the USB device, you match the
USB VID:PID with **`ATTRS{idVendor}`** (parent) while setting a symlink on the
child. This is the single most common udev confusion.

**Common match keys for USB:** `SUBSYSTEM`, `ACTION`, `ATTRS{idVendor}`,
`ATTRS{idProduct}`, `ATTRS{serial}`, `ATTR{bDeviceClass}`, `ENV{ID_BUS}`,
`ENV{ID_USB_INTERFACES}`, `ENV{DEVTYPE}`, `KERNEL`, `DRIVERS`.

**Common assignments:** `NAME`, `SYMLINK+=`, `OWNER`, `GROUP`, `MODE`,
`TAG+=` (`uaccess`, `systemd`), `ENV{...}=`, `RUN+=`, `GOTO`/`LABEL`,
`IMPORT{program}`, `OPTIONS` (`last_rule`, `ignore_device`).

**Substitutions:** `%k` (kernel name), `%n` (number), `%s{attr}` (an attribute),
`%E{env}` (an env var), `%M`/`%m` (major/minor), `%p` (devpath).

## 12.3 Finding the keys for a device

```
udevadm info -q property -n /dev/ttyUSB0       # the ENV{} properties
udevadm info -a -n /dev/ttyUSB0                 # every ATTR/ATTRS up the chain
udevadm test $(udevadm info -q path -n /dev/ttyUSB0)  # dry-run the rules
udevadm monitor --udev --property               # watch events live
```

`udevadm info -a` is the authoritative source for writing a rule: it prints, for
the device and every parent, the exact `ATTR{}`/`ATTRS{}` values you can match.

## 12.4 A catalog of USB udev rules

The example file below is an annotated, broad catalog grouped by purpose —
**naming/symlinks, permissions/groups, known device families** (Android/ADB,
Arduino/ESP, ST-Link/J-Link debug probes, YubiKey/FIDO, printers/scanners, WWAN
modems), **storage/auto-mount, power management, networking**, and
**security/policy** (deny mass-storage, block BadUSB HID, allow-list a keyboard,
audit-log every device, lock on change). Use it as a starting library:

<!-- include-code: ini ../examples/udev/90-usb-example.rules -->

## 12.5 Patterns worth internalising

- **Access without root:** prefer `TAG+="uaccess"` (systemd grants the device to
  the active seat's user) over hard-coding `MODE="0666"`, which exposes the
  device to everyone.
- **Stability:** match on `ATTRS{serial}` when a VID:PID is shared by several
  units; use `SYMLINK+=` (never rename the kernel `NAME` of a node you do not
  own, e.g. `sd*`).
- **Security rules fire early:** to *deny authorization*
  (`ATTR{authorized}="0"`) the rule must run on `ACTION=="add"` for the
  `usb_device` (not an interface). Order matters — put allow-list `GOTO` before
  the blanket deny.
- **`RUN+=` is not for daemons:** it must be short and non-blocking; to start a
  service use `TAG+="systemd"` + `ENV{SYSTEMD_WANTS}=`.

# 13. Capturing and Tracing USB Traffic

"How do I capture USB frames?" has more than one answer. The software tools see
**URBs/transfers** (what the host submitted and completed); only hardware sees the
**wire**. Here is the full menu, software to hardware.

![Figure 13.1: the techniques for observing USB traffic, from software to hardware](diagrams/capture-map.svg)

## 13.1 usbmon + Wireshark/tshark (the default)

**usbmon** is the kernel's built-in capture facility. It mirrors every URB on a
bus to a capture interface. Wireshark and `tshark` read it directly and dissect
it as USB (and further, as the class protocol — HID, Mass Storage/SCSI, CDC).

![Figure 13.2: capturing USB traffic with usbmon + Wireshark/tshark](diagrams/seq-usbmon-capture.svg)

```
sudo modprobe usbmon
# find the bus of your device (Bus 003 -> interface usbmon3; usbmon0 = all buses)
lsusb                                  # note "Bus 003 Device 005"
# live capture with tshark on that bus:
sudo tshark -i usbmon3 -Y 'usb.device_address == 5'
# or GUI Wireshark: pick interface 'usbmon3', filter usb.transfer_type==0x01 (int)
# text interface (no Wireshark needed), human-readable URBs:
sudo cat /sys/kernel/debug/usb/usbmon/3u
```

**Permissions** (to capture as a non-root user): add yourself to the `wireshark`
group (so `dumpcap` has `cap_net_raw`), or
`sudo setfacl -m u:$USER:r /dev/usbmon*`, or
`sudo setcap cap_net_raw,cap_net_admin+eip $(command -v dumpcap)`.

**Useful display filters:** `usb.transfer_type` (0 iso, 1 int, 2 control, 3 bulk),
`usb.device_address`, `usb.endpoint_address`, `usb.src`/`usb.dst`,
`usb.capdata`, and class dissectors `usbhid.data`, `usbms` (mass storage), `scsi`.

**Limitation:** usbmon shows transfers the host made — not low-level signalling,
and on SuperSpeed only what the stack submits. It cannot see a device that is
refused before enumeration, or the wire-level handshakes.

## 13.2 USBPcap (Windows) and ViewSB

On **Windows**, **USBPcap** is the usbmon equivalent and feeds the same Wireshark
dissectors. **ViewSB** is a cross-platform USB analysis frontend that can take
input from usbmon, USBPcap or hardware backends — handy when you move captures
between platforms.

## 13.3 ftrace: tracepoints and function tracing

The kernel's **ftrace** can trace USB activity without any capture tool:

- **xHCI tracepoints** — the xHCI driver is richly instrumented. Enable events
  under `/sys/kernel/tracing/events/xhci-hcd/` to watch ring operations, URBs,
  transfer events at the controller level.
- **Function tracer / function_graph** on usbcore symbols
  (`usb_submit_urb`, `usb_control_msg`, `hub_*`) to follow the code path of an
  enumeration or a stall.

```
cd /sys/kernel/tracing
echo 1 > events/xhci-hcd/enable            # all xHCI tracepoints
echo function_graph > current_tracer
echo 'usb_*'  > set_ftrace_filter          # or hub_port_init, usb_submit_urb
cat trace_pipe                              # live
```

ftrace is the right tool when the question is *"what is the kernel doing"* (a
device that resets in a loop, an enumeration that hangs) rather than *"what bytes
crossed the bus."*

## 13.4 eBPF / bpftrace

For programmable, low-overhead tracing, attach **eBPF** probes to USB core
functions. This is ideal for ad-hoc questions ("which process/driver submits URBs
to this device", "how big are the control transfers", latency histograms):

```
# count URB submissions by endpoint:
sudo bpftrace -e 'kprobe:usb_submit_urb { @[arg0] = count(); }'
# watch control transfers (SETUP requests) with their request codes:
sudo bpftrace -e 'kprobe:usb_control_msg { printf("ctrl req=%d val=%d\n", arg2, arg3); }'
# enumeration latency via hub_port_init:
sudo bpftrace -e 'kprobe:hub_port_init { @t[tid]=nsecs } kretprobe:hub_port_init /@t[tid]/ { @ns=hist(nsecs-@t[tid]); delete(@t[tid]); }'
```

eBPF sees kernel-internal events usbmon does not (which function, which task,
timing), but — like usbmon — it is host-side, not wire-level. The **raw-gadget**
device fuzzer (Chapter 14) and tools like **Tetragon** build on the same
machinery for security monitoring.

## 13.5 Hardware analyzers (the wire)

To see the **actual wire** — NRZI/PIDs, link-layer SuperSpeed, malformed
signalling, a device that never enumerates — you need hardware inserted inline:

| Analyzer | Notes |
|---|---|
| **Cynthion** (Great Scott Gadgets, LUNA gateware) + **Packetry/ViewSB** | open-source USB 2.0 analyzer and MITM/emulation platform |
| **OpenVizsla** | open-source FPGA USB analyzer |
| **Total Phase Beagle**, **Ellisys**, **LeCroy/Teledyne** | commercial, high-end (SuperSpeed, protocol-aware) |

A hardware analyzer sits between host and device and records everything,
including traffic the host OS never exposes. It is the only way to debug
enumeration failures, certify a device, or reverse a proprietary protocol at the
signalling level.

## 13.6 Device emulation and MITM: Facedancer and Raw Gadget

To **be** a device (or sit in the middle) — for testing, fuzzing, or offensive
research — use device-role tooling:

- **Facedancer** (Great Scott Gadgets) — a Python framework to emulate arbitrary
  USB devices from a host, with backends including GreatFET and **Raw Gadget on
  Linux**.
- **Raw Gadget** (`drivers/usb/gadget/legacy/raw_gadget`) — a kernel interface
  that lets user space craft arbitrary device behaviour; it is what the
  **syzkaller USB fuzzer** drives to test the host stack, and a Linux backend for
  Facedancer.
- **USBProxy2 / LUNA** — man-in-the-middle a real device, logging and optionally
  modifying every transfer.

These overlap with security (BadUSB emulation, fuzzing the host) — see Part V.

## 13.7 Replaying a capture: usbrply

**usbrply** converts a Wireshark `.pcap`/`.cap` of a USB session into replayable
code (libusb/PyUSB), so you can reproduce a device's control sequence or reverse a
vendor protocol captured with usbmon.

## 13.8 Which technique to use

| Question | Tool |
|---|---|
| What bytes crossed the bus (transfers)? | **usbmon + Wireshark/tshark** |
| What is the kernel doing during enumeration/stall? | **ftrace** (xhci-hcd events, function_graph) |
| Which task/driver, timing, histograms? | **eBPF / bpftrace** |
| Wire-level signalling / device that won't enumerate? | **hardware analyzer** (Cynthion, Beagle…) |
| Emulate / MITM / fuzz a device? | **Facedancer + Raw Gadget**, USBProxy2 |
| Reproduce a captured exchange? | **usbrply** |

---

# Part IV — The Device Side and Programming

# 14. The Gadget Side: Making Linux a USB Device

So far Linux has been the **host**. With a device-capable controller (a UDC —
USB Device Controller, common on SoCs, phones, Raspberry Pi Zero), Linux can be
the **device**: a flash drive, a serial port, a network adapter, a keyboard.

![Figure 14.1: the Linux gadget (device-role) stack](diagrams/gadget-stack.svg)

## 14.1 configfs gadgets

The modern way composes a gadget at runtime via **configfs** under
`/sys/kernel/config/usb_gadget/`: you create a gadget directory, set the
descriptors (VID/PID/strings), add **functions**, and bind it to a UDC.

```
cd /sys/kernel/config/usb_gadget/ && mkdir g1 && cd g1
echo 0x1d6b > idVendor ; echo 0x0104 > idProduct     # Linux Foundation / composite
mkdir -p functions/acm.usb0                            # a serial port function
mkdir -p configs/c.1 && ln -s functions/acm.usb0 configs/c.1/
ls /sys/class/udc > UDC                                # bind -> the gadget goes live
```

**Functions** include `mass_storage` (export a file/LUN), `acm`/`ecm`/`ncm`
(serial/Ethernet), `hid` (emulate a keyboard — the legitimate cousin of BadUSB),
`uac` (audio), and **ffs** (FunctionFS — implement the function entirely in user
space). The older **legacy `g_*` modules** (`g_serial`, `g_mass_storage`,
`g_ether`, `g_multi`) do fixed combinations without configfs.

## 14.2 dummy_hcd and raw-gadget

- **`dummy_hcd`** — a virtual UDC *and* HCD pair: a loopback USB bus entirely in
  software, for developing and testing gadgets with no hardware. Plug a gadget
  into `dummy_hcd` and the same machine enumerates it as if it were external.
- **`raw-gadget`** — exposes the UDC to user space so a program crafts **arbitrary**
  device behaviour byte for byte. This is the foundation of the **syzkaller USB
  fuzzer** (which pairs raw-gadget with dummy_hcd to fuzz the host stack) and of
  Linux **Facedancer** backends. It is also the cleanest way to reproduce a
  malicious-device CVE in a lab (Part V).

## 14.3 USB/IP — USB over a network

**USB/IP** (`usbip`, kernel `vhci-hcd` + `usbip-host`) tunnels a USB device over
TCP/IP: a server exports a local device, a client attaches it as if local.

```
# server: share a device
sudo modprobe usbip-host ; sudo usbipd -D
usbip list -l ; sudo usbip bind -b 1-2
# client: attach it
sudo modprobe vhci-hcd
usbip list -r SERVER ; sudo usbip attach -r SERVER -b 1-2
```

Powerful for labs and VMs — and a **security consideration**: USB/IP exposes a
device (and the client's USB stack) across the network, usually without
authentication or encryption. Restrict it to trusted networks or tunnel it.

# 15. Programming USB

Three levels, from easiest to deepest:

- **libusb / PyUSB (user space, via usbfs).** Claim an interface and do control/
  bulk/interrupt transfers with no kernel driver — the right tool for vendor
  devices, firmware tools, and prototypes.

```
# PyUSB: read a device's manufacturer string
python3 - <<'PY'
import usb.core, usb.util
d = usb.core.find(idVendor=0x046d, idProduct=0xc52b)
print(usb.util.get_string(d, d.iManufacturer))
PY
```

- **sysfs / usbfs directly.** Issue `USBDEVFS_*` ioctls on `/dev/bus/usb/...`
  (what `lsusb -v` and `usbreset` do). Low-level but dependency-free.
- **A kernel driver.** Implement `struct usb_driver` with a `.id_table`,
  `.probe()`/`.disconnect()`, and URB submission (Chapter 7). Needed when the
  device must integrate with a kernel subsystem (input, sound, net, block) rather
  than be driven by one application.

For the **gadget** side, FunctionFS lets you implement a device's function in a
user-space program against the kernel's `ffs` plumbing — the practical middle
ground between a fixed `g_*` module and a full gadget driver.

---

# Part V — Security

# 16. Threat Model, Attacks and the USB CVE Catalog

USB is a uniquely hostile interface: a device the user physically trusts
("it's just a flash drive") is enumerated **automatically, with kernel
privilege**, and gets to *describe itself* to drivers that then parse its input.
That combination — automatic, privileged, attacker-controlled input — is why USB
has a long CVE history and several whole attack classes with no CVE at all.

![Figure 16.1: notable Linux USB CVE families mapped to the stack layer they hit](diagrams/cve-map.svg)

## 16.1 The threat model

| Attacker capability | Needs | Example |
|---|---|---|
| **Masquerade** (lie about class) | plug in | BadUSB: a "drive" that is a keyboard |
| **Trigger a driver bug** | plug in | malicious storage → `scsi_cdl_enable` OOB (USB2Shell) |
| **Inject input** | plug in | HID keystroke injection (Rubber Ducky) |
| **Exfiltrate / infect data** | user mounts it | autorun-style payloads, infected documents |
| **DMA** | USB4/Thunderbolt port | Thunderspy: read/write RAM via PCIe tunnel |
| **Physical destruction** | plug in | "USB Killer" high-voltage surge |
| **Anti-forensic trigger** | remove a device | (defender's) usbkill |

The common denominator: **enumeration happens before any user decision**. The
defences in Chapters 17–18 all work by inserting a decision point.

## 16.2 Attack classes without a CVE

- **BadUSB (2014).** A device's controller firmware is reprogrammed to present a
  different, malicious interface — most often a **HID keyboard** that types
  commands at machine speed. No software bug is exploited; the *trust model* (any
  keyboard is trusted input) is abused. File-scanning a BadUSB device finds
  nothing — the payload is in firmware, not files.

![Figure 16.2: BadUSB / HID injection — a flash drive that is really a keyboard](diagrams/seq-badusb.svg)

- **HID injection tools** — USB Rubber Ducky, Bash Bunny, Digispark, and any
  Facedancer/raw-gadget board implement the BadUSB keyboard idea.
- **Juice jacking / malicious chargers** — a charging port that also carries data
  (Chapter 5). Defence: charge-only cables / data blockers.
- **DMA attacks (Thunderspy and kin)** — over Thunderbolt/USB4, a malicious device
  DMAs into RAM. Defence: IOMMU + Thunderbolt security levels (Chapter 17).

## 16.3 The kernel-bug CVE catalog (USB2Shell-style)

Each entry below follows the same shape as the USB2Shell report (Chapter 19):
what it is, the trigger, affected/fixed, and the mitigation. **Patching the
kernel is the only complete fix**; blocking the relevant class driver closes the
trigger path, and USB authorization closes *all* of them.

**CVE-2026-98232 — "USB2Shell" (SCSI / storage).**
*Mechanism:* an out-of-bounds read/write on the kernel stack in
`scsi_cdl_enable()` (`drivers/scsi/scsi.c`), reached when `usb-storage`/`uas`
automatically probes **Command Duration Limits** on a malicious USB mass-storage
device. *Trigger:* plug in. *Fixed:* 6.6.158, 6.12.112, 6.18.54, 7.2.8, 7.3+.
*Mitigate:* patch; block `usb-storage`/`uas`; USB authorization. (Full case study
in Chapter 19.)

**CVE-2016-2384 — snd-usb-audio double free.**
*Mechanism:* a crafted USB audio device with an invalid descriptor triggers a
double-free in `snd-usb-audio` during probe → memory corruption / potential code
execution. *Trigger:* plug in. *Driver:* `snd-usb-audio`. *Fixed:* mainline/stable
2016. *Mitigate:* patch; blacklist `snd-usb-audio` where USB audio is unused;
authorization.

**CVE-2017-16535 — usbcore BOS descriptor OOB.**
*Mechanism:* out-of-bounds read in `usb_get_bos_descriptor()` parsing a crafted
BOS descriptor during enumeration — one of the large batch of **syzkaller**-found
`usbcore`/class bugs in 2017. *Trigger:* plug in (hits `usbcore` itself, always
present). *Fixed:* 2017 stable. *Mitigate:* patch; authorization (there is no
class driver to blacklist — the bug is in the core).

**CVE-2019-19523 … CVE-2019-19537 — the "15 USB driver bugs".**
*Mechanism:* Andrey Konovalov's batch of use-after-free / out-of-bounds bugs
across many USB **class drivers** (sound, HID, serial, etc.), e.g.
**CVE-2019-19532** — an out-of-bounds write in the **HID** drivers reachable from
a malicious HID device. *Trigger:* plug in. *Fixed:* 2019 stable. *Mitigate:*
patch; blacklist the unused class drivers; authorization.

**CVE-2023-52886 — read_descriptors race (OOB read).**
*Mechanism:* a race between sysfs `read_descriptors()` and `hub_port_init()`
overwriting `udev->descriptor` yields an out-of-bounds read. *Trigger:* a device
that re-initialises while descriptors are read. *Fixed:* 2023 stable (stop
overwriting the field). *Mitigate:* patch.

**CVE-2026-63898 — mct_u232 serial buffer overflow.**
*Mechanism:* the `mct_u232` USB-serial driver trusts a device-reported endpoint
max-packet size; a malicious device reporting a small value drives a transfer
past a buffer → slab corruption. *Trigger:* plug in. *Driver:* `mct_u232`.
*Fixed:* stable update. *Mitigate:* patch; blacklist `mct_u232` (obscure legacy
adapter); authorization.

**The pattern.** Almost every entry is **"plug in → a driver parses
attacker-controlled descriptors/data → memory corruption."** Continuous fuzzing
(syzkaller + raw-gadget, Chapter 14) keeps finding them, which is why the durable
defences are structural (authorization, class-driver reduction, a patched kernel),
not per-CVE.

## 16.4 A trigger-surface survey script

This read-only script maps which class drivers are loaded (hence which CVE
families are reachable on *this* host) and whether an authorization control is in
place. It does not test for the bugs — it shows the attack surface:

<!-- include-code: bash ../examples/security/usb-cve-check.sh -->

# 17. Securing USB on a Workstation

This chapter is the practical hardening guide: the techniques to **best manage
USB ports on a secured workstation**, layered so an attacker must defeat several.

![Figure 17.1: defense in depth against malicious USB devices](diagrams/security-layers.svg)

## 17.1 Device authorization (the core control)

The kernel can refuse to enumerate a device at all. Each device and host
controller has an `authorized` / `authorized_default` attribute:

```
# deny all new devices by default on every controller (keep already-attached ones):
for h in /sys/bus/usb/devices/usb*; do echo 0 | sudo tee "$h/authorized_default"; done
# persist from early boot (before userspace) via the kernel command line:
#   usbcore.authorized_default=0        # deny all
#   usbcore.authorized_default=2        # deny only removable (internal allowed)
# then authorize a specific device on demand:
echo 1 | sudo tee /sys/bus/usb/devices/1-2/authorized
```

Setting `authorized=0` means the device's descriptors are **not even read** and no
driver binds — closing every plug-in-triggered CVE of Chapter 16 at once.

## 17.2 USBGuard (policy-driven allow-listing)

**USBGuard** is the production tool for authorization: a daemon that applies a
rule set (allow/block/reject by VID:PID, serial, port, interface class, hash) and
can prompt or default-deny.

![Figure 17.2: how an inserted device is accepted or rejected](diagrams/authorization.svg)

```
sudo apt install usbguard
sudo usbguard generate-policy > /etc/usbguard/rules.conf   # baseline from current devices
sudo systemctl enable --now usbguard
usbguard list-devices                       # live state
usbguard allow-device <id>                  # one-off allow
# example rules.conf lines:
#   allow id 1050:0407 serial "0001234"      # this YubiKey
#   block with-interface 03:00:00            # block all HID (BadUSB)
#   reject with-interface { 08:*:* 03:*:* }  # reject storage+HID combos
```

Policy tips: **default-deny**, allow only enrolled devices by serial, and
`block`/`reject` the `with-interface` classes you never use (HID keyboards on a
server, mass storage on a kiosk).

## 17.3 Class-driver reduction

If a machine never uses USB storage, audio, or serial, do not ship the driver:

```
# /etc/modprobe.d/usb-hardening.conf
install usb_storage /bin/true     # refuse to load usb-storage (and uas)
install uas         /bin/true
blacklist snd_usb_audio
blacklist mct_u232
# require signed modules so an attacker can't just load them (with Secure Boot):
#   module.sig_enforce=1
```

This closes the *trigger path* for the matching CVE family even on an unpatched
kernel (Chapter 16).

## 17.4 udev policy

udev rules (Chapter 12) express finer policy: deny new HID keyboards while locked,
auto-mount known keys read-only+noexec, audit-log every device, lock the screen on
change. They complement USBGuard (which decides *authorization*) by governing
*what happens after* a device is allowed.

## 17.5 DMA defence for USB4 / Thunderbolt

Type-C/USB4 can tunnel PCIe, so a malicious dock can DMA into RAM (Chapter 8):

```
boltctl list                                   # enrolled Thunderbolt devices
# security level is set in firmware/BIOS: 'user' or 'secure' (not 'none'/'dponly-bypass')
cat /sys/bus/thunderbolt/devices/domain0/security   # user | secure | ...
# keep the IOMMU on (confines device DMA):
#   intel_iommu=on   (or amd_iommu=on)   on the kernel command line
```

Combine with kernel **lockdown** (ties into Secure Boot; restricts even root from
DMA-adjacent interfaces) where the platform supports it.

## 17.6 Firmware, physical and monitoring

- **BIOS/UEFI:** disable unused USB ports or set them to "no boot"; set a BIOS
  password so settings can't be changed; disable USB boot on locked-down machines.
- **Physical:** port blockers / epoxy on kiosks; lock the chassis; a cable lock.
- **Monitoring:** log every device via a udev `RUN+=` to the journal (Chapter 12);
  alert on new HID or storage; audit with `auditd` rules on USB uevents; review
  with the recon script (Chapter 10).
- **Encryption + response:** full-disk encryption so a stolen machine/exfiltrated
  disk is useless; an anti-removal kill-switch (usbkill, Chapter 20) for
  high-threat settings.

## 17.7 A workstation hardening checklist

- [ ] `usbcore.authorized_default=0` (or `=2`) + USBGuard default-deny allow-list.
- [ ] Blacklist/`install .../bin/true` the class drivers you don't use
      (storage, audio, serial).
- [ ] Keep the **kernel patched** (the USB/class-driver CVEs of Chapter 16).
- [ ] IOMMU on; Thunderbolt security level `user`/`secure`; lockdown where possible.
- [ ] udev: log every device; deny new HID while locked; mount removable
      `ro,noexec,nosuid,nodev`.
- [ ] BIOS: USB boot off, settings password, unused ports disabled.
- [ ] Full-disk encryption; screen-lock on insert/remove for high-threat users.
- [ ] Never plug untrusted media into the daily machine — scan it first
      (Chapter 18).

# 18. Scanning an External USB Key Before Use

A found or untrusted USB key must be treated as hostile at **two** levels: the
*files* on it (malware) and the *device itself* (BadUSB firmware). File scanning
addresses only the first; the workflow below addresses both.

![Figure 18.1: scanning an untrusted USB key before use (quarantine workflow)](diagrams/seq-usb-scan.svg)

## 18.1 Golden rules

1. **Never plug it into the daily machine.** Use an **isolated, disposable
   environment** — an air-gapped laptop, a live USB session, or a throwaway VM
   with USB passthrough. A kernel-level USB CVE (Chapter 16) or BadUSB can
   compromise the host *on insertion*, before any file is opened.
2. **Disable auto-mount and autorun** first, so insertion does nothing automatic.
3. **Mount read-only and inert**, enumerate, then scan, then copy out only vetted
   files — never execute from the key.

## 18.2 Disable auto-mount, then mount safely

```
# GNOME: stop automount for the session
gsettings set org.gnome.desktop.media-handling automount false
gsettings set org.gnome.desktop.media-handling autorun-never true
# identify it WITHOUT mounting:
lsblk -f                                  # filesystems, labels -- note /dev/sdX
sudo blkid /dev/sdb1
# mount strictly read-only and inert:
sudo mkdir -p /mnt/usbscan
sudo mount -o ro,noexec,nosuid,nodev /dev/sdb1 /mnt/usbscan
```

## 18.3 Inspect the structure

```
# hidden or extra partitions (a "16 GB" key exposing a tiny second partition is a red flag):
sudo fdisk -l /dev/sdb ; lsblk /dev/sdb
# filesystem integrity, read-only check:
sudo fsck -n /dev/sdb1
# survey file types; autorun/shortcut/script lures are the classic infection vectors:
find /mnt/usbscan -type f -printf '%s\t%p\n' | sort -n | tail
find /mnt/usbscan -iname 'autorun.inf' -o -iname '*.lnk' -o -iname '*.desktop' \
     -o -iname '*.scr' -o -iname '*.vbs' -o -iname '*.js'
file -r /mnt/usbscan/*                     # true file types, not extensions
```

## 18.4 Scan for malware

```
# ClamAV (update signatures first):
sudo freshclam
clamscan -r -i --detect-pua=yes /mnt/usbscan
# YARA with a ruleset, for targeted / custom detection:
yara -r rules/malware.yar /mnt/usbscan
# optional: submit unknown samples to a sandbox / multi-engine service
# (respect data-sensitivity policy before uploading anything)
```

## 18.5 One-way sanitisation: CIRCLean

For documents from a genuinely untrusted key, **CIRCLean** (the "USB sanitiser",
a Raspberry Pi appliance) reads the hostile key and writes **converted, cleaned
copies** to a *second, trusted* key — the human never plugs the original into a
real workstation. It converts risky formats (office docs, PDFs) to safer ones.
This is the strongest practical answer for "I must get the files but trust
nothing."

## 18.6 What scanning cannot catch

File scanning does **not** detect **BadUSB** (malicious firmware presenting a
keyboard/NIC) or a key engineered to trigger a kernel CVE on enumeration — those
live below the filesystem. Defences for *those* are the device-level controls of
Chapter 17 (authorization, USBGuard `block with-interface 03:*:*`, class-driver
reduction) applied on the scanning machine too. **Treat the key as a device, not
just a disk.**

## 18.7 Procedure summary

1. Isolated/disposable machine, auto-mount and autorun off.
2. Identify with `lsblk -f`/`blkid` (don't mount yet).
3. Mount `ro,noexec,nosuid,nodev`.
4. Check partitions (`fdisk -l`, `lsblk`) and filesystem (`fsck -n`).
5. Survey files (`file`, `find` for autorun/scripts).
6. Scan (`clamscan`, YARA).
7. Copy out only vetted files; prefer **CIRCLean** for untrusted documents.
8. Remember BadUSB — keep Chapter 17's device controls active on the scanner.

# 19. Case Study: USB2Shell (CVE-2026-98232)

USB2Shell is the clearest recent example of the "plug-in → kernel memory
corruption" class, and a companion defensive project (`usb2shell`) ships a full
report and audit script.

## 19.1 What it is

An **out-of-bounds read/write on the kernel stack** in **`scsi_cdl_enable()`**
(`drivers/scsi/scsi.c`), triggered by plugging in a **malicious USB mass-storage
device**. When `usb-storage`/`uas` attaches the device, the SCSI core probes
**Command Duration Limits (CDL)** automatically; a crafted device response drives
the access past a stack buffer.

![Figure 19.1: USB2Shell — malicious storage triggers a kernel OOB in scsi_cdl_enable()](diagrams/seq-usb2shell.svg)

## 19.2 Why it matters

- **Trigger = insertion.** No user action beyond plugging in; the SCSI/CDL probe
  is automatic.
- **Kernel-privileged.** Corruption in kernel context → crash (DoS) or potential
  code execution.
- **Broad reach.** Any system that auto-attaches USB storage on a vulnerable
  kernel: workstations, servers with exposed ports, kiosks, and some Android.

## 19.3 Affected and fixed

Fixed upstream in **6.6.158, 6.12.112, 6.18.54, 7.2.8, and 7.3+**; end-of-life
branches (6.5, 6.7–6.11, 6.13–6.17, 7.0, 7.1) remain vulnerable. Distributions
backport into their own kernel packages — check the changelog, not just the
upstream number. A fixed kernel only protects **after reboot** onto it.

## 19.4 Checking exposure

The sibling project's `usb2shell-audit.sh` is the full audit (version, distro
changelog, driver availability, authorization policy, pending reboot). A compact
companion, included here, gives a quick verdict and shows the trigger/mitigation
state:

<!-- include-code: bash ../examples/security/usb2shell-check.sh -->

## 19.5 Fix and mitigate

1. **Patch** to a fixed kernel and reboot (the only complete fix).
2. **Close the trigger path** meanwhile: `install usb_storage /bin/true` and
   `install uas /bin/true` where USB storage is not needed.
3. **Deny devices**: `usbcore.authorized_default=0` / USBGuard — a vulnerable
   kernel is not reachable if the device is never enumerated.
4. **Detect**: log USB storage attachments (`dmesg`/udev), watch for SCSI devices
   reporting odd vendors, and alert on plug-ins outside working hours.

# 20. usbkill — Anti-Forensic Kill-Switch

**usbkill** (github.com/hephaest0s/usbkill) flips the USB threat model around: it
is a *defensive* tool that **reacts to a USB change by shutting the machine down**,
to protect an unattended or at-risk computer from physical seizure or tampering.

## 20.1 The idea

usbkill snapshots the connected USB devices and polls (default every 250 ms). If
the set changes — a device **removed** (e.g. a key tethered to your wrist is
yanked as the laptop is grabbed) or **added** (a forensic capture device,
a "mouse jiggler") — it runs configured commands and powers off. Combined with
**full-disk encryption**, pulling the plug means the data is unrecoverable.

Features (per its README): Linux/BSD/macOS, custom pre-shutdown commands, a USB
**allow-list**, adjustable interval, optional **RAM/swap wipe** and secure file
deletion (via `secure-delete`), and a "melt" mode that removes the program.
Its one hard dependency for the destructive extras is `secure-delete`.

## 20.2 Caveats

- **Pointless without disk encryption** — shutdown protects nothing if the disk
  is readable; the README stresses this.
- **Destructive by design** — a false trigger wipes/shuts down; test the
  allow-list and interval first.
- **Not a kernel control** — it is a user-space poller; a sufficiently fast
  attacker, or one who freezes the poller, can still win. Pair it with the
  Chapter 17 controls.

## 20.3 A safe, minimal re-implementation

To understand the mechanism without the destructive parts, the example below is a
minimal watcher: it snapshots USB devices, polls, and on an un-allow-listed change
**logs and optionally locks the session** — no shutdown, no wipe. It is a teaching
tool and a safe starting point you can extend:

<!-- include-code: python ../examples/security/usbkill-mini.py -->

Run it with `--lock` to lock the session on any USB change, `--allow` to
ignore known devices, and `--once` to print the current snapshot. For real
anti-seizure protection use the upstream usbkill with full-disk encryption and a
tested configuration.

# 21. A Catalog of Useful USB Projects

The USB-on-Linux ecosystem, grouped by purpose. (Inclusion is informational;
offensive tools are for authorized testing only.)

| Project | Purpose |
|---|---|
| **usbutils** (`lsusb`, `usb-devices`, `lsusb.py`) | enumeration and descriptor inspection |
| **usbview** | graphical device-tree viewer |
| **usbtop** | per-device USB bandwidth monitor |
| **usbguard** | device-authorization policy daemon (allow-listing) |
| **udisks2 / udiskie** | mounting and desktop media handling |
| **usbip** | USB over IP (export/attach devices across a network) |
| **libusb / PyUSB / libusb1** | user-space USB programming |
| **sg3_utils** | SCSI/UAS command tooling for USB storage |
| **USB2Shell** (`usb2shell`) | CVE-2026-98232 report + read-only exposure audit |
| **usbkill** | anti-forensic kill-switch (+ silk-guardian, the driver-based cousin) |
| **CIRCLean** | one-way USB document sanitiser (Raspberry Pi appliance) |
| **Cynthion / LUNA / Packetry / ViewSB** | open USB analyzer + MITM/emulation + capture GUIs |
| **OpenVizsla** | open FPGA USB analyzer |
| **Facedancer / GreatFET** | USB device emulation and MITM frameworks |
| **Raw Gadget + dummy_hcd** | kernel interfaces for device emulation and host-stack fuzzing |
| **syzkaller (USB fuzzer)** | continuous fuzzing of the kernel USB stack |
| **usbrply** | replay a usbmon/Wireshark capture as code |
| **umap2** | USB host security assessment via device emulation |
| **g_* / configfs / FunctionFS** | the Linux gadget (device-role) framework |
| **USB Rubber Ducky / Bash Bunny / Digispark** | HID-injection (BadUSB) hardware — offensive, authorized use only |

For capture and tracing specifically, the layered toolset is: **usbmon +
Wireshark/tshark** (transfers), **ftrace** (kernel path), **eBPF/bpftrace**
(programmable), and a **hardware analyzer** (the wire) — see Chapter 13.

---

# Part VI — Reference

# 22. Timeline

![Figure 22.1: USB specifications, the Linux stack, and landmark security events](diagrams/usb-timeline.svg)

The timeline of Figure 1.1 / 22.1, as a table, with the security events that
punctuate it:

| Year | Specification / Linux | Security |
|---|---|---|
| 1996 | USB 1.0 (1.5/12 Mb/s); UHCI/OHCI | — |
| 2000 | USB 2.0 (480 Mb/s), EHCI; Linux 2.4 usbcore | — |
| 2008 | USB 3.0 (5 Gb/s), xHCI | — |
| 2009 | Linux xhci-hcd; usbmon matures | — |
| 2013 | USB 3.1; configfs gadgets | — |
| 2014 | USB Type-C; Power Delivery | **BadUSB** disclosed |
| 2016 | — | **CVE-2016-2384** (snd-usb-audio); **USBGuard** released |
| 2017 | USB 3.2 | syzkaller USB fuzzing; **CVE-2017-16535** + batch |
| 2019 | USB4 (40 Gb/s) | **CVE-2019-19523…19537**; Thunderspy research |
| 2021 | raw-gadget/dummy_hcd standard for fuzzing | — |
| 2022 | USB4 v2.0 (80 Gb/s); Cynthion/Packetry | — |
| 2023 | — | **CVE-2023-52886** (read_descriptors race) |
| 2026 | — | **CVE-2026-98232** USB2Shell; **CVE-2026-63898** (mct_u232) |

# 23. Reference Tables

## 23.1 Command cheat-sheet

```
# enumerate / inventory
lsusb ; lsusb -t ; lsusb -v -d VID:PID ; usb-devices ; lsusb.py
# investigate
udevadm info -a -n /dev/NODE ; usbhid-dump ; sg_inq /dev/sdX ; lsblk -f
# watch live
udevadm monitor --udev --property ; dmesg -w ; journalctl -kf ; usbtop
# capture / trace
sudo modprobe usbmon ; sudo tshark -i usbmonN
sudo cat /sys/kernel/debug/usb/usbmon/Nu
sudo bpftrace -e 'kprobe:usb_submit_urb { @[arg0]=count(); }'
# control / secure
echo 0 | sudo tee /sys/bus/usb/devices/usbN/authorized_default
usbguard list-devices ; usbguard allow-device ID
# reset / power
usbreset /dev/bus/usb/BBB/DDD
echo on | sudo tee /sys/bus/usb/devices/X/power/control
```

## 23.2 Transfer types and class codes

| Transfer | `usb.transfer_type` | Use |
|---|---|---|
| Control | 0x02 | enumeration, class requests |
| Isochronous | 0x00 | audio, video |
| Interrupt | 0x01 | HID |
| Bulk | 0x03 | storage, serial, net |

| Class | Hex | Driver |
|---|---|---|
| Audio | 01 | snd-usb-audio |
| CDC | 02 | cdc-acm/cdc_ether |
| HID | 03 | usbhid |
| Mass Storage | 08 | usb-storage/uas |
| Hub | 09 | hub |
| Video | 0e | uvcvideo |
| Vendor | ff | libusb / vendor |

## 23.3 Power tiers

| Standard | V | Max A | Max W |
|---|---|---|---|
| USB 2.0 | 5 | 0.5 | 2.5 |
| USB 3.x | 5 | 0.9 | 4.5 |
| BC1.2 | 5 | 1.5 | 7.5 |
| Type-C current | 5 | 1.5 / 3 | 7.5 / 15 |
| USB PD 3.0 | ≤20 | 5 | 100 |
| USB PD 3.1 EPR | ≤48 | 5 | 240 |

## 23.4 udev key quick-reference

| Key | Match |
|---|---|
| `SUBSYSTEM` / `SUBSYSTEMS` | this device / any parent subsystem (`usb`, `block`, `tty`, `net`) |
| `ATTR{f}` / `ATTRS{f}` | this device / any-parent sysfs attribute (`idVendor`, `serial`, `bDeviceClass`) |
| `KERNEL` / `KERNELS` | this / any-parent kernel name |
| `DRIVER` / `DRIVERS` | this / any-parent bound driver |
| `ENV{k}` | a device property (`ID_BUS`, `ID_USB_INTERFACES`, `DEVTYPE`) |
| `ACTION` | `add`, `remove`, `change`, `bind` |
| assign: `NAME` `SYMLINK+=` `OWNER` `GROUP` `MODE` `TAG+=` `ENV{}=` `RUN+=` `GOTO`/`LABEL` `OPTIONS` | |

## 23.5 USB CVE table

| CVE | Area | Fixed |
|---|---|---|
| CVE-2026-98232 (USB2Shell) | SCSI `scsi_cdl_enable` (storage) | 6.6.158 / 6.12.112 / 6.18.54 / 7.2.8 / 7.3+ |
| CVE-2026-63898 | `mct_u232` serial overflow | stable update |
| CVE-2023-52886 | `read_descriptors` race (usbcore) | 2023 stable |
| CVE-2019-19523…19537 | 15 class-driver bugs (incl. HID CVE-2019-19532) | 2019 stable |
| CVE-2017-16535 | BOS descriptor OOB (usbcore) | 2017 stable |
| CVE-2016-2384 | snd-usb-audio double free | 2016 stable |
| BadUSB (no CVE) | firmware masquerade / HID injection | authorization, not a patch |

## 23.6 Relevant kernel config and command line

```
CONFIG_USB, CONFIG_USB_XHCI_HCD, CONFIG_USB_EHCI_HCD
CONFIG_USB_STORAGE, CONFIG_USB_UAS, CONFIG_USB_HID
CONFIG_USB_GADGET, CONFIG_USB_RAW_GADGET, CONFIG_USB_DUMMY_HCD
CONFIG_USB_MON        # usbmon
# command line hardening:
usbcore.authorized_default=0        # or =2 (internal only)
module.sig_enforce=1                # with Secure Boot
intel_iommu=on                      # or amd_iommu=on (DMA confinement)
```

# 24. Glossary

| Term | Definition |
|---|---|
| **BadUSB** | attack class: a device reprogrammed to present a malicious interface (usually a HID keyboard) |
| **BOS** | Binary device Object Store descriptor (SuperSpeed capabilities) |
| **CC** | Configuration Channel pins on Type-C (role, orientation, PD) |
| **CDL** | Command Duration Limits (SCSI feature); the trigger of USB2Shell |
| **Composite device** | one device exposing several interfaces/drivers at once |
| **Descriptor** | self-describing data a device reports (device/config/interface/endpoint/string) |
| **DRD / OTG** | Dual-Role Device / On-The-Go: a port that can be host or device |
| **Endpoint** | a unidirectional data sink/source on a device; ep0 is control |
| **EHCI/OHCI/UHCI/xHCI** | USB host-controller interfaces (2.0 / 1.1 / 1.1 / all speeds) |
| **Gadget** | Linux device-role framework (Linux *as* a USB device) |
| **HCD** | Host Controller Driver |
| **HID** | Human Interface Device class (keyboards, mice) |
| **IOMMU** | I/O memory management unit; confines device DMA |
| **PD** | USB Power Delivery (up to 240 W over CC) |
| **PHY** | physical-layer transceiver (UTMI/ULPI/PIPE) |
| **raw-gadget** | kernel interface for arbitrary device emulation / fuzzing |
| **TT** | Transaction Translator in a hub (LS/FS under HS) |
| **UAS** | USB Attached SCSI (fast storage transport) |
| **UDC** | USB Device Controller (the device-side controller) |
| **URB** | USB Request Block — the kernel's unit of USB I/O |
| **usbfs** | the `/dev/bus/usb` character interface for user-space drivers |
| **usbmon** | the kernel USB traffic-capture facility |
| **VID:PID** | Vendor ID : Product ID — a device's identity |

# 25. Bibliography and References

**Specifications**

- USB Implementers Forum — USB 2.0, USB 3.2, USB4, Type-C and Power Delivery
  specifications: `https://www.usb.org/documents`
- USB Device Class specifications (HID, Mass Storage, Audio, CDC, Video): USB-IF.

**Linux kernel documentation**

- `Documentation/usb/` in the kernel tree (usbmon, gadget, authorization,
  raw-gadget, power management).
- `Documentation/driver-api/usb/` — the USB driver API.
- man pages: `lsusb(8)`, `usb-devices(8)`, `udev(7)`, `udevadm(8)`,
  `usbguard(1)`, `usbguard-rules.conf(5)`, `usbip(8)`.

**Tools and projects**

- usbutils: `https://github.com/gregkh/usbutils`
- USBGuard: `https://usbguard.github.io`
- usbkill (Hephaestos): `https://github.com/hephaest0s/usbkill`
- CIRCLean (CIRCL): `https://www.circl.lu/projects/CIRCLean/`
- Great Scott Gadgets — Cynthion, LUNA, Facedancer, GreatFET:
  `https://greatscottgadgets.com`
- syzkaller USB fuzzing & found bugs:
  `https://github.com/google/syzkaller/blob/master/docs/linux/found_bugs_usb.md`
- Andrey Konovalov, USB fuzzing / `xairy/usb-hacking`:
  `https://github.com/xairy/usb-hacking`
- usbrply: `https://github.com/JohnDMcMaster/usbrply`

**Security advisories and vulnerability data**

- NVD: `https://nvd.nist.gov` — CVE-2016-2384, CVE-2017-16535,
  CVE-2019-19523…19537, CVE-2023-52886, CVE-2026-63898, CVE-2026-98232.
- CISA KEV catalog; your distribution's security tracker (Debian, Ubuntu, Red
  Hat, SUSE).
- USB2Shell (CVE-2026-98232) technical report and audit — the `usb2shell`
  companion project (linuxmaine.org).
- BadUSB — Nohl & Lell, "BadUSB — On Accessories that Turn Evil", Black Hat 2014.
- Thunderspy (DMA over Thunderbolt) — Björn Ruytenberg, 2020:
  `https://thunderspy.io`.

*End of reference.*
