---
title: "The Linux USB Stack"
subtitle: "Architecture, drivers, gadgets, libusb, reverse engineering, forensics and security — a reference and a two-day course"
date: December 2026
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

**A reference and a course.** This edition adds a complete project, taught in two days
with six labs (Part VII). An undocumented USB device is analysed from its traffic, driven
with **libusb**, then with a **kernel driver**, and rebuilt as a **kernel gadget**. No
hardware is needed: both ends of the cable run in a virtual machine. All the code is in
`examples/`, and Section 29.4 lists what was tested and what was not.

**How it is organised.**

- **Part I** — the bus and protocol: history, topology, transfers, descriptors,
  enumeration, power.
- **Part II** — the Linux kernel USB stack and its drivers in depth; URBs; how to
  choose a driver.
- **Part III** — the tools: enumeration and investigation from user space, udev, traffic
  capture, and the reverse-engineering toolbox (Wireshark, tshark, dissectors, scripts).
- **Part IV** — the device side (configfs, FunctionFS, kernel functions) and the libusb API.
- **Part V** — the project: from an unknown device to a kernel driver and a gadget.
- **Part VI** — security: threat model, CVE catalog, countermeasures, USBGuard, the
  USB2Shell case study, usbkill, useful projects, and **USB forensics**.
- **Part VII** — the course: schedule, lab bench, and the six labs.
- **Part VIII** — reference: cheat-sheets, tables, glossary, links.
- **Appendix A** — the main listings.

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
  **DMA path** and therefore a serious security surface (Part VI); Linux gates it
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
(Chapter 13).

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
means "see the interfaces"). Section 3.8 gives the complete classification.

## 3.5 Packet sizes and polling intervals

A transfer is cut into packets of at most `wMaxPacketSize` bytes. The limit
depends on the transfer type and on the speed:

| Transfer | Full Speed | High Speed | SuperSpeed |
|---|---|---|---|
| Control | 8, 16, 32 or 64 | 64 | 512 |
| Interrupt | up to 64 | up to 1024 | up to 1024 |
| Bulk | 8, 16, 32 or 64 | 512 | 1024 |
| Isochronous | up to 1023 | up to 1024 | up to 1024 |

A packet shorter than `wMaxPacketSize` ends the transfer. When the data happens
to be an exact multiple of the packet size, the receiver cannot see the end
unless the sender adds a **zero-length packet** (ZLP). Whether it does is decided
by the protocol, not by USB itself: this is a classic source of transfers that
"hang one time out of 512".

`bInterval` tells the host how often to poll an interrupt or isochronous
endpoint, and **its unit changes with the speed**:

| Speed | Meaning of `bInterval` for an interrupt endpoint | Example |
|---|---|---|
| Low, Full | a number of 1 ms frames, 1 to 255 | 10 → 10 ms |
| High, Super | an exponent: 2^(bInterval−1) × 125 µs, 1 to 16 | 7 → 64 × 125 µs = 8 ms |

A device that copies its Full-Speed value into its High-Speed descriptor is
polled at the wrong rate: 10 means 10 ms in one case and 64 ms in the other.

**"Interrupt" is a misleading name.** The device never interrupts anything. The
host polls the endpoint at the agreed interval, and the device answers with data
or with NAK. The host decides everything that happens on the bus.

## 3.6 Reading `bmRequestType`

The first byte of a SETUP packet says who is speaking to whom. It is worth being
able to decode it by eye, because every trace starts with it:

| Bits | Field | Values |
|---|---|---|
| 7 | direction of the data stage | 0 = host to device (OUT), 1 = device to host (IN) |
| 6–5 | type | 0 standard, 1 class, 2 vendor |
| 4–0 | recipient | 0 device, 1 interface, 2 endpoint, 3 other |

The values met in this book:

| Byte | Reading |
|---|---|
| `80` | IN, standard, device: `GET_DESCRIPTOR` |
| `00` | OUT, standard, device: `SET_ADDRESS`, `SET_CONFIGURATION` |
| `02` | OUT, standard, endpoint: `CLEAR_FEATURE(ENDPOINT_HALT)` |
| `21` / `a1` | OUT / IN, class, interface: HID `SET_REPORT`, CDC `SET_LINE_CODING`... |
| `41` / `c1` | OUT / IN, vendor, interface: the TH-1 of Part V |
| `40` / `c0` | OUT / IN, vendor, device: most vendor protocols |

For an interface recipient, the low byte of `wIndex` is the interface number; for
an endpoint recipient, it is the endpoint address.

## 3.7 What can go wrong on the bus

| Event | Meaning | Who sees it |
|---|---|---|
| **NAK** | "not ready, ask again"; normal flow control | only a hardware analyzer |
| **STALL** on ep0 | the request is refused; cleared by the next SETUP | `-EPIPE`, `LIBUSB_ERROR_PIPE` |
| **STALL** on another endpoint | the endpoint is **halted** until `CLEAR_FEATURE` | the same codes, on every transfer until cleared |
| **CRC, timeout, bit stuffing** | electrical or firmware fault; the controller retries three times | `-EPROTO`, `-EILSEQ`, `-ETIME` |
| **Babble** | the device sent more than it was asked for | `-EOVERFLOW` |
| **Short packet** | less data than requested; legal | `0` with `actual_length` < length, or `-EREMOTEIO` if the driver asked for an error |

The distinction that matters most in a driver is the one between the two STALLs.
On endpoint 0 it is an answer like any other. On a bulk or interrupt endpoint it
is a state: retrying without clearing it fails for ever.

## 3.8 Classifying USB devices

"What kind of device is this?" has several answers, because devices are classified along
independent axes: by **class** (what it does), by **structure** (how many functions), by **speed**, by
**role**, and by **power**. A headset is, all at once, an audio + HID composite device, Full Speed,
peripheral only, bus-powered.

### Where the class is declared

Three bytes, always read together: **class, subclass, protocol**. They exist at two levels:

| `bDeviceClass` in the device descriptor | Meaning |
|---|---|
| `00` | look at each interface: the normal case |
| `ef/02/01` | several functions, grouped by Interface Association Descriptors (IAD) |
| `09` | a hub: the whole device is of this class |
| `02`, `dc`, `11` | communications, diagnostic, billboard: allowed at device level |
| `ff` | vendor-specific as a whole |

Linux chooses drivers from the **interface** class. Some classes may only appear at one level: HID,
mass storage, audio and video are always declared by an interface, never by the device.

### The base classes

| Class | Name | Level | Linux driver | Appears as |
|---|---|---|---|---|
| `01` | Audio | interface | `snd-usb-audio` | ALSA card |
| `02` | Communications (CDC control) | both | `cdc_acm`, `cdc_ether`, `cdc_ncm`, `cdc_mbim`, `cdc_eem` | `ttyACM*`, network, WWAN |
| `03` | Human Interface Device (HID) | interface | `usbhid` + `hid-*` | input, `hidraw*` |
| `05` | Physical (force feedback) | interface | through HID in practice | input |
| `06` | Still image | interface | none: libgphoto2, libmtp (libusb) | user space |
| `07` | Printer | interface | `usblp`, or CUPS through libusb | `usb/lp*` |
| `08` | Mass storage | interface | `usb-storage`, `uas` | `sd*` |
| `09` | Hub | device | `hub`, in usbcore | ports |
| `0a` | CDC data | interface | with its `02` interface | |
| `0b` | Smart card (CCID) | interface | none: `pcscd` with libccid (libusb) | PC/SC |
| `0d` | Content security | interface | none | |
| `0e` | Video (UVC) | interface | `uvcvideo` | `video*` |
| `0f` | Personal healthcare | interface | none: libusb | user space |
| `10` | Audio/video | interface | none | |
| `11` | Billboard | device | none needed: explains why a Type-C alternate mode failed | |
| `12` | Type-C bridge | interface | none in general | |
| `14` | MCTP over USB (server management) | interface | `mctp-usb` | network (MCTP) |
| `dc` | Diagnostic | both | specific drivers | |
| `e0` | Wireless controller | interface | `btusb` for Bluetooth, `rndis_host` for RNDIS | `hci*`, network |
| `ef` | Miscellaneous | both | IAD marker, and assorted protocols | |
| `fe` | Application specific | interface | `usbtmc` for measurement; `dfu-util` for DFU | `usbtmc*`, user space |
| `ff` | Vendor specific | both | a dedicated driver, or libusb | |

### Subclass and protocol: where the detail is

The base class alone is seldom enough to know which driver will bind:

| Triplet | What it is | Consequence on Linux |
|---|---|---|
| `01/01`, `01/02`, `01/03` | audio control, streaming, MIDI | one function, several interfaces; protocol `00` UAC1, `20` UAC2, `30` UAC3 |
| `02/02/01` | CDC ACM, AT commands | `cdc_acm`, `/dev/ttyACM*` |
| `02/06` | CDC Ethernet (ECM) | `cdc_ether` |
| `02/0c/07` | Ethernet emulation (EEM) | `cdc_eem` |
| `02/0d` | NCM | `cdc_ncm`; several frames per transfer |
| `02/0e` | MBIM, 4G/5G modems | `cdc_mbim`, with ModemManager |
| `02/02/ff`, `e0/01/03`, `ef/04/01` | RNDIS, in its three disguises | `rndis_host` |
| `03/01/01` | boot-protocol keyboard | `usbhid`; usable by the firmware |
| `03/01/02` | boot-protocol mouse | `usbhid` |
| `03/00/00` | any other HID: gamepad, FIDO key, UPS, sensor | the report descriptor says which |
| `06/01/01` | PTP cameras, and MTP on many phones | libgphoto2, libmtp |
| `08/06/50` | SCSI over Bulk-Only Transport | `usb-storage` |
| `08/06/62` | SCSI over UASP | `uas`; command queues |
| `08/04/xx` | floppy disk (UFI) | `usb-storage` |
| `09/00/00`, `01`, `02`, `03` | hub: Full Speed, single TT, multiple TT, SuperSpeed | `hub` |
| `0e/01`, `0e/02` | video control, video streaming | `uvcvideo` |
| `e0/01/01` | Bluetooth adapter | `btusb` |
| `fe/01/01`, `fe/01/02` | DFU: run-time mode, update mode | `dfu-util` |
| `fe/03/00`, `fe/03/01` | USBTMC, with USB488 | `usbtmc` |
| `ff/42/01` | Android Debug Bridge | `adb`, through usbfs |

**The class says how a device talks, not what it is for.** HID carries keyboards, but also FIDO
security keys, UPS units and firmware tools that only want to avoid a driver installation. A "network
adapter" may be `02/0d` or `ff`. And a class is a **declaration by the device**, which is why BadUSB works
(Chapter 22).

### By structure

| Kind | Definition | Example |
|---|---|---|
| Single-function | one function, one or a few interfaces | a flash drive |
| **Composite** | one address, several functions, several drivers | webcam: video + audio |
| **Compound** | a hub and devices soldered behind it: **several addresses** | a keyboard with USB ports, a dock |
| Multi-configuration | several configurations, one active at a time | Ethernet adapter: vendor mode or CDC |
| Mode-switching | changes identity after a command | 4G dongle: first a CD-ROM, then a modem (`usb_modeswitch`) |

Composite and compound are often confused. `lsusb -t` shows the difference: a composite device is one line
per interface under one device number, a compound device is a hub with children. A `removable` attribute
set to `fixed` in sysfs also marks a child that cannot be unplugged.

### By speed, role and power

| Axis | Values | Where to read it |
|---|---|---|
| Speed | 1.5, 12, 480, 5000, 10000, 20000 Mb/s | `speed` in sysfs |
| Role | host only, peripheral only, dual role | `/sys/class/usb_role`, `/sys/class/typec` |
| Power | bus-powered, self-powered, requested current | `bmAttributes`, `bMaxPower` |
| Remote wake-up | yes or no | `bmAttributes` bit 5, `power/wakeup` |

`speed` is the speed **negotiated**, `bcdUSB` the version of the specification the device claims to follow.
A device that shows `bcdUSB` 2.10 or 3.20 and `speed` 480 is a SuperSpeed device on a USB 2 port or cable.

### By exposure, for a security policy

| Group | Classes | Why |
|---|---|---|
| Can inject input | `03` | acts with the user's rights, at once |
| Can redirect traffic | `02/06`, `02/0d`, `e0/01/03` | becomes a network route, possibly the default one |
| Carries files | `08`, `06` | data leaks, malware, parsers of file systems |
| Captures the environment | `01`, `0e` | microphone and camera |
| Extends the bus | `09` | hides several devices behind one plug |
| Unknown by nature | `ff`, `fe` | no public specification; firmware update |

A USBGuard policy is written with these triplets (Section 23.2). The rule that catches most malicious
devices is a **combination**: storage and keyboard in the same device.

### Reading the classification of your own machine

`examples/reverse/usbclass.py` walks sysfs and prints, for every device, its structure and the meaning of each
interface, and flags unusual combinations. In the lab VM, with the composite gadget of Section 15.4:

```
$ usbclass.py
usb1     1d6b:0002  480 Mb/s  hub, 4 port(s)  xHCI Host Controller
    if 0  09/00/00  hub                        driver hub
usb2     1d6b:0003  5000 Mb/s  hub, 4 port(s)  xHCI Host Controller
    if 0  09/00/00  hub                        driver hub
usb3     1d6b:0002  480 Mb/s  hub, 1 port(s)  Dummy host controller
    if 0  09/00/00  hub                        driver hub
3-1      1d6b:0104  480 Mb/s  composite  Console and network
    if 0  02/02/01  serial port, CDC ACM       driver cdc_acm
    if 1  0a/00/00  CDC data                   driver cdc_acm
    if 2  02/0d/00  network, CDC NCM           driver cdc_ncm
    if 3  0a/00/01  CDC data                   driver cdc_ncm
```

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
`dmesg`/`udevadm monitor` tell you which (Chapters 9–13).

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
the Thunderbolt security level at `user`/`secure` (Part VI); never plug an unknown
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
`usb_control_msg` are the natural kprobe points for eBPF tracing (Chapter 13).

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
for security policy (Part VI).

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
path CVE-2026-98232 ("USB2Shell") abuses (Part VI).

## 7.6 usbfs, usbmon and debug bricks

- **usbfs** (`/dev/bus/usb/BBB/DDD`, the old `/proc/bus/usb`) — the character
  interface that lets **user-space drivers** (libusb, PyUSB) claim an interface
  and do I/O without a kernel driver. This is how `lsusb -v`, firmware tools and
  many vendor utilities work.
- **usbmon** — the kernel's traffic-capture facility (Chapter 13): it mirrors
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
(Chapters 9–13) or to harden (Part VI).

## 7.10 The life of an URB

Section 7.2 introduced the URB. This is the full cycle that every driver follows,
and the rule that goes with each step:

![Figure 7.1: the life cycle of an URB, from allocation to the final kill](diagrams/urb-lifecycle.svg)

1. **Allocate** with `usb_alloc_urb()`, and allocate the buffer separately with
   `kmalloc()`. The controller reads and writes it by DMA: a buffer on the stack,
   or embedded in a larger structure that shares its cache lines, is a bug.
2. **Fill** with `usb_fill_control_urb()`, `usb_fill_bulk_urb()` or
   `usb_fill_int_urb()`.
3. **Submit** with `usb_submit_urb()`. The allocation flag depends on the context:
   `GFP_KERNEL` in process context, `GFP_ATOMIC` in a completion handler or under a
   spinlock, `GFP_NOIO` in `resume()`, `post_reset()` and on any path a disk may
   depend on.
4. The host controller driver executes the transfer and **gives the URB back**
   through `usb_hcd_giveback_urb()`.
5. The **completion handler** runs in atomic context. It must not sleep: no
   `mutex_lock()`, no `GFP_KERNEL`, no synchronous `usb_control_msg()`.
6. **Stop** with `usb_kill_urb()`, which cancels the URB and waits for its handler,
   or `usb_poison_urb()`, which also makes later submissions fail with `-EPERM`.
   Poisoning is the safe choice when the handler resubmits, or schedules work that
   does.

The completion handler starts by looking at `urb->status`:

| `urb->status` | Meaning | What the driver does |
|---|---|---|
| `0` | done, see `actual_length` | process, resubmit |
| `-ENOENT`, `-ECONNRESET` | cancelled by this driver (kill/poison, unlink) | return, do not resubmit |
| `-ESHUTDOWN` | device or controller gone | return, do not resubmit |
| `-EPIPE` | endpoint halted (STALL) | `usb_clear_halt()`, **from process context** |
| `-EPROTO`, `-EILSEQ`, `-ETIME` | bus error, very often an unplug in progress | retry later, never immediately |
| `-EOVERFLOW` | babble | treat the data as invalid |

The last but one line deserves an explanation. When a device is unplugged, its
transfers fail **before** the hub driver notices and calls `disconnect()`. A
handler that resubmits immediately on error therefore loops at full speed for tens
of milliseconds, in interrupt context, flooding the log. Deferring the retry with a
`delayed_work` costs nothing and removes the problem (Section 19.5).

## 7.11 Matching, dynamic identifiers and manual binding

`struct usb_device_id` can match on several levels. The usual macros, from the
most specific to the most general:

| Macro | Matches |
|---|---|
| `USB_DEVICE(vid, pid)` | one product, any interface |
| `USB_DEVICE_INTERFACE_CLASS(vid, pid, class)` | one product, only the interfaces of this class |
| `USB_DEVICE_INTERFACE_NUMBER(vid, pid, n)` | one product, interface *n* |
| `USB_VENDOR_AND_INTERFACE_INFO(vid, c, s, p)` | every product of a vendor with this interface class |
| `USB_INTERFACE_INFO(c, s, p)` | any device with this class: a class driver |

A driver for a composite device should not use the bare `USB_DEVICE()`: its
`probe()` would be called for the other interfaces too.

An existing driver can be tried on a new product **without recompiling**. `new_id`
adds an entry to its table, `bind` and `unbind` attach or detach one interface:

```
echo 1a86 55d4 | sudo tee /sys/bus/usb-serial/drivers/ch341-uart/new_id
echo 1-1:1.0   | sudo tee /sys/bus/usb/drivers/usbhid/unbind
echo 1-1:1.0   | sudo tee /sys/bus/usb/drivers/usbhid/bind
```

Note the first path: USB-serial converters have a bus of their own. `new_id` lasts
until the module is unloaded; the lasting solution is a one-line patch sent
upstream.

## 7.12 Dual-role controllers on a SoC

A PC controller is always a host. On an embedded board, the same block often plays
both roles, and the Device Tree tells the driver which one:

| Driver | Found on |
|---|---|
| `dwc3` | NXP i.MX8/9, TI K3, Rockchip, Qualcomm, AMD/Xilinx; USB 3 |
| `dwc2` | Raspberry Pi, STM32, older Rockchip; USB 2 |
| `chipidea` | NXP i.MX6/7/8M Mini, many Qualcomm; USB 2 |
| `musb` | TI AM335x (BeagleBone Black), Allwinner; USB 2 |
| `cdns3`, `cdnsp` | TI J721E/AM64x, NXP i.MX8QM; USB 3 |
| `mtu3` | MediaTek; USB 3 |

```
&usb_dwc3_0 {
	dr_mode = "otg";		/* or "host", or "peripheral" */
	usb-role-switch;		/* the role comes from the Type-C controller */
	maximum-speed = "high-speed";	/* no SuperSpeed lanes on this board */
	status = "okay";
};
```

```
cat /sys/class/udc/*/state                     # "configured", "not attached"...
cat /sys/class/usb_role/*/role                 # host, device or none
echo device | sudo tee /sys/class/usb_role/*/role
```

If `/sys/class/udc` is empty on a board, the cause is nearly always one of three:
`dr_mode = "host"`, a missing PHY driver, or a kernel without `CONFIG_USB_GADGET`.

## 7.13 Do you need to write a driver?

Before writing anything, look for the cheapest solution that works:

![Figure 7.2: choosing between an existing driver, a quirk, libusb and a new kernel driver](diagrams/driver-decision.svg)

- **The class has a driver** and the device is only unknown by its identifier: use
  `new_id`, then send the patch.
- **The device almost conforms**: `usbcore.quirks`, `usbhid.quirks`,
  `usb-storage.quirks` or `snd_usb_audio.quirk_flags` often suffice.
- **A HID device sends a faulty report descriptor or odd reports**: HID-BPF (Linux
  6.3 and later) fixes both from a small BPF program, loaded at plug time by
  `udev-hid-bpf`, without a new kernel.
- **One application uses the device**: libusb (Chapter 16).
- **Several programs, or a standard interface, are expected** (tty, network, IIO,
  hwmon...): a kernel driver (Chapter 19).

When a kernel driver is needed, a framework usually does most of the work:

| Device | Framework | What remains to be written |
|---|---|---|
| serial converter | `usbserial` | line settings, a few callbacks |
| network adapter | `usbnet` | bind, link state, framing of packets |
| input device | `hid` | a report fixup or an event mapping |
| audio interface | `snd-usb-audio` | an entry in the quirk table |
| sensor | hwmon or IIO, over plain URBs | the transfer code: the case of Part V |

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
Thunderbolt **security levels** (Chapter 23). Keep the IOMMU enabled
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
Parts III and VI. The **sysfs model** (next chapter) is the stable window into the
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
| `authorized` (rw) | 1 = enumerate, 0 = refuse — **security knob** (Part VI) |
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

Chapter 14 explains how to read such a capture: Wireshark method, filters, dissectors, scripts.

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
device fuzzer (Chapter 15) and tools like **Tetragon** build on the same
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

These overlap with security (BadUSB emulation, fuzzing the host) — see Part VI.

## 13.7 Replaying a capture: usbrply

**usbrply** converts a Wireshark `.pcap`/`.cap` of a USB session into replayable
code (libusb/PyUSB), so you can reproduce a device's control sequence or reverse a
vendor protocol captured with usbmon. `examples/reverse/replay.py` does the same in C
for the captures of this book (Section 14.7).

## 13.8 Which technique to use

| Question | Tool |
|---|---|
| What bytes crossed the bus (transfers)? | **usbmon + Wireshark/tshark** |
| What is the kernel doing during enumeration/stall? | **ftrace** (xhci-hcd events, function_graph) |
| Which task/driver, timing, histograms? | **eBPF / bpftrace** |
| Wire-level signalling / device that won't enumerate? | **hardware analyzer** (Cynthion, Beagle…) |
| Emulate / MITM / fuzz a device? | **Facedancer + Raw Gadget**, USBProxy2 |
| Reproduce a captured exchange? | **usbrply** |

# 14. The Reverse-Engineering and Frame-Inspection Toolbox

Chapter 13 showed how to capture traffic. This chapter is about **reading** it:
which tool to open, which filter to type, how to go from hundreds of frames to the one
that matters, and how to script the analysis. Chapter 17 then applies all of it to an
undocumented device.

Every command and every output below comes from captures made in the lab VM of the
course (Chapter 29). `examples/th1/lab/lab.sh test 08-captures` records them again, and
`examples/th1/lab/analyse.sh` runs every tool on the result.

## 14.1 Which tool for which layer

| Layer | Question | Tools |
|---|---|---|
| Descriptors | what does the device claim to be? | `lsusb -v`, sysfs, `usbdesc.py`, `usbhid-dump`, `hidrd.py` |
| Transfers (URB) | what did the host ask, what came back? | usbmon, `dumpcap`, `tshark`, **Wireshark**, USBPcap, `usbcap.py` |
| Packets | NAK, retries, timing, a failed enumeration | Cynthion + **Packetry**, OpenVizsla, Beagle, Ellisys |
| Vendor software | which code sends this request? | `strace`, `ltrace`, `LIBUSB_DEBUG=4`, Ghidra, a VM |
| Man in the middle | what if the answer were different? | Facedancer, USBProxy, FunctionFS, Raw Gadget |
| Replay | is my understanding right? | `replay.py`, usbrply, PyUSB |

## 14.2 Recording a good capture

```
sudo modprobe usbmon
lsusb                                               # Bus 003 Device 012: ID 1209:0001
sudo dumpcap -i usbmon3 -B 32 -w th1.pcapng         # -B: kernel buffer, in MiB
```

`dumpcap` is Wireshark's capture engine: it drops nothing that the GUI would, and it is
the only part that needs privileges. `tcpdump -i usbmon3 -w th1.pcap` gives the same
result. Five habits make the difference between a capture that can be analysed and one
that cannot:

1. **Start before plugging in.** The enumeration contains the descriptors. Without
   them, Wireshark does not know the class of the interfaces and cannot choose a
   dissector.
2. **One action, one file.** Record the idle device first, then "LED on", then "LED off".
   The answer is in the difference between files.
3. **Write down the time of each action**, or type a note in the vendor software's
   window at a known moment.
4. **Put the device alone on its bus** if possible: a mouse on the same bus produces a
   thousand frames per second. usbmon records a whole bus, not a device.
5. **Think of confidentiality.** A capture of `usbmon0` holds every keystroke of every
   USB keyboard, passwords included.

What usbmon does not show: NAKs, retries, SOF packets, and anything refused before an URB
exists. Very large transfers may be truncated: compare `usb.urb_len` with
`usb.data_len`.

**From a virtual machine.** When the vendor software only runs on Windows, give the device
to a VM. The host's usbmon sees all the traffic, and QEMU can also write it itself, without
any privilege in the capture step:

```
qemu-system-x86_64 ... -device qemu-xhci \
    -device usb-host,vendorid=0x1209,productid=0x0001,pcap=/tmp/th1.pcap
```

On Windows without a VM, **USBPcap** writes files that Wireshark and the Python tools
below read directly.

## 14.3 The text interface, for a quick look

No tool at all is needed to see what a bus is doing:

```
sudo cat /sys/kernel/debug/usb/usbmon/3u
```

```
ffff8880031e0d80 4937610 S Ci:3:002:0 s c1 01 0000 0000 0008 8 <
ffff8880031e0d80 4937958 C Ci:3:002:0 0 8 = 01020400 f4010000
ffff8880031e0d80 4938025 S Ii:3:002:1 -115:64 8 <
ffff8880031e0d80 4938162 C Ii:3:002:1 0:64 8 = a502da07 991100f2
ffff8880031e0e40 4944600 S Co:3:002:0 s 41 03 0001 0000 0000 0
ffff8880031e0e40 4944963 C Co:3:002:0 0 0
ffff8880031e0e40 5251739 S Ci:3:002:0 s c1 01 0000 0000 0008 8 <
ffff8880031e0e40 5252107 C Ci:3:002:0 0 8 = 01020401 f4010000
ffff8880031e0e40 5252146 S Ii:3:002:1 -115:64 8 <
ffff8880031e0e40 5252289 C Ii:3:002:1 0:64 8 = a503df07 9b1100f4
```

One line per event. The fields, from left to right:

| Field | Example | Meaning |
|---|---|---|
| URB tag | `ffff8881...` | pairs a submission with its completion |
| Time | `6593248` | microseconds |
| Event | `S`, `C`, `E` | submission, completion, submission error |
| Address | `Ci:1:002:0` | type (`C`ontrol, `Z` isochronous, `I`nterrupt, `B`ulk) and direction (`i`/`o`), bus, device, endpoint |
| Setup or status | `s c1 01 0000 0000 0008` | `s` + `bmRequestType bRequest wValue wIndex wLength`; on completion, the status (`-32` is STALL) |
| Length | `8` | requested or transferred |
| Data | `= 01020400 f4010000` | `=` data follows, `<` or `>` none in this event |

## 14.4 Wireshark: from the window to the answer

![Figure 14.1: the TH-1 capture in Wireshark, with the course's dissector](images/wireshark-th1.png)

**A USB frame in Wireshark is an URB event, not a packet.** Each transfer therefore appears
twice: `URB_SUBMIT` (the request) and `URB_COMPLETE` (the result). The data of an IN
transfer is in the completion, that of an OUT transfer in the submission. The two frames
are linked: *Request in* and *Response in* are clickable, and `usb.time` gives the delay.

A working method, in order:

1. *Statistics → Endpoints*, *USB* tab: who talks, and how much. The busiest address is
   often the mouse, not your device.
2. Find the device: filter `usb.idVendor == 0x1209`, read `usb.device_address` in the
   frame, then filter on that address. Right-click on a field, *Apply as Filter*, writes
   the syntax for you.
3. Remove the enumeration: `!(usb.bmRequestType.type == 0)`.
4. Add columns: right-click on `bRequest`, `wValue`, or *Leftover Capture Data*, then
   *Apply as Column*. Reports lined up under each other show their structure at a glance.
5. Colour (*View → Coloring Rules*) by `usb.endpoint_address`, or errors with
   `usb.urb_status != 0`.
6. Mark the interesting frames (`Ctrl+M`), comment them (`Ctrl+Alt+C`: the comment is
   saved in the pcapng file), and export only those with *File → Export Specified Packets*.

**The filters worth keeping:**

| Purpose | Display filter |
|---|---|
| One device | `usb.bus_id == 1 && usb.device_address == 2` |
| One endpoint | `usb.endpoint_address == 0x81` |
| Control, interrupt, bulk, isochronous | `usb.transfer_type == 2`, `== 1`, `== 3`, `== 0` |
| Vendor requests only | `usb.bmRequestType.type == 2` |
| One request | `usb.setup.bRequest == 3` |
| Submissions, completions | `usb.urb_type == 'S'`, `usb.urb_type == 'C'` |
| Failures | `usb.urb_status != 0 && usb.urb_status != -115` |
| STALL | `usb.urb_status == -32` |
| Data containing bytes | `usb.capdata contains a5:02` |
| One mass-storage command | `scsi_sbc.opcode == 0x2a` (WRITE(10)) |
| HID data | `usbhid.data` |

Status `-115` (`EINPROGRESS`) is that of every submission: it is not an error.

Two traps with field names. Undecoded data is in `usb.capdata` when no dissector claimed
it, but in `usbhid.data` for a HID device: a filter copied from a tutorial can match
nothing. And `usb.src`/`usb.dst` are text such as `"1.2.1"` and `"host"`, not numbers.

## 14.5 `tshark`: the same thing in a script

Everything Wireshark displays can be extracted on the command line. An inventory of
the vendor requests, sorted by frequency:

```
tshark -r th1-actions.pcapng -Y 'usb.bmRequestType.type == 2' \
    -T fields -e usb.bmRequestType -e usb.setup.bRequest -e usb.setup.wValue |
    sort | uniq -c
```

```
      1 0x41	2	0x0014
      1 0x41	2	0x0064
      1 0x41	3	0x0000
      1 0x41	3	0x0001
      2 0xc1	1	0x0000
```

The reports of one endpoint, one per line, ready for a script or a spreadsheet:

```
tshark -r th1-stream.pcapng -Y 'usb.endpoint_address == 0x81 && usb.capdata' \
    -T fields -e frame.time_relative -e usb.capdata | head -5
```

```
1.485436000	a504e4079e1100cd
1.485448000	a505e907a01100ff
1.585678000	a506ee07a31100f8
1.685705000	a507f307a51100e2
1.785869000	a508f807a81100eb
```

Other useful commands: `capinfos FILE` (duration, encapsulation, dropped frames),
`editcap -A/-B` (cut by time), `mergecap`, and
`tshark -r FILE -q -z io,stat,1,"usb.endpoint_address==0x81"` (throughput per second).

## 14.6 Writing a dissector in Lua

Once a protocol starts to make sense, teach it to Wireshark: a dissector of about eighty
lines turns `a502df079b1101f4` into "20.15 °C, LED on", makes every field usable in
filters, and flags bad checksums. The TH-1 dissector is `examples/reverse/th1.lua`; its
core:

```lua
local p = Proto("th1", "TH-1 thermo-hygrometer")
p.fields.temp = ProtoField.int16("th1.temp", "Temperature (0.01 C)")
-- ...
function p.dissector(buf, pinfo, tree)
    local t = tree:add(p, buf())
    t:add_le(p.fields.temp, buf(2, 2))        -- little-endian
end
DissectorTable.get("usb.interrupt"):add(0xff, p)   -- interrupt data, class ff
```

A vendor protocol registers on class `0xff` in `usb.interrupt`, `usb.bulk` or
`usb.control`. If the capture does not contain the enumeration, Wireshark does not know
the class: use *Decode As...* or register on `usb.product` (`0x12090001`).

```
tshark -X lua_script:th1.lua -r th1-actions.pcapng -Y th1
```

```
   13   1.485377         host → 3.2.0        TH-1 64 GET_INFO
   16   1.485911        3.2.1 → host         TH-1 72 Report seq=2 20.10 C 45.05 %RH led=0
   17   1.492354         host → 3.2.0        TH-1 64 SET_LED 1
   19   1.799494         host → 3.2.0        TH-1 64 GET_INFO
   22   1.800038        3.2.1 → host         TH-1 72 Report seq=3 20.15 C 45.07 %RH led=0
   23   1.806021         host → 3.2.0        TH-1 64 SET_PERIOD 100
   25   1.812084         host → 3.2.0        TH-1 64 SET_PERIOD 20
   27   1.818059         host → 3.2.0        TH-1 64 SET_LED 0
```

And the reports whose checksum is wrong, in a capture of a device with injected faults:

```
tshark -X lua_script:th1.lua -r th1-badcsum.pcapng -Y th1.csum.bad
```

```
   25   1.696888        3.4.1 → host         TH-1 72 Report seq=3 20.15 C 45.07 %RH led=0 [BAD CHECKSUM]
   33   2.097336        3.4.1 → host         TH-1 72 Report seq=7 20.35 C 45.17 %RH led=0 [BAD CHECKSUM]
   41   2.497744        3.4.1 → host         TH-1 72 Report seq=11 20.55 C 45.27 %RH led=0 [BAD CHECKSUM]
   49   2.898174        3.4.1 → host         TH-1 72 Report seq=15 20.75 C 45.37 %RH led=0 [BAD CHECKSUM]
```

To install it, copy the file to the *Personal Lua Plugins* folder shown in *Help → About
Wireshark → Folders*; `Ctrl+Shift+L` reloads it without restarting.

## 14.7 The course's reverse-engineering scripts

`examples/reverse/` holds small Python 3 programs with no dependency. They read pcap and
pcapng files from usbmon and from USBPcap, and are short enough to be modified for the
device at hand.

| Script | Answers |
|---|---|
| `usbcap.py` | what happened, one line per **transfer** (submission and completion paired); also the library used by the others |
| `usbdesc.py` | what do the raw descriptors say, and what is inconsistent in them? |
| `requests.py` | which control requests exist? Which are new between two captures? |
| `fields.py` | what does each byte of a report do? Which checksum is used? |
| `hidrd.py` | what is in this HID report descriptor? |
| `replay.py` | a C program that sends the same requests again |
| `th1.lua` | the Wireshark dissector above |

**Comparing two captures** is the most productive operation in reverse engineering. The
first capture shows the idle device, the second one holds the actions:

```
requests.py th1-idle.pcapng --diff th1-actions.pcapng
```

```
   1x  vendor/interface bmRequestType=41 bRequest=02 wValue=0014 wIndex=0000 wLength=0  -EPIPE (refused)
   1x  vendor/interface bmRequestType=41 bRequest=02 wValue=0064 wIndex=0000 wLength=0
   1x  vendor/interface bmRequestType=41 bRequest=03 wValue=0000 wIndex=0000 wLength=0
   1x  vendor/interface bmRequestType=41 bRequest=03 wValue=0001 wIndex=0000 wLength=0
```

**Guessing the fields** of a report, by statistics on a few dozen samples:

```
fields.py th1-stream.pcapng --ep 81
```

```
81 reports of 8 bytes, 0 of another size ignored
byte 0   constant a5
byte 1   counter, step 1
byte 2   counter, step 5
byte 3   flags or enum: 07 08 09
byte 4   varies, 81 values in 02-ff
byte 5   flags or enum: 11 12
byte 6   constant 00
byte 7   varies, 71 values in 08-ff
bytes 2-3  plausible 16-bit little-endian value, 2020 to 2420
bytes 4-5  plausible 16-bit little-endian value, 4510 to 4710
checksum: last byte(s) = XOR over bytes 0-6
```

The program prints a checksum hypothesis only if it is true for every report. Its search
covers sums, XOR, all CRC-8 polynomials and the common CRC-16. When it finds several
candidates, more varied samples separate them.

**Replaying.** `replay.py` writes a libusb program that sends the captured vendor
requests, compares the answers with the capture, and expects a STALL where the device
had refused. It never replays standard requests. Read the generated code before running
it: a capture can contain a firmware erase command.

An excerpt of the program generated from the capture above:

```c
int main(void)
{
	unsigned char b[4096];
	int n, r = libusb_init_context(NULL, NULL, 0);

	if (r || !(h = libusb_open_device_with_vid_pid(NULL, 0x1209, 0x0001))) {
		fprintf(stderr, "device not found\n");
		return 1;
	}
	libusb_set_auto_detach_kernel_driver(h, 1);
	if ((r = libusb_claim_interface(h, 0))) {
		fprintf(stderr, "claim: %s\n", libusb_error_name(r));
		return 1;
	}
	(void)n;
	r = libusb_control_transfer(h, 0xc1, 0x01, 0x0000, 0x0000, b, 8, 1000);
	check(1, r, b, (unsigned char[]){ 0x01, 0x02, 0x04, 0x00, 0xf4, 0x01, 0x00, 0x00 }, 8);

	r = libusb_control_transfer(h, 0x41, 0x03, 0x0001, 0x0000, NULL, 0, 1000);
	check(2, r, NULL, NULL, 0);

	r = libusb_control_transfer(h, 0xc1, 0x01, 0x0000, 0x0000, b, 8, 1000);
	check(3, r, b, (unsigned char[]){ 0x01, 0x02, 0x04, 0x01, 0xf4, 0x01, 0x00, 0x00 }, 8);

	r = libusb_control_transfer(h, 0x41, 0x02, 0x0064, 0x0000, NULL, 0, 1000);
	check(4, r, NULL, NULL, 0);

	/* the device refused this request in the capture */
	r = libusb_control_transfer(h, 0x41, 0x02, 0x0014, 0x0000, b, 0, 1000);
	check(5, r == LIBUSB_ERROR_PIPE ? 0 : LIBUSB_ERROR_OTHER, NULL, NULL, 0);

	r = libusb_control_transfer(h, 0x41, 0x03, 0x0000, 0x0000, NULL, 0, 1000);
	check(6, r, NULL, NULL, 0);

```

## 14.8 HID devices

For a keyboard, a mouse or a gamepad, the **report descriptor** documents the format. It is
readable without any capture:

```
sudo usbhid-dump -d 1209:0003 -e descriptor          # from the device
hidrd.py /sys/bus/hid/devices/0003:1209:0003.0001/report_descriptor
```

For the keyboard gadget of the lab, the end of the output:

```
Input report: 64 bits (8 bytes)
  bits   0-7    8 x 1 bit(s)  Keyboard: e0..e7
  bits   8-15   1 x 8 bit(s)  padding
  bits  16-63   6 x 8 bit(s)  Keyboard: 00..65

Output report: 8 bits (1 bytes)
  bits   0-4    5 x 1 bit(s)  LED: 01..05
  bits   5-7    1 x 3 bit(s)  padding
```

`hid-recorder` (package `hid-tools`, on PyPI) records descriptor and events in a text file
that `hid-replay` plays back through `uhid`, on another machine and without the device: the
ideal attachment for a bug report. For live events: `evtest` and `libinput debug-events`.

Many "vendor" HID devices, on usage page `ff00`, use HID only as a driverless transport for
64-byte packets. The descriptor then says nothing, and the method of Chapter 17 applies.

## 14.9 Looking inside the vendor's software

When traffic is not enough, the program that produces it is the next source. In increasing
order of effort:

```
LIBUSB_DEBUG=4 ./vendor-tool                # if it uses libusb: every transfer, on stderr
ltrace -e 'libusb_*' ./vendor-tool light-on # library calls with their arguments
strace -f -e trace=ioctl ./vendor-tool      # USBDEVFS_SUBMITURB and friends, decoded
strings -n 6 vendor-tool | less             # messages, format strings, file names
```

Then a disassembler (Ghidra, radare2). The best entry point is a cross-reference to
`libusb_control_transfer`, or to `DeviceIoControl` and `WinUsb_ControlTransfer` on Windows:
the constants passed as arguments are the request numbers seen in the capture.

Firmware updaters deserve attention: they often contain the firmware image itself. `dfu-util
-l` tells whether the device exposes the standard DFU class, and `binwalk` examines the
image.

## 14.10 Hardware: seeing the packets

When enumeration fails, when timing matters or when the host is not a PC, only an analyzer
on the cable helps. **Cynthion** with **Packetry** is the open-source reference for USB 2.0:
Packetry displays a live capture as a tree, from the transfer down to the token, data and
handshake packets, NAKs included. Its captures use the pcap link types `USB_2_0_*`, which
Wireshark also reads.

**Facedancer**, in Python on the same hardware or on Raw Gadget, plays the device, or sits
between the device and the host and modifies the traffic. That answers questions a capture
cannot: what does the driver do if the period is zero, or if the report has nine bytes? The
`-f` options of `th1_ffs` (Section 21.4) apply the same idea with FunctionFS.

Neither tool was run for this book: both need the hardware, or a real UDC.

## 14.11 The legal frame

Reverse engineering for **interoperability** is allowed in the European Union, within
limits. In France, article L. 122-6-1 of the *Code de la propriété intellectuelle* lets a
legitimate user observe and test a program (III) and decompile the parts needed for
interoperability, when the information is not otherwise available (IV). Observing the traffic
of a device you own is the least intrusive form. Licences, trade secrets, DRM and other
countries raise other questions: for a product, ask a lawyer before starting, and keep a
dated record of what was observed and how.

---

# Part IV — The Device Side and User-Space Programming

# 15. The Gadget Side: Making Linux a USB Device

So far Linux has been the **host**. With a device-capable controller (a UDC,
USB Device Controller, common on SoCs, phones and the Raspberry Pi Zero), Linux can
be the **device**: a flash drive, a serial port, a network adapter, a keyboard, or
a product of your own.

![Figure 15.1: the Linux gadget (device-role) stack](diagrams/gadget-stack.svg)

## 15.1 Four places where USB code lives

Two roles are often confused, and with them two kinds of drivers. Four different
pieces of code can be called "a USB driver":

| Role | What it is | Where the code runs | API |
|---|---|---|---|
| Host, user space | driver of a plugged-in device | an application | libusb, over usbfs |
| Host, kernel | driver of a plugged-in device | `drivers/usb/`, `drivers/hid/`... | `struct usb_driver`, URB |
| Device, kernel | **the device itself** | `drivers/usb/gadget/function/` | `struct usb_function`, `usb_request` |
| Device, user space | **the device itself** | a daemon | FunctionFS |

![Figure 15.2: the two symmetrical stacks meet on the cable](diagrams/two-stacks.svg)

A libusb driver ported to the kernel becomes a `usb_driver`, on the host side. A
gadget is **not** the kernel version of a libusb driver: it is the other end of the
cable. The project of Part V builds both ends.

## 15.2 Which approach for a gadget

| Approach | Code to write | Choose it for |
|---|---|---|
| **configfs** and existing functions | a script, or `libusbgx` | serial, network, storage, HID, audio, video |
| **FunctionFS** | a user-space daemon | a vendor protocol; fast iteration; a crash does not take the kernel down |
| **`usb_function`** in the kernel | a module `f_xxx.c` | a direct link with a kernel subsystem, tight latency |
| **Raw Gadget** | a test program | fuzzing and non-conforming devices, never in production |

The older monolithic modules (`g_serial`, `g_ether`, `g_mass_storage`, `g_multi`)
and GadgetFS are still in the tree. For a new project, start with configfs.

The functions the kernel provides, by the type to use in
`functions/<type>.<name>`:

| Domain | Types |
|---|---|
| Serial | `acm`, `gser`, `obex` |
| Network | `ncm`, `ecm`, `eem`, `rndis`, `geth`, `phonet` |
| Storage | `mass_storage`, `tcm` (BOT and UASP) |
| Multimedia | `uvc`, `uac1`, `uac2`, `midi`, `midi2` |
| Input, printing | `hid`, `printer` |
| User space, test | `ffs`, `SourceSink`, `Loopback` |

For a network link, prefer `ncm`: it groups several Ethernet frames per transfer,
and Windows 11, macOS and Linux all have a driver for it. `rndis` exists for old
Windows versions; its protocol has a long record of security bugs.

## 15.3 The UDC and `dummy_hcd`

The UDC driver exposes the hardware under `/sys/class/udc/<name>/`: `state`,
`current_speed`, `maximum_speed`, `function`, and `soft_connect`, which switches the
pull-up on and off, i.e. simulates an unplug.

Hardware limits matter when functions are combined. Each endpoint of a function
needs one endpoint of the controller, in the right direction, and small USB 2
controllers have few of them. When binding fails with `-ENODEV` or `-ENOSPC`,
count the endpoints first: ACM uses three (interrupt IN, bulk IN, bulk OUT), NCM
three, mass storage two.

**`dummy_hcd`** is a virtual UDC and a virtual host controller connected back to
back: a gadget bound to `dummy_udc.0` appears on the same machine as if it had been
plugged in. The whole project of Part V runs on it, with no hardware. It reproduces
the behaviour of the software stack, not the timing or the electrical side of a real
bus. Most distributions do not ship it (`CONFIG_USB_DUMMY_HCD`), which is one reason
why the course comes with its own lab kernel (Chapter 29).

- `modprobe dummy_hcd is_super_speed=1`: a SuperSpeed bus
- `modprobe dummy_hcd is_high_speed=0`: a Full-Speed bus, good for testing the
  descriptors nobody tests
- `modprobe dummy_hcd num=2`: two pairs

## 15.4 A composite gadget with configfs, step by step

This gadget has a serial console and a network interface. Each step is a file
operation; `examples/th1/scripts/gadget.sh` is the complete version, with error
checks.

```
modprobe libcomposite
cd /sys/kernel/config/usb_gadget && mkdir g1 && cd g1
echo 0x1d6b > idVendor ; echo 0x0104 > idProduct        # Linux Foundation, composite
# "look at the interface associations": needed to group the interfaces of a function
echo 0xEF > bDeviceClass ; echo 0x02 > bDeviceSubClass ; echo 0x01 > bDeviceProtocol
mkdir -p strings/0x409 configs/c.1/strings/0x409
sha256sum /etc/machine-id | cut -c1-16 > strings/0x409/serialnumber
echo "Console and network" > configs/c.1/strings/0x409/configuration
mkdir functions/acm.usb0 functions/ncm.usb0
ln -s functions/acm.usb0 configs/c.1/
ln -s functions/ncm.usb0 configs/c.1/
ls /sys/class/udc | head -n1 > UDC                      # the device appears on the bus
```

Three details save hours:

- **The serial number must be unique per unit.** Hosts use it to recognise a device
  from one port to another; two units with the same number collide. Derive it from a
  stable identifier, but never expose `machine-id` itself: it is documented as
  confidential.
- **Everything is frozen once `UDC` is written.** To change a descriptor, write an
  empty line to `UDC`, change it, bind again.
- **Tear-down is the exact reverse**: unbind, remove the links in `configs/`, then the
  configuration strings, the configurations, the functions, the strings, and the
  gadget. configfs answers `EBUSY` to any other order, and `rm -r` does not work.

The composite gadget of `gadget.sh up composite`, seen from both ends of the same VM:

```
$ lsusb -t
/:  Bus 001.Port 001: Dev 001, Class=root_hub, Driver=xhci_hcd/4p, 480M
/:  Bus 002.Port 001: Dev 001, Class=root_hub, Driver=xhci_hcd/4p, 5000M
/:  Bus 003.Port 001: Dev 001, Class=root_hub, Driver=dummy_hcd/1p, 480M
    |__ Port 001: Dev 002, If 0, Class=Communications, Driver=cdc_acm, 480M
    |__ Port 001: Dev 002, If 1, Class=CDC Data, Driver=cdc_acm, 480M
    |__ Port 001: Dev 002, If 2, Class=Communications, Driver=cdc_ncm, 480M
    |__ Port 001: Dev 002, If 3, Class=CDC Data, Driver=cdc_ncm, 480M
$ ls -l /dev/ttyACM0 /dev/ttyGS0
crw-rw---- 1 root dialout 166, 0 Dec 29 09:00 /dev/ttyACM0
crw-rw---- 1 root dialout 249, 0 Dec 29 09:00 /dev/ttyGS0
```

Two functions, four interfaces, two drivers on the host. Text written to `ttyGS0` comes out of `ttyACM0`.

**Windows hosts.** A vendor interface needs no `.inf` file if the gadget carries the
Microsoft OS descriptors that name the WinUSB driver. In configfs, on a function
that supports them (`ffs` does, through its own descriptors):

```
echo 1       > os_desc/use
echo 0xcd    > os_desc/b_vendor_code
echo MSFT100 > os_desc/qw_sign
ln -s configs/c.1 os_desc/
```

The FunctionFS daemon adds a `FUNCTIONFS_HAS_MS_OS_DESC` block with the compatible ID
`WINUSB`. This part was not run for this book: no Windows host was available.

## 15.5 FunctionFS: a USB function in user space

FunctionFS is a small file system. Mounting it gives one file, `ep0`; the daemon
writes its descriptors and strings to it, and one file per endpoint appears:

![Figure 15.3: the life of a FunctionFS daemon, from mount to the first report](diagrams/seq-ffs.svg)

```
mkdir functions/ffs.th1 && ln -s functions/ffs.th1 configs/c.1/
mkdir -p /dev/ffs-th1 && mount -t functionfs th1 /dev/ffs-th1
th1_ffs /dev/ffs-th1 &          # writes the descriptors, opens ep1
echo dummy_udc.0 > UDC          # refused (ENODEV) until the daemon is ready
```

The descriptors are one binary block: a header, the number of descriptors per
speed, then one complete set for each speed. The heart of the daemon is an event
loop on `ep0`:

```c
/* excerpt from examples/th1/device-ffs/th1_ffs.c */
for (;;) {
	n = read(ep0, ev, sizeof(ev));
	/* ... */
	for (i = 0; i < n / (ssize_t)sizeof(ev[0]); i++) {
		switch (ev[i].type) {
		case FUNCTIONFS_ENABLE:
			set_enabled(1);
			break;
		case FUNCTIONFS_DISABLE:
		case FUNCTIONFS_UNBIND:
			set_enabled(0);
			break;
		case FUNCTIONFS_SETUP:
			handle_setup(ep0, &ev[i].u.setup);
			break;
		}
	}
}
```

**Wait in `poll()`, not in `read()`.** Up to at least kernel 6.8, `read()` on `ep0` sleeps while
holding the mutex that the unbind needs: `echo "" > UDC` then blocks for ever, in state `D`. Kernel
7.3 releases the mutex first. The daemon of this project calls `poll()` before each `read()`, which is safe
everywhere. It also treats `EIDRM` as normal: a new control request has cancelled the previous one.

**A trap of `mount`.** In `mount -t functionfs th1 DIR`, `th1` is the name of the function, but
mount(8) turns it into an absolute path if a file `th1` exists in the current directory, and the
kernel answers "No such file or directory". `gadget.sh` runs it from an empty directory.

**The convention of `ep0`** is the part everyone gets wrong the first time. After a
`FUNCTIONFS_SETUP` event, the system call you choose is the answer:

| Request | To accept | To refuse (STALL) |
|---|---|---|
| IN (`bmRequestType` bit 7 set) | `write()` the data | `read()` |
| OUT, with data | `read()` the data | `write()` |
| OUT, `wLength` = 0 | `read()` of 0 bytes | `write()` of 0 bytes |

A refusal makes the call fail with `errno` = `EL2HLT` ("level 2 halted"): that is the
expected result, not an error. On the other endpoints, an I/O in the wrong
direction halts the endpoint in the same way.

Other points to know:

- By default the daemon only receives requests addressed to its **interfaces or
  endpoints**. `FUNCTIONFS_ALL_CTRL_RECIP` also delivers those addressed to the
  device; `FUNCTIONFS_CONFIG0_SETUP`, those sent before configuration.
- With `FUNCTIONFS_VIRTUAL_ADDR`, `wIndex` holds the endpoint address written in the
  daemon's descriptors, not the one the controller finally assigned.
- `write()` on an IN endpoint **blocks until the host polls it**. For throughput, use
  Linux AIO or io_uring to queue several buffers; since Linux 6.9, DMABUF objects can
  be attached to an endpoint (`FUNCTIONFS_DMABUF_ATTACH`), which avoids every copy.
- If the daemon dies, the function disappears and the gadget is unbound. The mount
  option `no_disconnect` keeps the gadget on the bus while the daemon restarts.

## 15.6 The kernel way: `usb_function`

A function compiled into the kernel implements `struct usb_function` and lets
**libcomposite** handle the rest: standard requests, configurations, strings,
composition with other functions. Its callbacks:

| Callback | Context | Role |
|---|---|---|
| `bind()` | process | reserve interface numbers and endpoints, provide descriptors |
| `set_alt()` | atomic | the host configured us: enable the endpoints |
| `disable()` | atomic | unplugged or unconfigured: disable them |
| `setup()` | atomic | class and vendor requests |
| `unbind()` | process | free everything |

The unit of I/O is `struct usb_request`, the mirror image of the URB: allocated with
`usb_ep_alloc_request()`, queued with `usb_ep_queue()`, given back through a
`complete()` callback in atomic context. Chapter 20 writes a complete function.

## 15.7 A gadget in a product

- **Order at boot.** The gadget can only be bound when the UDC exists and, with
  FunctionFS, when the daemon has written its descriptors. systemd provides both
  hooks: `usb-gadget.target` is reached when a UDC appears, and `Type=notify` tells
  when the daemon is ready. See `examples/th1/systemd/`.
- **Remove what is not needed in the field.** A serial console or a mass-storage
  function on a shipped product is an open door for anyone with a cable.
- **Vendor and product IDs.** `1209:0001` is reserved for tests by pid.codes, and
  `1d6b:0104` belongs to the Linux Foundation. A product needs its own pair, from the
  USB-IF or, for open hardware, from pid.codes.
- **Test the three speeds**, unplugging during a transfer, suspend of the host, and a
  host that reads descriptors without configuring the device.
- **A leak to know about.** On 7.3.11, kmemleak reports a few objects each time a gadget with a
  network function (NCM) is removed together with its UDC driver; the same test with a serial function is
  clean. The objects belong to the kernel's gadget device, not to this project. The cause seems to be
  `device_move()`, which does not remove the old parent's `net/` directory. It only matters to a
  system that loads and unloads its UDC driver repeatedly.

## 15.8 Raw Gadget

**`raw-gadget`** gives user space the whole device side, byte for byte: every request
reaches the program, including `GET_DESCRIPTOR`, and nothing checks the answers. It is
the base of the **syzkaller USB fuzzer**, which pairs it with `dummy_hcd` to attack the
host stack, and of the Linux back end of **Facedancer**. It is also the cleanest way to
reproduce a malicious-device CVE in a lab (Part VI). Being free to violate the
specification is its purpose: never use it in a product.

## 15.9 USB/IP: USB over a network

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

# 16. Programming USB in User Space: libusb

There are three ways to talk to a device from a program, from the easiest to the
deepest:

- **libusb** (C, or PyUSB, rusb and others on top of it): claim an interface and do
  control, bulk, interrupt and isochronous transfers with no kernel code. The right
  tool for vendor devices, firmware updaters and prototypes.
- **usbfs directly**: `USBDEVFS_*` ioctls on `/dev/bus/usb/BBB/DDD`. This is what
  libusb does on Linux (`USBDEVFS_SUBMITURB`, `USBDEVFS_REAPURB`); useful to know when
  reading `strace`.
- **A kernel driver** (Chapter 19), when the device must appear as a standard
  interface or serve several programs.

For a HID device, look at `hidraw` or `hidapi` first: `usbhid` keeps the interface, and
nothing has to be detached.

This chapter covers libusb 1.0. The reference version is **1.0.30** (17 May 2026).
The examples need 1.0.27, the first with `libusb_init_context()`.

## 16.1 The API on one page

| Domain | Main functions | Watch out for |
|---|---|---|
| Context | `libusb_init_context`, `libusb_exit`, `libusb_set_option` | one context per component; `NULL`, the default context, is shared with every library of the process |
| Enumeration | `libusb_get_device_list`, `libusb_ref_device`, `libusb_get_port_numbers` | the address changes at each plug, the port path does not |
| Descriptors | `libusb_get_device_descriptor`, `libusb_get_active_config_descriptor` | read from a cache, no traffic; strings, on the contrary, need a transfer |
| Access | `libusb_open`, `libusb_claim_interface`, `libusb_set_auto_detach_kernel_driver` | udev permissions; `LIBUSB_ERROR_BUSY` if the interface is taken |
| Synchronous I/O | `libusb_control_transfer`, `libusb_bulk_transfer`, `libusb_interrupt_transfer` | `transferred` is meaningful even after a timeout |
| Asynchronous I/O | `libusb_alloc_transfer`, `libusb_submit_transfer`, `libusb_cancel_transfer` | cancellation is itself asynchronous |
| Events | `libusb_handle_events_timeout_completed`, `libusb_get_pollfds` | without an event loop, no callback ever runs |
| Hotplug | `libusb_hotplug_register_callback` | no synchronous I/O in the callback |
| Recovery | `libusb_clear_halt`, `libusb_reset_device` | a reset can invalidate the handle (`LIBUSB_ERROR_NOT_FOUND`) |

## 16.2 Finding and opening a device

`examples/th1/libusb/01-enum.c` lists every device, with its interfaces, its endpoints
and the interfaces a kernel driver already holds. In the lab VM:

```
$ 01-enum
3-1  1209:0001  480M  "TH-1"
    if 0 alt 0 class ff/00/00  [kernel driver bound]
      ep 81 interrupt max    8  every 8000 us
3  1d6b:0002  480M  "Dummy host controller"
    if 0 alt 0 class 09/00/00  [kernel driver bound]
      ep 81 interrupt max    4  every 256000 us
```

The sequence for opening a device is always the same: list, compare the
descriptors, open, claim, use, release, close. Four remarks:

- **`libusb_open_device_with_vid_pid()` is for test programs.** It takes the first
  match and returns `NULL` without a reason. A real program walks the list, so that
  it can select by serial number and tell "not found" from "permission denied".
- **`libusb_set_auto_detach_kernel_driver(h, 1)`** detaches the kernel driver when an
  interface is claimed and gives it back on release. Without it, a claimed interface
  returns `LIBUSB_ERROR_BUSY`.
- **Do not hard-code the endpoint address.** On a gadget, it depends on the
  controller. Look for it by type and direction in the descriptor.
- **Bus number and address do not identify a device**: the address changes at every
  plug. Use the serial number or, failing that, the port path.

**Access without root** is a udev matter. `uaccess` gives the device to the user
logged in at the machine; the rule file must sort before `73-seat-late.rules`, hence
the number:

<!-- include-code: ini ../examples/th1/scripts/70-th1.rules -->

## 16.3 Synchronous transfers

One function call, one transfer. It is the right API for configuration:

```c
uint8_t info[8];
int r = libusb_control_transfer(h,
		LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_VENDOR | LIBUSB_RECIPIENT_INTERFACE,
		0x01, 0, 0, info, sizeof(info), 1000);
/* r: number of bytes received, or a negative LIBUSB_ERROR_* code */
```

The usual errors and what they really mean:

| Code | Usual cause |
|---|---|
| `LIBUSB_ERROR_ACCESS` | permissions on `/dev/bus/usb`: udev rule missing |
| `LIBUSB_ERROR_BUSY` | a kernel driver or another program holds the interface |
| `LIBUSB_ERROR_PIPE` | STALL: request refused, or endpoint halted |
| `LIBUSB_ERROR_TIMEOUT` | nothing within the delay; **some data may have arrived** |
| `LIBUSB_ERROR_OVERFLOW` | the device sent more than the buffer holds: use a multiple of `wMaxPacketSize` |
| `LIBUSB_ERROR_IO` | bus error, very often an unplug in progress |
| `LIBUSB_ERROR_NO_DEVICE` | the device is gone |

A timeout of 0 means "wait for ever". In a program that must stop cleanly, it is
almost always a mistake with the synchronous API: nothing can cancel the call.

## 16.4 Asynchronous transfers

The synchronous API leaves the bus idle between two calls. As soon as there is a
stream, keep several transfers in flight:

![Figure 16.1: states of a libusb transfer, and who owns the buffer](diagrams/transfer-states.svg)

Rules that follow from the figure:

1. Between submission and callback, the transfer and its buffer **belong to
   libusb**. Do not read, reuse or free them.
2. The callback runs in the thread that handles events, never by itself.
3. `libusb_cancel_transfer()` only requests the cancellation. The callback still
   runs, with `LIBUSB_TRANSFER_CANCELLED`, or with `COMPLETED` if the data won the race.
4. Therefore a program counts its transfers in flight, and frees nothing until the
   counter is back to zero.

```c
/* excerpt from examples/th1/libusb/03-bulk.c */
static void LIBUSB_CALL done(struct libusb_transfer *t)
{
	struct state *s = t->user_data;

	if (t->status == LIBUSB_TRANSFER_COMPLETED) {
		s->bytes += t->actual_length;
		if (!s->stop) {
			int r = libusb_submit_transfer(t);

			if (r == 0)
				return;		/* still in flight */
			s->error = 1;
			s->stop = 1;
		}
	} else if (t->status != LIBUSB_TRANSFER_CANCELLED) {
		s->error = 1;
		s->stop = 1;
	}
	s->inflight--;
}
```

**What it brings.** Bulk IN from the kernel's SourceSink function, 16 KiB per
transfer, over `dummy_hcd` in the lab VM:

| Transfers in flight, 16 KiB each | Median of 3 runs | Lowest – highest |
|---|---|---|
| synchronous | 50 MB/s | 48 – 72 |
| 1 | 60 MB/s | 58 – 79 |
| 2 | 118 MB/s | 87 – 138 |
| 4 | 130 MB/s | 96 – 249 |
| 8 (6 runs) | 154 MB/s | 141 – 247 |
| 16 | 116 MB/s | 102 – 225 |
| 32 | 124 MB/s | 117 – 202 |

With 8 transfers in flight, 512-byte transfers reach only 12 MB/s, and 4 KiB ones 79 MB/s.

The host was busy during these runs, hence the spread, and `dummy_hcd` moves data on a timer tick:
the absolute values say nothing about a real controller. Two conclusions survive the noise. A few
transfers in flight double the throughput; beyond 4 to 8, there is nothing more to gain. Small transfers
are very expensive. Measure on your own hardware before choosing a number.

## 16.5 Event handling and threads

Callbacks run only while someone handles events. Three designs work:

| Design | How | When |
|---|---|---|
| Single loop | `libusb_handle_events_timeout_completed()` in the main loop | command-line tools |
| Dedicated thread | one thread loops on it, the others submit | libraries, GUIs |
| Existing `poll`/`epoll` loop | `libusb_get_pollfds()` + `libusb_handle_events_timeout()` with a zero timeout | daemons |

Use the `_completed` variants, with a pointer to a "finished" flag, when several
threads wait: the flag is checked under libusb's own lock, which closes a race in
which a thread goes to sleep just after its transfer has completed. To stop an event
thread, set your own flag and call `libusb_interrupt_event_handler()`.

Never call a synchronous transfer function from a callback: it would handle events
recursively. libusb refuses with `LIBUSB_ERROR_BUSY`.

## 16.6 Hotplug

```c
/* excerpt from examples/th1/libusb/02-hotplug.c */
if (ev == LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED && !arrived) {
	arrived = libusb_ref_device(dev);	/* opened later, by the loop */
} else if (ev == LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT) {
	printf("left     address %u\n", libusb_get_device_address(dev));
	events++;
}
return 0;		/* 1 would deregister the callback */
```

The callback takes a reference and leaves; the loop opens the device. With
`LIBUSB_HOTPLUG_ENUMERATE`, devices already present are reported too, which removes the
need for a separate initial scan.

**The trap of minimal systems.** A libusb built with udev support, as every
distribution does, receives nothing when `udevd` is not running: in an initramfs, in a
container, on a small embedded system. Built with `--disable-udev`, it listens to the
kernel's netlink events directly. Measured in the lab VM without `udevd`, with the
Debian package and then with libusb 1.0.30 built that way:

```
== libusb: Debian package, with udev
== libusb: /opt/libusb/lib
arrived  address 3, serial 1b75e099ab2a8fd6
left     address 3
ok: netlink only
```

## 16.7 The same thing in Python

PyUSB is convenient for exploring a device, before writing any C:

```python
import struct, usb.core
d = usb.core.find(idVendor=0x1209, idProduct=0x0001)
if d.is_kernel_driver_active(0):
    d.detach_kernel_driver(0)
info = d.ctrl_transfer(0xC1, 0x01, 0, 0, 8)          # GET_INFO
print("firmware %d.%d" % (info[1], info[2]))
r = bytes(d.read(0x81, 8, timeout=11000))            # one report
print("%.2f C" % (struct.unpack_from("<h", r, 2)[0] / 100))
```

## 16.8 Checklist

- [ ] Own context, no `NULL`
- [ ] Every return value checked; errors printed with `libusb_strerror()`
- [ ] Device selected by serial number, endpoint found by type
- [ ] Every received length checked before the data is used
- [ ] Transfers in flight counted, cancelled and drained before freeing
- [ ] Unplug during a transfer tested
- [ ] udev rule shipped with the program
- [ ] Clean run under Valgrind

---

# Part V — A Complete Project: From an Unknown Device to a Kernel Driver

This part follows one device from beginning to end. The **TH-1** is a fictional USB
thermo-hygrometer with an LED, sold without documentation. You will discover its
protocol, drive it with libusb, port that driver to the kernel, and finally rebuild the
device itself as a kernel function.

![Figure 17.1: the four programs of the project, and what connects them](diagrams/th1-architecture.svg)

The device is emulated on `dummy_hcd`, so no hardware is needed. All the sources are in
`examples/th1/`; the main ones are printed in full in Appendix A.

# 17. Reverse Engineering the TH-1

**Observe first, form a hypothesis, then send a single request to check it.** Guessing on
the device is the last resort, not the first.

![Figure 17.2: the loop of protocol reverse engineering](diagrams/re-method.svg)

In the course, trainees receive two stripped executables: the emulated device and the
"vendor's tool", `th1-panel`. The rest of this chapter contains the answers of lab 4.

## 17.1 Step 1: static introspection

```
$ lsusb -v -d 1209:0001
  bcdUSB               2.00
  bDeviceClass            0 [unknown]
  idVendor           0x1209 Generic
  idProduct          0x0001 pid.codes Test PID
  bcdDevice            2.04
  iProduct                2 TH-1
  iSerial                 3 1b75e099ab2a8fd6
    MaxPower              100mA
      bNumEndpoints           1
      bInterfaceClass       255 Vendor Specific Class
        bEndpointAddress     0x81  EP 1 IN
          Transfer Type            Interrupt
        wMaxPacketSize     0x0008  1x 8 bytes
        bInterval               7
```

What this says before any traffic is captured:

- Class `ff`: no generic driver will bind, and no public specification applies.
- A single endpoint, **interrupt IN, 8 bytes**: the device sends small messages on its own
  initiative. Probably the measurements.
- No OUT endpoint: commands can only go through **control requests** on endpoint 0.
- `bInterval` 7 at High Speed: polled every 8 ms, which says nothing about the real rate.
- `bcdDevice` 2.04: possibly the firmware version. To be checked.

The descriptors deserve a second look, with a tool that verifies their consistency:
`usbdesc.py /sys/bus/usb/devices/1-1/descriptors`.

## 17.2 Step 2: capture, one action at a time

Record the idle device, then run the vendor's tool one action at a time and compare:

```
$ requests.py th1-idle.pcapng --diff th1-actions.pcapng
   1x  vendor/interface bmRequestType=41 bRequest=02 wValue=0014 wIndex=0000 wLength=0  -EPIPE (refused)
   1x  vendor/interface bmRequestType=41 bRequest=02 wValue=0064 wIndex=0000 wLength=0
   1x  vendor/interface bmRequestType=41 bRequest=03 wValue=0000 wIndex=0000 wLength=0
   1x  vendor/interface bmRequestType=41 bRequest=03 wValue=0001 wIndex=0000 wLength=0
```

Every action of the tool produces exactly one vendor request:

| Action | `bmRequestType` | `bRequest` | `wValue` |
|---|---|---|---|
| light on / off | `41`, OUT | `03` | 1 / 0 |
| normal / fast | `41`, OUT | `02` | 500 / 100: a period in milliseconds? |
| turbo | `41`, OUT | `02` | 20: **refused by a STALL** |
| show | `c1`, IN | `01` | 0, returns 8 bytes |

The refusal is the most instructive event: the firmware validates its input, and there is a
minimum somewhere between 20 and 100.

## 17.3 Step 3: decode the answer to request 01

| Bytes | Values seen | Reading |
|---|---|---|
| 0 | always `01` | protocol version? |
| 1–2 | `02 04` | firmware 2.4; agrees with `bcdDevice` = 2.04 |
| 3 | `00`, `01` after "light on" | LED state |
| 4–5 | `f4 01`, then `64 00` after "fast" | 500, then 100: the period, little-endian |
| 6–7 | always `00 00` | reserved |

Each line is confirmed by an action that changes this byte and nothing else. That is what
"one action, one capture" buys.

## 17.4 Step 4: decode the reports

Take the report `a5 05 e9 07 a0 11 00 ff`, and its neighbours:

```
a5 04 e4 07 9e 11 00 cd 
a5 05 e9 07 a0 11 00 ff 
a5 06 ee 07 a3 11 00 f8 
a5 07 f3 07 a5 11 00 e2 
a5 08 f8 07 a8 11 00 eb 
a5 09 fd 07 aa 11 00 ed 
```

| Byte | Observation | Hypothesis |
|---|---|---|
| 0 | always `a5` | synchronisation byte |
| 1 | +1 at each report | sequence number |
| 2–3 | `0x07e9` = 2025, grows slowly | temperature, 0.01 °C, little-endian: 20.25 °C |
| 4–5 | `0x11a0` = 4512, grows slowly | humidity, 0.01 %: 45.12 % |
| 6 | 0 or 1, follows the LED | bit 0: LED state |
| 7 | changes at every report | integrity check |

**Is the temperature signed?** Nothing in these samples can tell. Note it as unverified, and
put the sensor in a freezer: assumptions of this kind are the bugs of the following winter.
(It is: Section 20.5 injects −12.34 °C.)

**Byte 7.** Compare two reports that differ little, then try the simplest functions first:
sum, XOR, CRC-8. Here XOR works at once:
`a5 ^ 05 ^ e9 ^ 07 ^ a0 ^ 11 ^ 00 = ff`. One match out of 256 possible values proves
nothing; the same function on fifty reports does. This is what `fields.py` automates
(Section 14.7).

## 17.5 Step 5: the protocol sheet

The result of the work is not a program: it is a document that another person can
implement without the device.

| `bmRequestType` | `bRequest` | Name | Parameters |
|---|---|---|---|
| `c1` | `01` | GET_INFO | returns 8 bytes: protocol, firmware major, minor, LED, period (LE16, ms), reserved |
| `41` | `02` | SET_PERIOD | `wValue` = 50 to 10000 ms; STALL otherwise |
| `41` | `03` | SET_LED | `wValue` = 0 or 1; STALL otherwise |

Interrupt IN endpoint, one 8-byte report per period, as in the previous section.

As code, shared by the four programs of the project:

<!-- include-code: c ../examples/th1/libusb/th1_proto.h -->

**A safety rule.** Do not sweep the 256 values of `bRequest` "to see what happens" on real
hardware. An unknown request can erase the flash memory, start the boot loader or change
the device's identity. Only send what you have seen, and change one parameter at a time.
The bounds 50 and 10000 above were found by bisection on `wValue` of a request already
known, on a device that can be restarted.

# 18. The User-Space Driver, with libusb

**Separate the library from the tool.** `th1.c` knows the protocol and prints nothing;
`th1ctl.c` prints and knows no protocol. The library then serves as an executable
specification for the kernel port.

## 18.1 The interface of the library

```c
/* excerpt from examples/th1/libusb/th1.h */
int  th1_open(libusb_context *ctx, const char *serial, struct th1 **out);
void th1_close(struct th1 *t);
int  th1_get_status(struct th1 *t, struct th1_status *st);
int  th1_set_period(struct th1 *t, unsigned int ms);
int  th1_set_led(struct th1 *t, int on);
int  th1_read(struct th1 *t, struct th1_sample *s, unsigned int timeout_ms);
int  th1_stream(struct th1 *t, th1_cb cb, void *user, volatile int *stop);
```

`struct th1` is opaque, the caller supplies the libusb context, and errors keep their
libusb codes: a caller can tell `LIBUSB_ERROR_ACCESS` from `LIBUSB_ERROR_NO_DEVICE`, and
the kernel port will map them one by one.

## 18.2 Commands and decoding

```c
/* excerpt from examples/th1/libusb/th1.c */
static int ctrl_out(struct th1 *t, uint8_t req, uint16_t val)
{
	int r = libusb_control_transfer(t->h, REQ_OUT, req, val, t->itf,
					NULL, 0, CTRL_TIMEOUT);

	return r < 0 ? r : 0;
}

int th1_decode(const unsigned char *b, int len, struct th1_sample *s)
{
	struct th1_report r;

	if (len != sizeof(r))
		return LIBUSB_ERROR_IO;
	memcpy(&r, b, sizeof(r));
	if (r.sync != TH1_SYNC || r.csum != th1_csum(&r))
		return LIBUSB_ERROR_IO;
	s->seq = r.seq;
	s->temp_c = (int16_t)le16toh(r.temp) / 100.0;
	s->hum_pct = le16toh(r.hum) / 100.0;
	s->led = !!(r.flags & TH1_FLAG_LED);
	return 0;
}
```

The length is checked before anything is read, `memcpy()` avoids alignment assumptions, and
`le16toh()` makes the code correct on a big-endian machine. Because decoding is a pure
function, `test_decode.c` tests it on recorded reports, without a device, in any CI.

`th1_set_period()` refuses a value above 65535 itself. `wValue` has 16 bits: without this
check, 65636 would be sent as 100, and accepted.

## 18.3 A stream that stops cleanly

`th1_stream()` keeps four transfers in flight and must handle three endings: the user asks
to stop, the device disappears, the endpoint halts.

```c
/* excerpt from examples/th1/libusb/th1.c */
while (t->inflight) {
	struct timeval tv = { .tv_usec = 100000 };

	if ((*stop || t->error) && !cancelled) {
		for (int i = 0; i < NXFER; i++)
			if (x[i])
				libusb_cancel_transfer(x[i]);
		cancelled = 1;	/* freed only after the callbacks */
	}
	libusb_handle_events_timeout_completed(t->ctx, &tv, NULL);
}
```

The loop ends only when no transfer is in flight, whatever the reason. A STALL is
recoverable: the function clears the halt and starts again, three times at most.

## 18.4 In use

```
$ th1ctl info
firmware 2.4  period 500 ms  led 0
$ th1ctl led on
$ th1ctl stream 4
seq   0   20.00 C  45.00 %RH  led 1
seq   1   20.05 C  45.02 %RH  led 1
seq   2   20.10 C  45.05 %RH  led 1
seq   3   20.15 C  45.07 %RH  led 1
$ th1ctl read
seq   4   20.20 C  45.10 %RH  led 1
$ th1ctl period 20
period: Pipe error
$ th1ctl period 100
$ th1ctl info
firmware 2.4  period 100 ms  led 1
$ th1ctl period 70000
period: Invalid parameter
```

Three behaviours worth commenting:

- **The first report after `led on` can still say `led 0`.** The device had already queued
  it when the command arrived. A driver that needs the new state must wait for it, not
  assume it.
- **An unplug during the stream gives `LIBUSB_ERROR_IO` or `NO_DEVICE`, depending on timing**: the
  transfers can fail before the hub reports the disconnection. A program that wants to say "device unplugged"
  must accept both.
- **`period 20` prints "Pipe error"**: the STALL of the firmware, straight from the bus.

A gadget torn down in the middle of a stream, on two runs of the same test (standard kernel, then KASAN kernel):

```
stream: No such device (it may have been disconnected)
stream: Input/Output Error
```

## 18.5 Packaging

A user-space driver is complete when it comes with: a udev rule (Section 16.2), a
`pkg-config` file and a versioned shared library if others will link to it, the unit tests
on recorded reports, and the capture files that justify the protocol sheet.

# 19. The Kernel Driver, Host Side

**Porting a driver to the kernel is not about USB transfers. It is about connecting the
same protocol to the kernel's subsystems.** `th1.ko` replaces a private API with files that
`sensors`, Prometheus's node exporter and any shell script already know how to read.

## 19.1 Should this driver be in the kernel?

| Situation | Choice |
|---|---|
| One application uses the device | stay with libusb |
| The device is HID | hidraw or HID-BPF |
| Several consumers, or a standard interface is expected (tty, net, IIO, hwmon) | kernel driver |
| Needed at boot, across suspend, or with tight latency | kernel driver |
| The protocol is still changing | libusb first, port later |

The TH-1 qualifies by the third line: temperature and humidity belong to hwmon, the LED to
the LED class.

## 19.2 From libusb to the kernel, line by line

| libusb | Kernel | What changes |
|---|---|---|
| search by VID and PID | `usb_device_id` and `probe()` | the kernel calls the driver, which no longer searches |
| `find_endpoint()` | `usb_find_int_in_endpoint()` | also check `usb_endpoint_maxp()` |
| `libusb_control_transfer()` | `usb_control_msg_send()`, `usb_control_msg_recv()` | the buffer may be on the stack; a short read is an error |
| `struct libusb_transfer` | `struct urb` | the completion handler is in atomic context |
| event loop | none | the host controller driver calls the handler |
| four transfers in flight | one URB | the handler resubmits at once, and the rate is low |
| cancel and drain | `usb_poison_urb()` | synchronous: waits for the handler |
| `th1_get_status()` | `temp1_input`, `humidity1_input`, `update_interval` | thousandths of a degree and of a percent |
| `th1_set_led()` | `/sys/class/leds/th1::status` | LED triggers come for free |
| `LIBUSB_ERROR_PIPE` | `-EPIPE` | the same STALL on the bus |

## 19.3 `probe()`: validate, allocate, talk, publish

The order inside `probe()` matters more than any of its lines:

1. **Validate the descriptors.** `usb_find_int_in_endpoint()` returns an error if there is no
   such endpoint, and `usb_endpoint_maxp()` must be at least the size of a report. A
   malicious device can announce anything; the syzkaller fuzzer found dozens of drivers
   that did not check.
2. **Allocate.** The report buffer has its own `kmalloc()`, because it is used for DMA.
3. **Talk to the device**: `GET_INFO`, then submit the URB.
4. **Publish last.** As soon as `hwmon_device_register_with_info()` returns, any process can
   call `th1_read()`. Everything must be ready before that.

```c
/* excerpt from examples/th1/kernel-host/th1.c, th1_probe() */
ret = usb_find_int_in_endpoint(intf->cur_altsetting, &ep);
if (ret)
	return dev_err_probe(dev, ret, "no interrupt IN endpoint\n");
if (usb_endpoint_maxp(ep) < sizeof(struct th1_report))
	return dev_err_probe(dev, -EINVAL, "endpoint too small\n");
```

## 19.4 The completion handler and locking

```c
/* excerpt from examples/th1/kernel-host/th1.c */
switch (urb->status) {
case 0:
	break;
case -ENOENT:		/* usb_kill_urb(), usb_poison_urb() */
case -ECONNRESET:	/* usb_unlink_urb() */
case -ESHUTDOWN:	/* device or controller gone */
	return;
default:		/* -EPROTO, -EILSEQ, -EPIPE...: defer, never spin */
	dev_dbg(&t->intf->dev, "URB status %d\n", urb->status);
	schedule_delayed_work(&t->retry, msecs_to_jiffies(TH1_RETRY_MS));
	return;
}
```

Two locks with two different jobs:

- a **spinlock** protects the last measurement, shared between the handler (atomic) and the
  sysfs readers;
- a **mutex** serialises `SET_PERIOD`, which sleeps while the control transfer runs, with the
  cached period.

Reading `temp1_input` causes no USB traffic: it returns the last value received. If that value
is too old, more than three periods plus half a second, the driver returns `-ENODATA` rather
than a stale number that looks valid. The message about malformed reports is rate-limited: a
faulty device must not be able to fill the disk with logs.

## 19.5 Errors, retry and stop

```c
/* excerpt from examples/th1/kernel-host/th1.c */
/* Process context: usb_clear_halt() sleeps. */
static void th1_retry(struct work_struct *w)
{
	struct th1 *t = container_of(w, struct th1, retry.work);
	int ret = 0;

	if (t->urb->status == -EPIPE)
		ret = usb_clear_halt(t->udev, t->urb->pipe);
	if (!ret)
		ret = usb_submit_urb(t->urb, GFP_KERNEL);
	if (ret && ret != -EPERM && ret != -ENODEV && ret != -ESHUTDOWN)
		dev_err(&t->intf->dev, "cannot restart: %d\n", ret);
}

/* The order matters: a poisoned URB can no longer schedule the retry work. */
static void th1_stop(struct th1 *t)
{
	usb_poison_urb(t->urb);		/* waits for the completion handler */
	cancel_delayed_work_sync(&t->retry);
}
```

The handler schedules the work, and the work submits the URB, which calls the handler. To
break such a circle, one of the two must be made unable to restart the other. Poisoning does
that: after it, `usb_submit_urb()` fails with `-EPERM`, which the work ignores. In the opposite
order, the handler could re-arm the work just after its cancellation.

**Poisoning is counted.** Every `usb_poison_urb()` must be followed by exactly one
`usb_unpoison_urb()`. The first version of `th1.ko` used its restart function, which unpoisons, in
`probe()` as well: on an URB that had never been poisoned, the count became negative and every
submission failed with `-EPERM`, "cancelled by this driver", although nothing had been cancelled.

## 19.6 hwmon and the LED class

A constant table describes the sensor, and the hwmon core creates the files:

```c
/* excerpt from examples/th1/kernel-host/th1.c */
static const struct hwmon_channel_info * const th1_channels[] = {
	HWMON_CHANNEL_INFO(chip, HWMON_C_UPDATE_INTERVAL),
	HWMON_CHANNEL_INFO(temp, HWMON_T_INPUT),
	HWMON_CHANNEL_INFO(humidity, HWMON_H_INPUT),
	NULL
};
```

- The hwmon ABI asks a driver to **clamp** an out-of-range value to the nearest limit rather
  than refuse it: writing 5 to `update_interval` sets 50.
- The LED uses `brightness_set_blocking`, because a control transfer sleeps.
- `LED_HW_PLUGGABLE` silences the error when the device has just been unplugged.
- `LED_RETAIN_AT_SHUTDOWN` leaves the LED as it is when the driver detaches. Without it, the LED
  core writes 0 on unregistration, and `th1ctl`, which detaches `th1.ko` for a moment, would
  switch off the LED at every call.

In the VM:

```
$ cat /sys/class/hwmon/hwmon0/temp1_input /sys/class/hwmon/hwmon0/humidity1_input /sys/class/hwmon/hwmon0/update_interval
20000
45000
500
```

The same test then checks fifty unbind/bind cycles, twenty more while other processes read the sensor and write the LED, an unplug, a `usbreset`, and the return of `th1.ko` after `th1ctl`.

## 19.7 Power management and reset

| Callback | When | What `th1.ko` does |
|---|---|---|
| `suspend()` | system sleep | stop the URB and the retry work |
| `resume()` | the device kept its power | restart the URB |
| `reset_resume()` | the device lost its state | send the period and the LED state again, then restart |
| `pre_reset()`, `post_reset()` | `usb_reset_device()`, `usbreset` | the same pair |

Without `reset_resume()`, the core unbinds and rebinds the driver after a power loss: hwmon
files disappear, open file descriptors die, and user settings are lost.

The driver does not set `supports_autosuspend`: a device that streams for ever is never idle.
A driver that streams only while a file is open would do so, with
`usb_autopm_get_interface()` and `usb_autopm_put_interface()` around its use.

Suspend simulated by the kernel (`echo devices > /sys/power/pm_test`), with the kernel gadget of Chapter 20; period and LED were changed before, and are found again after:

```
ok: kernel: measurements after resume
ok: same hwmon device
[   10.991159] th1 3-1:1.0: TH-1 firmware 3.0, period 500 ms
[   17.020121] usb 3-1: reset high-speed USB device number 3 using dummy_hcd
$ th1ctl info
firmware 3.0  period 200 ms  led 1
```

With the FunctionFS device, the driver logs `settings not restored: -110` instead: the device's program runs on the same machine as the host, so it is still **frozen** when `reset_resume()` talks to it. This is an artefact of the lab, but a good reminder that a device may not answer during resume, and that the callback must not block for long.

## 19.8 `disconnect()` and lifetimes

```c
/* excerpt from examples/th1/kernel-host/th1.c */
static void th1_disconnect(struct usb_interface *intf)
{
	struct th1 *t = usb_get_intfdata(intf);

	/* reverse order: close the doors to user space, then stop the I/O */
	th1_led_unregister(t);
	hwmon_device_unregister(t->hwmon);
	th1_stop(t);
	/* devm frees the rest once this function has returned */
}
```

Once both are unregistered, no process can enter the driver any more, the URB can be stopped, and
`devm` frees the memory last.

**A real bug, found by the test under load.** The first version called
`led_classdev_unregister()` directly. Twenty unbind cycles, with another process writing
`brightness` in a loop, crashed the kernel, and KASAN named the culprit:

```
ODEBUG: free active (active state 0) object type: work_struct hint: set_brightness_dela...
BUG: KASAN: slab-use-after-free in set_brightness_delayed+0x2ce/0x300
```

A LED whose driver sleeps is written through a work item. `led_classdev_unregister()` flushes that
work **before** it removes the sysfs files. A write that falls in between queues it again, on
memory that `devm` is about to free. The remedy is to refuse writes first:

```c
/* excerpt from examples/th1/kernel-host/th1.c */
static void th1_led_unregister(struct th1 *t)
{
	mutex_lock(&t->led.led_access);
	led_sysfs_disable(&t->led);
	mutex_unlock(&t->led.led_access);
	led_classdev_unregister(&t->led);
}
```

The lesson is general: "unregister" does not always mean "nobody can call me any more". Only a
test that uses the interface **while** the driver goes away tells the difference; fifty quiet
unbind cycles had shown nothing.

Why not register hwmon and the LED with their `devm_` versions? Because `devm` releases
resources **after** `disconnect()` returns: the files would still be open to user space while
the URB is already stopped. Mixing managed and manual resources is fine, as long as the manual
part is undone in the reverse order of `probe()`.

A driver with a **character device** has one more problem: a file can remain open long after the
unplug. It then needs a reference count (`kref`), as `drivers/usb/usb-skeleton.c` shows. Using a
subsystem such as hwmon removes that whole class of bugs.

# 20. The Kernel Gadget Function

`f_th1.ko` replaces the FunctionFS daemon, **and the host cannot tell the difference**: the same
`th1.ko` and the same `th1ctl` work with both. Nothing validates a protocol sheet better.

## 20.1 From FunctionFS to `usb_function`

| FunctionFS | `usb_function` | Remark |
|---|---|---|
| descriptors written to `ep0` | `usb_assign_descriptors()` in `bind()` | one set per speed |
| strings written to `ep0` | `usb_gstrings_attach()` | libcomposite numbers them |
| file `ep1` | `usb_ep_autoconfig()` | the UDC chooses the endpoint |
| blocking `write(ep1)` | `usb_ep_queue()` and `complete()` | asynchronous |
| `FUNCTIONFS_ENABLE`, `DISABLE` | `set_alt()`, `disable()` | can run in atomic context |
| `FUNCTIONFS_SETUP` | `setup()` | a negative return value makes libcomposite stall |
| daemon options | configfs attributes | here `temp` and `hum`, to inject measurements |

## 20.2 Descriptors and `bind()`

```c
/* excerpt from examples/th1/kernel-gadget/f_th1.c, th1_bind() */
ret = usb_interface_id(c, f);
if (ret < 0)
	return ret;
th1_intf.bInterfaceNumber = ret;

/* the controller chooses the endpoint; every speed uses the same one */
t->ep = usb_ep_autoconfig(cdev->gadget, &th1_fs_ep);
if (!t->ep)
	return -ENODEV;
th1_hs_ep.bEndpointAddress = th1_fs_ep.bEndpointAddress;
```

`bind()` runs when the gadget is bound to the controller. Interface number, string index and
endpoint address are all assigned there: a function never knows them in advance, since it can be
combined with others. At SuperSpeed each endpoint descriptor is followed by a companion
descriptor.

## 20.3 Periodic transmission

One `usb_request` exists, and a `delayed_work` queues it at each period. The flag `busy` is true
between `usb_ep_queue()` and `complete()`:

```c
/* excerpt from examples/th1/kernel-gadget/f_th1.c */
static void th1_complete(struct usb_ep *ep, struct usb_request *req)
{
	struct f_th1 *t = req->context;
	unsigned long flags;

	spin_lock_irqsave(&t->lock, flags);
	t->busy = false;
	if (t->online)
		schedule_delayed_work(&t->work, msecs_to_jiffies(t->period_ms));
	spin_unlock_irqrestore(&t->lock, flags);
}
```

Without `busy`, a fast unplug and replug could queue the same request twice: the work of the first
connection may be between its test of `online` and `usb_ep_queue()` while the second connection
schedules another one.

Rescheduling from `complete()` also gives **flow control** for nothing. If the host stops polling,
the request stays queued and no other is prepared.

```c
/* excerpt from examples/th1/kernel-gadget/f_th1.c */
static void th1_disable(struct usb_function *f)
{
	struct f_th1 *t = to_f_th1(f);
	unsigned long flags;

	spin_lock_irqsave(&t->lock, flags);
	t->online = false;
	spin_unlock_irqrestore(&t->lock, flags);
	cancel_delayed_work(&t->work);	/* no _sync: may run in atomic context */
	usb_ep_disable(t->ep);		/* completes the request, if queued */
}
```

`cancel_delayed_work_sync()` waits, therefore sleeps, and `disable()` can be called from an
interrupt. The synchronous version is in `unbind()`, the only callback here where sleeping is
guaranteed to be allowed.

## 20.4 Vendor requests and configfs attributes

`setup()` receives the requests that libcomposite does not handle itself. To answer, it fills
the shared request of endpoint 0; to refuse, it returns a negative value:

```c
/* excerpt from examples/th1/kernel-gadget/f_th1.c, th1_setup() */
case (USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE) << 8 | TH1_REQ_SET_PERIOD:
	if (len || val < TH1_PERIOD_MIN || val > TH1_PERIOD_MAX)
		break;
	t->period_ms = val;
	if (t->online && !t->busy)	/* apply now, not after the old period */
		mod_delayed_work(system_wq, &t->work, msecs_to_jiffies(val));
	ret = 0;
	break;
/* ... */
if (ret >= 0) {
	cdev->req->length = ret;
	cdev->req->zero = ret < len;
	ret = usb_ep_queue(cdev->gadget->ep0, cdev->req, GFP_ATOMIC);
}
return ret;
```

`wLength` comes from the host: always bound the answer with `min()`. A `setup()` that copied
`wLength` bytes from a small structure would hand kernel memory to whoever holds the other end of
the cable.

`DECLARE_USB_FUNCTION_INIT(th1, ...)` registers the function under the name `th1` and declares the
alias `usbfunc:th1`: `mkdir functions/th1.0` loads the module by itself.

## 20.5 Both ends in the kernel

```
$ cat /sys/class/hwmon/hwmon0/temp1_input
21500
# echo -1234 > .../functions/th1.0/temp; echo 9999 > .../functions/th1.0/hum
$ cat /sys/class/hwmon/hwmon0/temp1_input /sys/class/hwmon/hwmon0/humidity1_input
-12340
99990
$ th1ctl info
firmware 3.0  period 100 ms  led 0
$ th1ctl stream 3
seq  10  -12.34 C  99.99 %RH  led 0
seq  11  -12.34 C  99.99 %RH  led 0
seq  12  -12.34 C  99.99 %RH  led 0
$ th1ctl period 20
period: Pipe error
```

Injecting a negative temperature checks the sign through the whole chain, from the configfs
attribute of the gadget to the hwmon file of the host. This is the test that the samples of
Section 17.4 could not provide.

# 21. Debugging, Performance and Robustness

**A USB device is untrusted input.** Every length and every descriptor is checked, on the host
side and on the gadget side.

## 21.1 Which tool for which question

| Question | Tool |
|---|---|
| What happens on the bus? | usbmon, Wireshark (Chapter 14); a hardware analyzer for NAKs and electrical errors |
| Why does enumeration fail? | `echo 'module usbcore +p' > /sys/kernel/debug/dynamic_debug/control` |
| What is my driver doing? | `echo 'module th1 +p' > .../dynamic_debug/control` for its `dev_dbg()` |
| What is the controller doing? | tracepoints `xhci-hcd`, `dwc3` and `gadget` in tracefs |
| What is libusb doing? | `LIBUSB_DEBUG=4` |
| Is the module sound? | KASAN, lockdep, kmemleak, `CONFIG_DEBUG_ATOMIC_SLEEP`, `CONFIG_DEBUG_OBJECTS`, KMSAN |

The gadget tracepoints are little known and very useful for a UDC driver or a function that does
not answer:

```
cd /sys/kernel/tracing
echo 1 > events/gadget/enable
cat trace_pipe          # usb_ep_queue, usb_gadget_giveback_request, usb_gadget_vbus_draw...
```

## 21.2 The debug kernel is part of the job

`DEBUG=1 examples/th1/lab/lab.sh kernel` builds a kernel with every checker above except KMSAN,
which needs clang. A USB driver runs in three contexts, is torn down at any moment and shares
memory with a controller: these tools find in seconds what a review misses. The course's
test suite fails on any warning from them.

## 21.3 Performance

- **Keep 4 to 16 transfers in flight** (Section 16.4), with buffers that are a multiple of
  `wMaxPacketSize`.
- **Raise `usbcore.usbfs_memory_mb`** (16 MiB by default, for all processes together) for large
  libusb streams: `LIBUSB_ERROR_NO_MEM` on submission is its signature.
- **End with a ZLP** when a transfer is a multiple of `wMaxPacketSize` and the protocol has no
  length field: `URB_ZERO_PACKET`, `LIBUSB_TRANSFER_ADD_ZERO_PACKET`, `usb_request.zero`.
- **Avoid copies**: scatter-gather URBs on the host, DMABUF in FunctionFS on the device.
- **Check autosuspend** before blaming the driver for a latency of a few tens of milliseconds
  after idle: `echo on > .../power/control`.

## 21.4 Fault injection

A driver is not finished when it works; it is finished when the device misbehaves and the driver
does not. The emulated device can be told to do so:

```
gadget.sh up ffs -f csum  -n 4      # wrong checksum in one report out of four
gadget.sh up ffs -f short -n 4      # a 5-byte report out of four
gadget.sh up ffs -f stall -n 4      # halts the endpoint once
gadget.sh up ffs -f flood           # ignores the period, sends as fast as possible
```

Results, with the kernel driver then with `th1ctl`:

```
=== fault: csum
ok: th1.ko survives csum
th1 3-1:1.0: malformed report (8 bytes)
th1 3-1:1.0: malformed report (8 bytes)
th1 3-1:1.0: malformed report (8 bytes)
4 malformed report(s) dropped
seq  56   22.80 C  46.40 %RH  led 0
ok: th1ctl survives csum
=== fault: short
ok: th1.ko survives short
th1 3-1:1.0: malformed report (5 bytes)
th1 3-1:1.0: malformed report (5 bytes)
th1 3-1:1.0: malformed report (5 bytes)
4 malformed report(s) dropped
seq  56   22.80 C  46.40 %RH  led 0
ok: th1ctl survives short
=== fault: stall
ok: th1.ko survives stall
seq  51   22.55 C  46.27 %RH  led 0
ok: th1ctl survives stall
=== fault: flood
ok: th1.ko survives flood
seq 254   29.60 C  51.11 %RH  led 0
ok: th1ctl survives flood
```

## 21.5 Security of drivers and gadgets

**Host driver**

- Check `actual_length`, the endpoint type and every index received from the device.
- Allocate with `kzalloc()` what is copied to user space or to the device.
- Rate-limit every message that the device can trigger.

**Gadget**

- Bound every answer by `min(wLength, size)`; validate `wIndex` and `wValue`.
- Remove the serial console and mass storage from production firmware.
- On a product that is both host and device, apply Chapter 23 to the host role.

**Fuzzing.** syzkaller, with Raw Gadget on `dummy_hcd`, generates malformed descriptors and
sequences against the host stack; most of the CVEs of Chapter 22 came from there. A new driver can be
fuzzed the same way by adding its identifiers to the USB descriptions of syzkaller.

---

# Part VI — Security

# 22. Threat Model, Attacks and the USB CVE Catalog

USB is a uniquely hostile interface: a device the user physically trusts
("it's just a flash drive") is enumerated **automatically, with kernel
privilege**, and gets to *describe itself* to drivers that then parse its input.
That combination — automatic, privileged, attacker-controlled input — is why USB
has a long CVE history and several whole attack classes with no CVE at all.

![Figure 22.1: notable Linux USB CVE families mapped to the stack layer they hit](diagrams/cve-map.svg)

## 22.1 The threat model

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
defences in Chapters 23–24 all work by inserting a decision point.

## 22.2 Attack classes without a CVE

- **BadUSB (2014).** A device's controller firmware is reprogrammed to present a
  different, malicious interface — most often a **HID keyboard** that types
  commands at machine speed. No software bug is exploited; the *trust model* (any
  keyboard is trusted input) is abused. File-scanning a BadUSB device finds
  nothing — the payload is in firmware, not files.

![Figure 22.2: BadUSB / HID injection — a flash drive that is really a keyboard](diagrams/seq-badusb.svg)

- **HID injection tools** — USB Rubber Ducky, Bash Bunny, Digispark, and any
  Facedancer/raw-gadget board implement the BadUSB keyboard idea.
- **Juice jacking / malicious chargers** — a charging port that also carries data
  (Chapter 5). Defence: charge-only cables / data blockers.
- **DMA attacks (Thunderspy and kin)** — over Thunderbolt/USB4, a malicious device
  DMAs into RAM. Defence: IOMMU + Thunderbolt security levels (Chapter 23).

## 22.3 The kernel-bug CVE catalog (USB2Shell-style)

Each entry below follows the same shape as the USB2Shell report (Chapter 25):
what it is, the trigger, affected/fixed, and the mitigation. **Patching the
kernel is the only complete fix**; blocking the relevant class driver closes the
trigger path, and USB authorization closes *all* of them.

**CVE-2026-98232 — "USB2Shell" (SCSI / storage).**
*Mechanism:* an out-of-bounds read/write on the kernel stack in
`scsi_cdl_enable()` (`drivers/scsi/scsi.c`), reached when `usb-storage`/`uas`
automatically probes **Command Duration Limits** on a malicious USB mass-storage
device. *Trigger:* plug in. *Fixed:* 6.6.158, 6.12.112, 6.18.54, 7.2.8, 7.3+.
*Mitigate:* patch; block `usb-storage`/`uas`; USB authorization. (Full case study
in Chapter 25.)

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
(syzkaller + raw-gadget, Chapter 15) keeps finding them, which is why the durable
defences are structural (authorization, class-driver reduction, a patched kernel),
not per-CVE.

## 22.4 A trigger-surface survey script

This read-only script maps which class drivers are loaded (hence which CVE
families are reachable on *this* host) and whether an authorization control is in
place. It does not test for the bugs — it shows the attack surface:

<!-- include-code: bash ../examples/security/usb-cve-check.sh -->

# 23. Securing USB on a Workstation

This chapter is the practical hardening guide: the techniques to **best manage
USB ports on a secured workstation**, layered so an attacker must defeat several.

![Figure 23.1: defense in depth against malicious USB devices](diagrams/security-layers.svg)

## 23.1 Device authorization (the core control)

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
driver binds — closing every plug-in-triggered CVE of Chapter 22 at once.

## 23.2 USBGuard (policy-driven allow-listing)

**USBGuard** is the production tool for authorization: a daemon that applies a
rule set (allow/block/reject by VID:PID, serial, port, interface class, hash) and
can prompt or default-deny.

![Figure 23.2: how an inserted device is accepted or rejected](diagrams/authorization.svg)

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

## 23.3 Class-driver reduction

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
kernel (Chapter 22).

## 23.4 udev policy

udev rules (Chapter 12) express finer policy: deny new HID keyboards while locked,
auto-mount known keys read-only+noexec, audit-log every device, lock the screen on
change. They complement USBGuard (which decides *authorization*) by governing
*what happens after* a device is allowed.

## 23.5 DMA defence for USB4 / Thunderbolt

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

## 23.6 Firmware, physical and monitoring

- **BIOS/UEFI:** disable unused USB ports or set them to "no boot"; set a BIOS
  password so settings can't be changed; disable USB boot on locked-down machines.
- **Physical:** port blockers / epoxy on kiosks; lock the chassis; a cable lock.
- **Monitoring:** log every device via a udev `RUN+=` to the journal (Chapter 12);
  alert on new HID or storage; audit with `auditd` rules on USB uevents; review
  with the recon script (Chapter 10).
- **Encryption + response:** full-disk encryption so a stolen machine/exfiltrated
  disk is useless; an anti-removal kill-switch (usbkill, Chapter 26) for
  high-threat settings.

## 23.7 A workstation hardening checklist

- [ ] `usbcore.authorized_default=0` (or `=2`) + USBGuard default-deny allow-list.
- [ ] Blacklist/`install .../bin/true` the class drivers you don't use
      (storage, audio, serial).
- [ ] Keep the **kernel patched** (the USB/class-driver CVEs of Chapter 22).
- [ ] IOMMU on; Thunderbolt security level `user`/`secure`; lockdown where possible.
- [ ] udev: log every device; deny new HID while locked; mount removable
      `ro,noexec,nosuid,nodev`.
- [ ] BIOS: USB boot off, settings password, unused ports disabled.
- [ ] Full-disk encryption; screen-lock on insert/remove for high-threat users.
- [ ] Never plug untrusted media into the daily machine — scan it first
      (Chapter 24).

# 24. Scanning an External USB Key Before Use

A found or untrusted USB key must be treated as hostile at **two** levels: the
*files* on it (malware) and the *device itself* (BadUSB firmware). File scanning
addresses only the first; the workflow below addresses both.

![Figure 24.1: scanning an untrusted USB key before use (quarantine workflow)](diagrams/seq-usb-scan.svg)

## 24.1 Golden rules

1. **Never plug it into the daily machine.** Use an **isolated, disposable
   environment** — an air-gapped laptop, a live USB session, or a throwaway VM
   with USB passthrough. A kernel-level USB CVE (Chapter 22) or BadUSB can
   compromise the host *on insertion*, before any file is opened.
2. **Disable auto-mount and autorun** first, so insertion does nothing automatic.
3. **Mount read-only and inert**, enumerate, then scan, then copy out only vetted
   files — never execute from the key.

## 24.2 Disable auto-mount, then mount safely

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

## 24.3 Inspect the structure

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

## 24.4 Scan for malware

```
# ClamAV (update signatures first):
sudo freshclam
clamscan -r -i --detect-pua=yes /mnt/usbscan
# YARA with a ruleset, for targeted / custom detection:
yara -r rules/malware.yar /mnt/usbscan
# optional: submit unknown samples to a sandbox / multi-engine service
# (respect data-sensitivity policy before uploading anything)
```

## 24.5 One-way sanitisation: CIRCLean

For documents from a genuinely untrusted key, **CIRCLean** (the "USB sanitiser",
a Raspberry Pi appliance) reads the hostile key and writes **converted, cleaned
copies** to a *second, trusted* key — the human never plugs the original into a
real workstation. It converts risky formats (office docs, PDFs) to safer ones.
This is the strongest practical answer for "I must get the files but trust
nothing."

## 24.6 What scanning cannot catch

File scanning does **not** detect **BadUSB** (malicious firmware presenting a
keyboard/NIC) or a key engineered to trigger a kernel CVE on enumeration — those
live below the filesystem. Defences for *those* are the device-level controls of
Chapter 23 (authorization, USBGuard `block with-interface 03:*:*`, class-driver
reduction) applied on the scanning machine too. **Treat the key as a device, not
just a disk.**

## 24.7 Procedure summary

1. Isolated/disposable machine, auto-mount and autorun off.
2. Identify with `lsblk -f`/`blkid` (don't mount yet).
3. Mount `ro,noexec,nosuid,nodev`.
4. Check partitions (`fdisk -l`, `lsblk`) and filesystem (`fsck -n`).
5. Survey files (`file`, `find` for autorun/scripts).
6. Scan (`clamscan`, YARA).
7. Copy out only vetted files; prefer **CIRCLean** for untrusted documents.
8. Remember BadUSB — keep Chapter 23's device controls active on the scanner.

# 25. Case Study: USB2Shell (CVE-2026-98232)

USB2Shell is the clearest recent example of the "plug-in → kernel memory
corruption" class, and a companion defensive project (`usb2shell`) ships a full
report and audit script.

## 25.1 What it is

An **out-of-bounds read/write on the kernel stack** in **`scsi_cdl_enable()`**
(`drivers/scsi/scsi.c`), triggered by plugging in a **malicious USB mass-storage
device**. When `usb-storage`/`uas` attaches the device, the SCSI core probes
**Command Duration Limits (CDL)** automatically; a crafted device response drives
the access past a stack buffer.

![Figure 25.1: USB2Shell — malicious storage triggers a kernel OOB in scsi_cdl_enable()](diagrams/seq-usb2shell.svg)

## 25.2 Why it matters

- **Trigger = insertion.** No user action beyond plugging in; the SCSI/CDL probe
  is automatic.
- **Kernel-privileged.** Corruption in kernel context → crash (DoS) or potential
  code execution.
- **Broad reach.** Any system that auto-attaches USB storage on a vulnerable
  kernel: workstations, servers with exposed ports, kiosks, and some Android.

## 25.3 Affected and fixed

Fixed upstream in **6.6.158, 6.12.112, 6.18.54, 7.2.8, and 7.3+**; end-of-life
branches (6.5, 6.7–6.11, 6.13–6.17, 7.0, 7.1) remain vulnerable. Distributions
backport into their own kernel packages — check the changelog, not just the
upstream number. A fixed kernel only protects **after reboot** onto it.

## 25.4 Checking exposure

The sibling project's `usb2shell-audit.sh` is the full audit (version, distro
changelog, driver availability, authorization policy, pending reboot). A compact
companion, included here, gives a quick verdict and shows the trigger/mitigation
state:

<!-- include-code: bash ../examples/security/usb2shell-check.sh -->

## 25.5 Fix and mitigate

1. **Patch** to a fixed kernel and reboot (the only complete fix).
2. **Close the trigger path** meanwhile: `install usb_storage /bin/true` and
   `install uas /bin/true` where USB storage is not needed.
3. **Deny devices**: `usbcore.authorized_default=0` / USBGuard — a vulnerable
   kernel is not reachable if the device is never enumerated.
4. **Detect**: log USB storage attachments (`dmesg`/udev), watch for SCSI devices
   reporting odd vendors, and alert on plug-ins outside working hours.

# 26. usbkill — Anti-Forensic Kill-Switch

**usbkill** (github.com/hephaest0s/usbkill) flips the USB threat model around: it
is a *defensive* tool that **reacts to a USB change by shutting the machine down**,
to protect an unattended or at-risk computer from physical seizure or tampering.

## 26.1 The idea

usbkill snapshots the connected USB devices and polls (default every 250 ms). If
the set changes — a device **removed** (e.g. a key tethered to your wrist is
yanked as the laptop is grabbed) or **added** (a forensic capture device,
a "mouse jiggler") — it runs configured commands and powers off. Combined with
**full-disk encryption**, pulling the plug means the data is unrecoverable.

Features (per its README): Linux/BSD/macOS, custom pre-shutdown commands, a USB
**allow-list**, adjustable interval, optional **RAM/swap wipe** and secure file
deletion (via `secure-delete`), and a "melt" mode that removes the program.
Its one hard dependency for the destructive extras is `secure-delete`.

## 26.2 Caveats

- **Pointless without disk encryption** — shutdown protects nothing if the disk
  is readable; the README stresses this.
- **Destructive by design** — a false trigger wipes/shuts down; test the
  allow-list and interval first.
- **Not a kernel control** — it is a user-space poller; a sufficiently fast
  attacker, or one who freezes the poller, can still win. Pair it with the
  Chapter 23 controls.

## 26.3 A safe, minimal re-implementation

To understand the mechanism without the destructive parts, the example below is a
minimal watcher: it snapshots USB devices, polls, and on an un-allow-listed change
**logs and optionally locks the session** — no shutdown, no wipe. It is a teaching
tool and a safe starting point you can extend:

<!-- include-code: python ../examples/security/usbkill-mini.py -->

Run it with `--lock` to lock the session on any USB change, `--allow` to
ignore known devices, and `--once` to print the current snapshot. For real
anti-seizure protection use the upstream usbkill with full-disk encryption and a
tested configuration.

# 27. A Catalog of Useful USB Projects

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

# 28. USB Forensics on Linux

Chapter 24 checked a key before use. This chapter answers the opposite question, **after the
fact**: what was plugged into this machine, when, what did it do, and what did it take away? The
scripts are in `examples/forensic/`. Work only on machines and media you are authorised to
examine, and keep a dated log of every command: a result that cannot be reproduced is not
evidence.

## 28.1 Where a USB device leaves traces

| Source | Contains | Survives a reboot |
|---|---|---|
| `journalctl -k`, `/var/log/kern.log*`, `/var/log/syslog*` | connection and disconnection times, VID:PID, serial number, disk name and size | yes, within the retention limit |
| `/sys/bus/usb/devices/*`, `lsusb -v` | devices present now, with their descriptors | no |
| `/run/udev/data/` | properties of the devices present now | no |
| `journalctl -u udisks2`, desktop session logs | mounts, volume labels, user | yes |
| `/var/log/audit/audit.log` | mounts and file accesses, if audit rules exist; USBGuard decisions | yes |
| `~/.local/share/recently-used.xbel` | files opened from `/media/...` by desktop applications | yes |
| shell histories, `/etc/fstab`, `/etc/mtab` | commands with `/dev/sdX`, permanent mounts | yes |
| the file system on the key itself | time stamps, UUID, deleted files, `lost+found`, `.Trash-1000` | with the key |
| `/etc/udev/rules.d`, `/etc/modprobe.d` | persistence added by an intruder: a `RUN+=` rule fired by a plug | yes |

On **Windows**, look at the registry keys `SYSTEM\CurrentControlSet\Enum\USBSTOR` and `Enum\USB`,
`SOFTWARE\Microsoft\Windows Portable Devices`, `MountedDevices`, and the file
`C:\Windows\INF\setupapi.dev.log`, which gives the first installation of each device. RegRipper
and plaso (`log2timeline`) read them from Linux.

Three limits to state in any report. A serial number is declared by the device, and trivial to
forge. No log entry does not mean no device: logs rotate and can be erased. And the kernel's time
is that of the machine's clock, to be compared with a reference.

## 28.2 Volatile data first

Unplugging a device destroys its descriptors, its bindings and the list of processes that use it.
On a live system, record these before anything else:

```
sudo usb_evidence.sh /mnt/evidence/host1
```

The script only reads sysfs, procfs and logs: **no USB transfer is sent**, unlike `lsusb -v`, which
opens devices to read their strings. It saves the raw descriptors of each device, which driver
holds each interface, which processes have a USB node open, the kernel log and the udev and
USBGuard configuration, then hashes everything. In the lab VM, with a key plugged in:

```
4 device(s) recorded in /tmp/ev
1-0:1.0 class=09 driver=hub modalias=usb:v1D6Bp0002d0703dc09dsc00dp01ic09isc00ip00in00
2-0:1.0 class=09 driver=hub modalias=usb:v1D6Bp0003d0703dc09dsc00dp03ic09isc00ip00in00
3-0:1.0 class=09 driver=hub modalias=usb:v1D6Bp0002d0703dc09dsc00dp01ic09isc00ip00in00
3-1:1.0 class=08 driver=usb-storage modalias=usb:v1209p0004d0703dc00dsc00dp00ic08isc06ip50in00
```

## 28.3 The history of connections

`usb_history.py` rebuilds the connections from kernel messages, one entry per plug:

```
journalctl -k -o short-iso --no-hostname | usb_history.py -
journalctl -D /mnt/evidence/var/log/journal -o short-iso _TRANSPORT=kernel | usb_history.py -
usb_history.py --storage --csv /mnt/evidence/var/log/kern.log > usb.csv
```

The five plugs of one VM session:

```
1.140165 -> 15.844999  port 3-1  1209:0001  serial=1b75e099ab2a8fd6
    USB lab TH-1  high-speed  drivers: th1
17.716193 -> 18.935139  port 3-1  1209:0001  serial=1b75e099ab2a8fd6
    USB lab TH-1  high-speed  drivers: th1
19.300194 -> 28.532269  port 3-1  1209:0001  serial=1b75e099ab2a8fd6
    USB lab TH-1  high-speed  drivers: th1
30.320163 -> 32.568225  port 3-1  1209:0003  serial=LAB-KBD-1
    - Generic Keyboard  high-speed
34.340205 -> 37.209467  port 3-1  1209:0004  serial=LAB-KEY-0001
    Lab Lab Key  high-speed  drivers: usb-storage  disks: sda (16.8 MB/16.0 MiB)
5 connection(s)
```

It associates the disk with the USB device through the SCSI host number, because the disk name
alone (`sdb`) is reused by the next key.

## 28.4 Acquiring a USB disk

Never examine the original: make an image, verify it, work on the image.

1. **Stop the automounter first.** A desktop that mounts a journaled file system writes to it, even
   "read-only". On the acquisition machine, install `99-usb-readonly.rules`, or better, use a
   hardware write blocker.
2. Image the **whole disk**, not a partition: what lies between and after the partitions matters.
3. Hash the image and the disk, and compare.

`usb_acquire.sh` does these steps, refuses a mounted disk or one that is not USB, sets the kernel's
read-only flag and writes a report:

```
imaging /dev/sda (16777216 bytes)...
verified: 059877e398a778f426e395c24cc19fcaf24867286719250a6fd9c4facb50e456
start:    2026-12-29T09:00:51Z
host:     Linux 7.3.11 x86_64
disk:     /dev/sda, 16777216 bytes
idVendor: 1209
idProduct: 0004
bcdDevice: 0703
manufacturer: Lab
product:  Lab Key
serial:   LAB-KEY-0001
speed:    480
port:     3-1
sha256 image: 059877e398a778f426e395c24cc19fcaf24867286719250a6fd9c4facb50e456
sha256 disk:  059877e398a778f426e395c24cc19fcaf24867286719250a6fd9c4facb50e456
end:      2026-12-29T09:00:52Z
```

**Writes were refused** after the read-only flag was set: this was checked with `dd` on the same
device. The flag only binds this kernel, though; it is not a hardware write blocker.

For a failing medium, use `ddrescue`, which reads the good areas first and keeps a map. To examine
the image:

```
sudo losetup -r -fP --show disk.img                # read-only loop device, with partitions
sudo mount -o ro,noexec,nodev,nosuid,noload /dev/loop0p1 /mnt/img   # ext4: noload = no replay
fls -r -d disk.img ; icat disk.img INODE           # Sleuth Kit: deleted files
photorec disk.img                                  # carving by file signature
```

## 28.5 Keystrokes in a capture: was it a human?

A "BadUSB" device declares a keyboard and types a command in a second. If a capture exists,
`hid_keys.py` decodes the reports and measures the rhythm:

```
hid_keys.py keyboard.pcapng
```

```
<GUI-r>echo this text was typed by a usb device<ENTER>

-- 42 keys, median interval 1 ms, relative spread 1 %: INJECTION SUSPECTED
```

The two signs of an injection are the **speed** (a fast typist reaches about twelve keys per second)
and the **regularity**. A careful attacker imitates a human rhythm, so a "compatible with a human"
verdict is not an acquittal. Look at the context too: a second keyboard on a laptop, a "keyboard"
with the VID of a microcontroller maker, a device that is storage **and** keyboard.

The same decoder reads the passwords typed on any USB keyboard: treat captures of a keyboard's bus as
secrets.

## 28.6 Which files were copied? Rebuilding a disk from its traffic

usbmon sees every SCSI command sent to a key. With the captures of a data-leak investigation, the
content can be rebuilt without the key: `msc_carve.py` follows the Bulk-Only Transport and writes the
payload of each READ and WRITE at its place in a sparse image.

```
msc_carve.py storage.pcapng -o rebuilt.img
debugfs -R 'cat secret.txt' rebuilt.img
```

```
inquiry:  Linux File-Stor Gadget0703
capacity: 32768 blocks of 512 bytes
capacity: 32768 blocks of 512 bytes
    12 x TEST UNIT READY
     1 x REQUEST SENSE
     1 x INQUIRY
     4 x MODE SENSE(6)
     4 x PREVENT/ALLOW REMOVAL
     2 x READ CAPACITY(10)
    51 x READ(10)
     9 x WRITE(10)
     3 x SYNCHRONIZE CACHE
read: 700 blocks
written: 238 blocks
quarterly figures, confidential
```

The two files copied to the key come out of the capture with the right SHA-256. This works when the
file system's metadata went through the capture too, which is the case when it starts before the plug.
Limits: `uas` devices use another transport, usbmon can truncate large transfers (the script counts
them), and an encrypted volume gives encrypted sectors.

## 28.7 From traces to protection

What an investigation needs has to be recorded beforehand:

- a persistent journal, long enough, and forwarded to another machine;
- `usbguard` in audit mode at least, which logs every device with a hash of its descriptors;
- an audit rule on mounts: `auditctl -a always,exit -F arch=b64 -S mount -k mount`;
- the workstation policy of Chapter 23.

---

# Part VII — The Course

# 29. A Two-Day Course: Schedule and Lab Bench

## 29.1 Audience and objective

At the end, a participant can analyse an unknown USB device, drive it with libusb, then port that
driver to the Linux kernel.

- **Audience**: system and embedded engineers, at ease with C and with building kernel modules.
- **Prerequisites**: the kernel's device model, sysfs, execution contexts, DMA and locking, as covered
  by the companion volume *The GNU/Linux Kernel: Drivers and Network Stack*.
- **Format**: two days, 12 hours of teaching, 6 labs.
- **Hardware**: none required.

## 29.2 Schedule

Day 1 lays the foundations; day 2 follows the project.

| Module | Minutes | Chapters | Demonstration or lab |
|---|---|---|---|
| Opening and vocabulary | 15 | 15.1 | |
| 1. The USB protocol | 45 | 2, 3, 4 | reading real descriptors |
| 2. The Linux host stack | 60 | 6, 7.1–7.4, 7.8, 7.10 | a walk through sysfs and usbmon |
| 3. Overview of the drivers | 45 | 7.3, 7.5, 7.7, 7.11–7.13 | lab 1: who drives what |
| 4. The gadget stack | 90 | 15 | lab 2: composite gadget with configfs |
| 5. The libusb API | 75 | 16 | lab 3: synchronous and asynchronous throughput |
| 6. Introspection and reverse engineering | 75 | 14, 17 | lab 4: find the TH-1 protocol |
| 7. The libusb driver | 75 | 18 | lab 5: write libth1 |
| 8. The kernel driver, host side | 105 | 19 | lab 6: `th1.ko` |
| 9. The kernel gadget function | 75 | 20 | demonstration: `f_th1.ko` in front of the same driver |
| 10. Debugging, performance, security | 45 | 21, 22, 23 | demonstration: fault injection |
| Summary and questions | 15 | | |

Modules 1 to 5 fill the first day (330 minutes with the opening), modules 6 to 10 the second (390 minutes
with the summary). For **half a day**, keep modules 2, 5, 6, 7 and 8, without the labs. For **security
teams**, replace modules 8 and 9 by Chapters 22 to 28.

The key message of each module, to be said at the beginning and repeated at the end:

| Module | Message |
|---|---|
| 1 | The host decides everything. A device only speaks when asked, even with an "interrupt" transfer |
| 2 | A USB driver binds to an interface, not to a device, and all its I/O is asynchronous |
| 3 | Before writing a driver, check that the class does not already have one |
| 4 | Assemble existing functions first; write code only for a proprietary protocol |
| 5 | The synchronous API configures; as soon as there is a stream, go asynchronous |
| 6 | Observe, form a hypothesis, send one request to check it |
| 7 | Separate the library from the tool |
| 8 | Porting is connecting a protocol to the kernel's subsystems |
| 9 | The host must not see the difference |
| 10 | A USB device is untrusted input |

## 29.3 The lab bench

The labs run in a QEMU virtual machine with its own kernel: a mistake in a module crashes the VM, not the
workstation. One container image provides both the compilers and the root file system of the VM.

```
cd examples/th1/lab
./lab.sh setup                      # image, kernel, programs and modules
./lab.sh vm                         # a shell in the VM, project in /usb/th1
DEBUG=1 ./lab.sh kernel             # a second kernel, with KASAN, lockdep, kmemleak
DEBUG=1 ./lab.sh build && DEBUG=1 ./lab.sh test
```

Requirements: Docker, `qemu-system-x86_64`, access to `/dev/kvm`, about 6 GB of disk per kernel. Everything
is built in `~/.cache/usb-lab`; `./lab.sh purge` removes it.

| File | Content | Chapters |
|---|---|---|
| `libusb/th1_proto.h` | the protocol, shared | 17–20 |
| `device-ffs/th1_ffs.c` | the emulated device, FunctionFS | 15, 17, 21 |
| `libusb/01-enum.c`, `02-hotplug.c`, `03-bulk.c` | libusb examples | 16 |
| `libusb/th1.c`, `th1ctl.c`, `test_decode.c` | user-space driver, tool, unit tests | 18 |
| `kernel-host/th1.c` | kernel driver, hwmon and LED | 19 |
| `kernel-gadget/f_th1.c` | gadget function | 20 |
| `scripts/gadget.sh`, `systemd/` | set-up and tear-down of the gadgets, boot integration | 15 |
| `lab/` | Dockerfile, kernel configuration, VM, tests | 29 |
| `../reverse/`, `../forensic/` | analysis scripts | 3, 14, 28 |

**Before the course**

- [ ] `lab.sh setup` run on every workstation (or the `~/.cache/usb-lab` directory copied)
- [ ] `lab.sh test` green on one of them
- [ ] `lab.sh build` done: the `handout/` directory holds the stripped executables of lab 4 and the
  skeletons of labs 5 and 6
- [ ] The captures of `lab.sh test 08-captures` on a USB key, in case a demonstration fails
- [ ] Optional: a board with an OTG port, to go from `dummy_hcd` to a real cable

## 29.4 What was tested

Tested in the lab VM (QEMU/KVM, `dummy_hcd`), with the sources of this repository:

| Test | 7.3.11 | 7.3.11, checkers | 6.8.12, checkers | 7.3.11, checkers, SuperSpeed |
|---|---|---|---|---|
| 01 libusb examples, `th1ctl`, unplug, Valgrind | pass | pass | pass | pass |
| 02 `th1.ko`: cycles, load, reset | pass | pass | pass | pass |
| 03 `f_th1.ko` | pass | pass | pass | pass |
| 04 injected faults | pass | pass | pass | – |
| 05 composite gadget | pass | **fails**: kernel leak | pass | – |
| 06 bulk throughput | pass | – | – | – |
| 07 hotplug without udev | pass | – | – | – |
| 08 captures, disk acquisition | pass | – | pass | – |
| 09 simulated suspend | pass | pass | pass | – |

"Checkers" means KASAN, lockdep, kmemleak, debug objects and sleep-in-atomic detection; any kernel
warning fails the test. The one failure is the leak described in Section 15.7: it comes from the kernel's
network gadget code and is left visible on purpose. The analysis scripts, the dissector (tshark 3.6 and 4.4) and
the program generated by `replay.py` (6 steps, no difference) were run on test 08; the lab skeletons compile.

These tests found real bugs in the first version of the project, all corrected and told in the text:
a use-after-free with the LED (Section 19.8), an unbalanced URB poisoning (19.5), a deadlock between
the FunctionFS daemon and the unbind on 6.8 (15.5).

**Not tested:**

- real hardware: no physical UDC, no physical USB cable, so no signal errors, no real timing
- a real system suspend: only the kernel's simulation
- a Windows host, and the Microsoft OS descriptors
- the systemd units under systemd (their syntax only was checked)
- Cynthion, Facedancer, `usbhid-dump` and `hid-recorder`, described from their documentation
- KMSAN, big-endian machines, and 32-bit machines
- the timings of the course with real trainees

# 30. The Six Labs

Each lab gives a goal, steps, and a **criterion** that says without discussion whether it is done. The
solutions are the reference sources of `examples/th1/`.

## 30.1 Lab 1: who drives what (15 min)

**Goal.** For each interface of your own machine, say which driver handles it and why it was chosen.

```
lsusb -t                                              # tree and bound drivers
cat /sys/bus/usb/devices/1-1:1.0/modalias             # what the kernel matches on
modprobe -R "$(cat /sys/bus/usb/devices/1-1:1.0/modalias)"   # the candidate modules
modinfo -F alias usbhid
```

1. Find an interface bound **by class** and one bound **by VID:PID**. How does the module alias show it?
2. Find a composite device. How many drivers does it have?
3. Is there an interface without a driver? Why?
4. Unbind the mouse (not the keyboard!) through `/sys/bus/usb/drivers/usbhid/unbind`, then bind it back.

**Criterion.** A table: interface, class, driver, reason of the match.

**Answers.** An alias such as `usb:v*p*d*dc*dsc*dp*ic03isc*ip*in*` leaves the identifiers open and fixes the
interface class: match by class. `usb:v1A86p7523d*...` fixes the product. Interfaces without a driver are
often of class `ff`, `fe` (firmware update) or belong to a smart-card reader, which `pcscd` drives through
libusb.

## 30.2 Lab 2: a composite gadget (30 min)

**Goal.** Build by hand, with configfs, a gadget with a serial port and a network interface on `dummy_hcd`.

1. In the VM: `modprobe dummy_hcd`, look at `/sys/class/udc`.
2. Follow Section 15.4 without using `gadget.sh`.
3. Find both ends of the serial line (`/dev/ttyGS0`, `/dev/ttyACM0`) and send a line through.
4. Compare `lsusb -v -d 1d6b:0104` with what you wrote in configfs.
5. Take everything down. Then do it again in a wrong order, and read the errors.

**Criterion.** A line written on one side is read on the other, and `/sys/kernel/config/usb_gadget` is empty at
the end.

**Hint.** If the text comes back twice, the terminals echo it: `stty -F /dev/ttyGS0 raw -echo`, on both ends.

## 30.3 Lab 3: libusb throughput (30 min)

**Goal.** Write a device lister, then measure what asynchronous transfers bring.

1. Write a program that prints, for each device, its port path, VID:PID and product name. Compare with
   `01-enum.c`.
2. `gadget.sh up sourcesink`, then measure with `03-bulk -q 0`, `-q 1`, `-q 4`, `-q 16`.
3. Change the block size (`-s`). What happens below `wMaxPacketSize`?
4. Remove the draining loop at the end of `run_async()` and run under Valgrind.

**Criterion.** The table of Section 16.4 redone on your machine, three times, and an explanation of why more transfers stop helping.

## 30.4 Lab 4: find the protocol of the TH-1 (45 min)

**Goal.** Write the protocol sheet of a device from two stripped executables, `handout/lab4/device` (the device)
and `handout/lab4/th1-panel` (the vendor's tool).

1. Read the descriptors. Write down what they already tell.
2. Capture with usbmon, one action of `th1-panel` at a time.
3. Fill in the table of requests, then the table of the report's bytes.
4. Find the function of byte 7, by hand on two reports, then with `fields.py`.
5. Verify each hypothesis with **one** request, in Python or with a small C program.

**Criterion.** Predict byte 7 of five reports you have never seen, and the answer of the device to a period of
49 ms before sending it.

**Rule.** No blind sweep of `bRequest`, and no disassembly: here the traffic is enough.

## 30.5 Lab 5: write libth1 (45 min)

**Goal.** Complete `handout/lab5/th1.c` and `th1_proto.h` from your own protocol sheet. The skeleton compiles; the
functions to write return `LIBUSB_ERROR_NOT_SUPPORTED`.

1. `th1_proto.h`, then `th1_decode()`: `test_decode` must pass, with no device.
2. `find_endpoint()`, `ctrl_out()`, `th1_get_status()`: `th1ctl info` works.
3. `report_done()` and `th1_stream()`.

**Criteria.**

- `SIGTERM` during `th1ctl stream` under Valgrind: no leak, exit code 0.
- After `gadget.sh down` during a stream, the program returns in less than one second.

**Usual mistakes.** Freeing transfers right after `libusb_cancel_transfer()`; forgetting that a resubmission can
fail; reading a report without checking its length.

## 30.6 Lab 6: `th1.ko` (60 min)

**Goal.** Complete `handout/lab6/kernel-host/th1.c`: `th1_probe()`, `th1_complete()`, `th1_retry()`, `th1_stop()` and
`th1_disconnect()`.

1. Write `probe()` in the four steps of Section 19.3, with an error path that undoes each step.
2. Write the handler from the status table of Section 7.10.
3. Load it on the **debug kernel**. Unplug during a stream.

**Criterion.** 50 unbind/bind cycles without a single kernel warning:

```
i=1-1:1.0; d=/sys/bus/usb/drivers/th1
for n in $(seq 50); do echo $i > $d/unbind; echo $i > $d/bind; done; dmesg | grep -E 'BUG|WARNING|KASAN'
```

**Usual mistakes.** `GFP_KERNEL` in the completion handler (`CONFIG_DEBUG_ATOMIC_SLEEP` reports it); hwmon registered
before the first `usb_submit_urb()`; `cancel_delayed_work_sync()` before `usb_poison_urb()`; an `usb_unpoison_urb()` without its poison;
`led_classdev_unregister()` while a process writes the LED (Section 19.8); a report buffer inside
`struct th1`.

## 30.7 Going further

- Replace hwmon by **IIO**, with a buffer and a trigger, and compare the two subsystems.
- Add autosuspend with remote wake-up, on both sides of the cable.
- Rewrite `th1.ko` in **Rust**: the kernel tree has a sample (`samples/rust/rust_driver_usb.rs`), and its limits are
  a subject in themselves.
- Move the gadget to a board with a real UDC, and record the same session with a hardware analyzer.
- Describe the TH-1 to syzkaller and fuzz `th1.ko`.

---

# Part VIII — Reference

# 31. Timeline

![Figure 31.1: USB specifications, the Linux stack, and landmark security events](diagrams/usb-timeline.svg)

The timeline of Figure 1.1 / 31.1, as a table, with the security events that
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

# 32. Reference Tables

## 32.1 Command cheat-sheet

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
# reverse engineering (examples/reverse)
usbdesc.py /sys/bus/usb/devices/X/descriptors ; requests.py IDLE --diff ACTION
fields.py CAPTURE --ep 81 ; tshark -X lua_script:th1.lua -r CAPTURE -Y th1
# forensics (examples/forensic)
journalctl -k -o short-iso | usb_history.py - ; sudo usb_acquire.sh /dev/sdX DIR
# gadget
modprobe dummy_hcd ; ls /sys/class/udc ; echo "" > /sys/kernel/config/usb_gadget/G/UDC
# control / secure
echo 0 | sudo tee /sys/bus/usb/devices/usbN/authorized_default
usbguard list-devices ; usbguard allow-device ID
# reset / power
usbreset /dev/bus/usb/BBB/DDD
echo on | sudo tee /sys/bus/usb/devices/X/power/control
```

## 32.2 Transfer types and class codes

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

## 32.3 Power tiers

| Standard | V | Max A | Max W |
|---|---|---|---|
| USB 2.0 | 5 | 0.5 | 2.5 |
| USB 3.x | 5 | 0.9 | 4.5 |
| BC1.2 | 5 | 1.5 | 7.5 |
| Type-C current | 5 | 1.5 / 3 | 7.5 / 15 |
| USB PD 3.0 | ≤20 | 5 | 100 |
| USB PD 3.1 EPR | ≤48 | 5 | 240 |

## 32.4 udev key quick-reference

| Key | Match |
|---|---|
| `SUBSYSTEM` / `SUBSYSTEMS` | this device / any parent subsystem (`usb`, `block`, `tty`, `net`) |
| `ATTR{f}` / `ATTRS{f}` | this device / any-parent sysfs attribute (`idVendor`, `serial`, `bDeviceClass`) |
| `KERNEL` / `KERNELS` | this / any-parent kernel name |
| `DRIVER` / `DRIVERS` | this / any-parent bound driver |
| `ENV{k}` | a device property (`ID_BUS`, `ID_USB_INTERFACES`, `DEVTYPE`) |
| `ACTION` | `add`, `remove`, `change`, `bind` |
| assign: `NAME` `SYMLINK+=` `OWNER` `GROUP` `MODE` `TAG+=` `ENV{}=` `RUN+=` `GOTO`/`LABEL` `OPTIONS` | |

## 32.5 USB CVE table

| CVE | Area | Fixed |
|---|---|---|
| CVE-2026-98232 (USB2Shell) | SCSI `scsi_cdl_enable` (storage) | 6.6.158 / 6.12.112 / 6.18.54 / 7.2.8 / 7.3+ |
| CVE-2026-63898 | `mct_u232` serial overflow | stable update |
| CVE-2023-52886 | `read_descriptors` race (usbcore) | 2023 stable |
| CVE-2019-19523…19537 | 15 class-driver bugs (incl. HID CVE-2019-19532) | 2019 stable |
| CVE-2017-16535 | BOS descriptor OOB (usbcore) | 2017 stable |
| CVE-2016-2384 | snd-usb-audio double free | 2016 stable |
| BadUSB (no CVE) | firmware masquerade / HID injection | authorization, not a patch |

## 32.6 Relevant kernel config and command line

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

# 33. Glossary

| Term | Definition |
|---|---|
| **ACM / NCM** | CDC classes for a serial port / an Ethernet link over USB |
| **BadUSB** | attack class: a device reprogrammed to present a malicious interface (usually a HID keyboard) |
| **BOS** | Binary device Object Store descriptor (SuperSpeed capabilities) |
| **Bulk-Only Transport (BOT)** | the classic mass-storage protocol: command (CBW), data, status (CSW) |
| **CC** | Configuration Channel pins on Type-C (role, orientation, PD) |
| **CDL** | Command Duration Limits (SCSI feature); the trigger of USB2Shell |
| **Completion handler** | function called in atomic context when an URB or a `usb_request` ends |
| **Composite device** | one device exposing several interfaces/drivers at once |
| **configfs** | the file system used to compose a gadget from user space |
| **Descriptor** | self-describing data a device reports (device/config/interface/endpoint/string) |
| **Dissector** | Wireshark module that decodes a protocol; can be written in Lua |
| **DRD / OTG** | Dual-Role Device / On-The-Go: a port that can be host or device |
| **dummy_hcd** | virtual host and device controllers connected together, for tests without hardware |
| **EHCI/OHCI/UHCI/xHCI** | USB host-controller interfaces (2.0 / 1.1 / 1.1 / all speeds) |
| **Endpoint** | a unidirectional data sink/source on a device; ep0 is control |
| **FunctionFS** | file system that lets a daemon implement a USB function |
| **Gadget** | Linux device-role framework (Linux *as* a USB device) |
| **HCD** | Host Controller Driver |
| **HID** | Human Interface Device class (keyboards, mice) |
| **IAD** | Interface Association Descriptor: groups the interfaces of one function in a composite device |
| **IOMMU** | I/O memory management unit; confines device DMA |
| **libcomposite** | kernel library that assembles gadget functions into a device |
| **PD** | USB Power Delivery (up to 240 W over CC) |
| **PHY** | physical-layer transceiver (UTMI/ULPI/PIPE) |
| **raw-gadget** | kernel interface for arbitrary device emulation / fuzzing |
| **STALL** | handshake by which a device refuses a request or signals a halted endpoint (`-EPIPE`) |
| **TT** | Transaction Translator in a hub (LS/FS under HS) |
| **UAS** | USB Attached SCSI (fast storage transport) |
| **UDC** | USB Device Controller (the device-side controller) |
| **URB** | USB Request Block — the kernel's unit of USB I/O |
| **usbfs** | the `/dev/bus/usb` character interface for user-space drivers |
| **usb_function** | kernel structure that implements one function of a gadget |
| **usbmon** | the kernel USB traffic-capture facility |
| **VID:PID** | Vendor ID : Product ID — a device's identity |
| **Write blocker** | device that lets a disk be read but not written, for evidence acquisition |
| **ZLP** | zero-length packet: marks the end of a transfer that is a multiple of `wMaxPacketSize` |

# 34. Bibliography and References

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

**Programming and reverse engineering**

- Gadget configfs: `https://docs.kernel.org/usb/gadget_configfs.html`; FunctionFS:
  `https://docs.kernel.org/usb/functionfs.html` and `functionfs-desc.html`; Raw Gadget:
  `https://docs.kernel.org/usb/raw-gadget.html`; usbmon:
  `https://docs.kernel.org/usb/usbmon.html`; HID-BPF: `https://docs.kernel.org/hid/hid-bpf.html`.
- hwmon and LED class: `https://docs.kernel.org/hwmon/hwmon-kernel-api.html`,
  `https://docs.kernel.org/leds/leds-class.html`.
- Kernel sources worth reading: `drivers/usb/usb-skeleton.c`,
  `drivers/usb/gadget/function/f_sourcesink.c`, `drivers/usb/gadget/udc/dummy_hcd.c`,
  `tools/usb/ffs-aio-example/`.
- libusb API: `https://libusb.sourceforge.io/api-1.0/`, in particular the pages on asynchronous
  I/O and on multi-threading; release 1.0.30:
  `https://github.com/libusb/libusb/releases/tag/v1.0.30`.
- Wireshark: USB capture set-up `https://wiki.wireshark.org/CaptureSetup/USB`, Lua API
  `https://www.wireshark.org/docs/wsdg_html_chunked/wsluarm.html`; USBPcap:
  `https://desowin.org/usbpcap/`; Packetry: `https://github.com/greatscottgadgets/packetry`.
- Test identifiers and identifiers for open hardware: `https://pid.codes`.
- France, *Code de la propriété intellectuelle*, article L. 122-6-1 (observation and
  decompilation for interoperability): `https://www.legifrance.gouv.fr`.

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

# Appendix A. Main Listings of the TH-1 Project

The listings are inserted from the source files when this document is built: they are the files that
were tested.

## A.1 The emulated device: `device-ffs/th1_ffs.c`

<!-- include-code: c ../examples/th1/device-ffs/th1_ffs.c -->

## A.2 The user-space library: `libusb/th1.c`

<!-- include-code: c ../examples/th1/libusb/th1.c -->

## A.3 The kernel driver, host side: `kernel-host/th1.c`

<!-- include-code: c ../examples/th1/kernel-host/th1.c -->

## A.4 The kernel gadget function: `kernel-gadget/f_th1.c`

<!-- include-code: c ../examples/th1/kernel-gadget/f_th1.c -->

## A.5 The gadget script: `scripts/gadget.sh`

<!-- include-code: bash ../examples/th1/scripts/gadget.sh -->

## A.6 The field analyser: `reverse/fields.py`

<!-- include-code: python ../examples/reverse/fields.py -->

*End of reference.*
