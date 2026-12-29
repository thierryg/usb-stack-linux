# The Linux USB Stack — architecture, drivers, reverse engineering, forensics and security

A single, self-contained technical reference ("bible") on **USB under Linux**,
in the style of the Bluetooth-on-Linux and Wi-Fi-on-Linux handbooks: narrative
chapters, diagrams and sequence diagrams, runnable commands, and a reference
section. It is also a **two-day course** with six labs, built around a complete
project that needs no hardware: both ends of the cable run in a virtual machine.

Audience: **system engineers, kernel/embedded developers, security engineers /
DevSecOps, and CISOs/RSSIs**. Language: technical US English.

## What it covers

- **The bus & protocol** — history, topology, speeds, transfers, endpoints,
  descriptors, **classification of devices** (class triplets, composite and compound
  devices, speed, role, exposure), enumeration, and **connectors / power / electrical** (Type-A/B/C,
  voltage, current, PD up to 240 W, security capabilities per type).
- **The kernel stack & drivers in depth** — usbcore, the driver model and URBs,
  HCDs (xhci/ehci/…), the hub driver, every class driver (storage/uas, usbhid,
  snd-usb-audio, uvcvideo, serial, net, btusb), usbfs/usbmon, quirks, power
  management; plus the **hardware chain** (controller rings/DMA, PHY, hubs/TT,
  IOMMU) and the full hardware → kernel → udev path.
- **Tooling** — enumerate/investigate (`lsusb`, `usb-devices`, `udevadm`,
  `usbhid-dump`, `sg3_utils`…), graphical tools, **udev** (rule structure + a
  large catalog of known USB rules), and **capturing traffic** four ways:
  usbmon + Wireshark/tshark, **ftrace**, **eBPF/bpftrace**, and hardware
  analyzers / Facedancer / Raw Gadget / usbrply.
- **Reverse engineering** — Wireshark and tshark method and filters, a Lua dissector,
  HID report descriptors, and scripts to compare captures, guess fields and
  checksums, and replay requests.
- **The device side** — gadget/configfs/FunctionFS, kernel functions, dummy_hcd,
  raw-gadget, USB/IP.
- **libusb** — synchronous and asynchronous transfers, threads, hotplug, packaging.
- **A complete project (TH-1)** — from an unknown device to a protocol sheet, a libusb
  driver, a kernel driver (hwmon, LED) and a kernel gadget, tested under KASAN/lockdep.
- **Forensics** — evidence collection, connection history, disk acquisition,
  recovering keystrokes and files from a USB capture.
- **Security** — threat model, a **USB CVE catalog** (USB2Shell CVE-2026-98232,
  CVE-2016-2384, CVE-2017-16535, CVE-2019-19523…19537, CVE-2023-52886,
  CVE-2026-63898, BadUSB, Thunderspy/DMA), **hardening a workstation**
  (authorization, USBGuard, class-driver reduction, IOMMU/Thunderbolt, BIOS),
  **scanning a USB key before use**, and case studies of **usb2shell** and
  **usbkill**.
- **Reference** — timeline, cheat-sheets, tables, a udev-key reference, a CVE
  table, a **glossary** and a **bibliography**.

## Contents

Links open the matching section of [`docs/usb-stack-linux.md`](docs/usb-stack-linux.md); the same book is available as a
[PDF](docs/usb-stack-linux.pdf).

- [About This Edition](docs/usb-stack-linux.md#about-this-edition)

### Part I — The Bus and the Protocol

- [1. A Short History of USB](docs/usb-stack-linux.md#1-a-short-history-of-usb)
- [2. Architecture and Topology](docs/usb-stack-linux.md#2-architecture-and-topology)
  - [2.1 Hosts, hubs and devices](docs/usb-stack-linux.md#21-hosts-hubs-and-devices)
  - [2.2 Speeds and signalling](docs/usb-stack-linux.md#22-speeds-and-signalling)
  - [2.3 Roles, Type-C, Power Delivery and USB4](docs/usb-stack-linux.md#23-roles-type-c-power-delivery-and-usb4)
- [3. The USB Protocol](docs/usb-stack-linux.md#3-the-usb-protocol)
  - [3.1 Endpoints and transfer types](docs/usb-stack-linux.md#31-endpoints-and-transfer-types)
  - [3.2 A control transfer](docs/usb-stack-linux.md#32-a-control-transfer)
  - [3.3 The descriptor hierarchy](docs/usb-stack-linux.md#33-the-descriptor-hierarchy)
  - [3.4 Class codes](docs/usb-stack-linux.md#34-class-codes)
  - [3.5 Packet sizes and polling intervals](docs/usb-stack-linux.md#35-packet-sizes-and-polling-intervals)
  - [3.6 Reading bmRequestType](docs/usb-stack-linux.md#36-reading-bmrequesttype)
  - [3.7 What can go wrong on the bus](docs/usb-stack-linux.md#37-what-can-go-wrong-on-the-bus)
  - [3.8 Classifying USB devices](docs/usb-stack-linux.md#38-classifying-usb-devices)
- [4. Enumeration: What Happens When You Plug In](docs/usb-stack-linux.md#4-enumeration-what-happens-when-you-plug-in)
- [5. Connectors, Power and Electrical Characteristics](docs/usb-stack-linux.md#5-connectors-power-and-electrical-characteristics)
  - [5.1 The connector families](docs/usb-stack-linux.md#51-the-connector-families)
  - [5.2 Type-C: 24 pins and why it is different](docs/usb-stack-linux.md#52-type-c-24-pins-and-why-it-is-different)
  - [5.3 Voltage, current and power](docs/usb-stack-linux.md#53-voltage-current-and-power)
  - [5.4 Security capabilities and risks by type](docs/usb-stack-linux.md#54-security-capabilities-and-risks-by-type)

### Part II — The Linux Kernel USB Stack

- [6. The Stack at a Glance](docs/usb-stack-linux.md#6-the-stack-at-a-glance)
- [7. Kernel Drivers and Bricks in Depth](docs/usb-stack-linux.md#7-kernel-drivers-and-bricks-in-depth)
  - [7.1 usbcore and the driver model](docs/usb-stack-linux.md#71-usbcore-and-the-driver-model)
  - [7.2 The URB — the unit of USB I/O](docs/usb-stack-linux.md#72-the-urb--the-unit-of-usb-io)
  - [7.3 Host Controller Drivers (HCDs)](docs/usb-stack-linux.md#73-host-controller-drivers-hcds)
  - [7.4 The hub driver](docs/usb-stack-linux.md#74-the-hub-driver)
  - [7.5 The class and function drivers](docs/usb-stack-linux.md#75-the-class-and-function-drivers)
  - [7.6 usbfs, usbmon and debug bricks](docs/usb-stack-linux.md#76-usbfs-usbmon-and-debug-bricks)
  - [7.7 Quirks and module parameters](docs/usb-stack-linux.md#77-quirks-and-module-parameters)
  - [7.8 Power management](docs/usb-stack-linux.md#78-power-management)
  - [7.9 How the bricks fit for a plugged-in flash drive](docs/usb-stack-linux.md#79-how-the-bricks-fit-for-a-plugged-in-flash-drive)
  - [7.10 The life of an URB](docs/usb-stack-linux.md#710-the-life-of-an-urb)
  - [7.11 Matching, dynamic identifiers and manual binding](docs/usb-stack-linux.md#711-matching-dynamic-identifiers-and-manual-binding)
  - [7.12 Dual-role controllers on a SoC](docs/usb-stack-linux.md#712-dual-role-controllers-on-a-soc)
  - [7.13 Do you need to write a driver?](docs/usb-stack-linux.md#713-do-you-need-to-write-a-driver)
- [8. USB Hardware and How the System Drives It](docs/usb-stack-linux.md#8-usb-hardware-and-how-the-system-drives-it)
  - [8.1 The host controller (xHCI) up close](docs/usb-stack-linux.md#81-the-host-controller-xhci-up-close)
  - [8.2 PHYs and signalling](docs/usb-stack-linux.md#82-phys-and-signalling)
  - [8.3 Hubs and transaction translators](docs/usb-stack-linux.md#83-hubs-and-transaction-translators)
  - [8.4 DMA, the IOMMU and the USB4/Thunderbolt surface](docs/usb-stack-linux.md#84-dma-the-iommu-and-the-usb4thunderbolt-surface)
  - [8.5 From electrical event to /dev node — the whole path](docs/usb-stack-linux.md#85-from-electrical-event-to-dev-node--the-whole-path)

### Part III — Enumerating, Investigating and Capturing

- [9. The sysfs, procfs and debugfs Windows](docs/usb-stack-linux.md#9-the-sysfs-procfs-and-debugfs-windows)
  - [9.1 /sys/bus/usb — the device model](docs/usb-stack-linux.md#91-sysbususb--the-device-model)
  - [9.2 usbfs: /dev/bus/usb](docs/usb-stack-linux.md#92-usbfs-devbususb)
  - [9.3 debugfs](docs/usb-stack-linux.md#93-debugfs)
  - [9.4 procfs (legacy)](docs/usb-stack-linux.md#94-procfs-legacy)
- [10. Enumerating and Investigating From User Space](docs/usb-stack-linux.md#10-enumerating-and-investigating-from-user-space)
  - [10.1 The core: usbutils](docs/usb-stack-linux.md#101-the-core-usbutils)
  - [10.2 Live event watching](docs/usb-stack-linux.md#102-live-event-watching)
  - [10.3 Device-specific investigation](docs/usb-stack-linux.md#103-device-specific-investigation)
  - [10.4 A read-only recon script](docs/usb-stack-linux.md#104-a-read-only-recon-script)
- [11. Graphical and External Tools](docs/usb-stack-linux.md#11-graphical-and-external-tools)
- [12. udev and USB Device Management](docs/usb-stack-linux.md#12-udev-and-usb-device-management)
  - [12.1 How it works](docs/usb-stack-linux.md#121-how-it-works)
  - [12.2 Rule structure — match keys and operators](docs/usb-stack-linux.md#122-rule-structure--match-keys-and-operators)
  - [12.3 Finding the keys for a device](docs/usb-stack-linux.md#123-finding-the-keys-for-a-device)
  - [12.4 A catalog of USB udev rules](docs/usb-stack-linux.md#124-a-catalog-of-usb-udev-rules)
  - [12.5 Patterns worth internalising](docs/usb-stack-linux.md#125-patterns-worth-internalising)
- [13. Capturing and Tracing USB Traffic](docs/usb-stack-linux.md#13-capturing-and-tracing-usb-traffic)
  - [13.1 usbmon + Wireshark/tshark (the default)](docs/usb-stack-linux.md#131-usbmon--wiresharktshark-the-default)
  - [13.2 USBPcap (Windows) and ViewSB](docs/usb-stack-linux.md#132-usbpcap-windows-and-viewsb)
  - [13.3 ftrace: tracepoints and function tracing](docs/usb-stack-linux.md#133-ftrace-tracepoints-and-function-tracing)
  - [13.4 eBPF / bpftrace](docs/usb-stack-linux.md#134-ebpf--bpftrace)
  - [13.5 Hardware analyzers (the wire)](docs/usb-stack-linux.md#135-hardware-analyzers-the-wire)
  - [13.6 Device emulation and MITM: Facedancer and Raw Gadget](docs/usb-stack-linux.md#136-device-emulation-and-mitm-facedancer-and-raw-gadget)
  - [13.7 Replaying a capture: usbrply](docs/usb-stack-linux.md#137-replaying-a-capture-usbrply)
  - [13.8 Which technique to use](docs/usb-stack-linux.md#138-which-technique-to-use)
- [14. The Reverse-Engineering and Frame-Inspection Toolbox](docs/usb-stack-linux.md#14-the-reverse-engineering-and-frame-inspection-toolbox)
  - [14.1 Which tool for which layer](docs/usb-stack-linux.md#141-which-tool-for-which-layer)
  - [14.2 Recording a good capture](docs/usb-stack-linux.md#142-recording-a-good-capture)
  - [14.3 The text interface, for a quick look](docs/usb-stack-linux.md#143-the-text-interface-for-a-quick-look)
  - [14.4 Wireshark: from the window to the answer](docs/usb-stack-linux.md#144-wireshark-from-the-window-to-the-answer)
  - [14.5 tshark: the same thing in a script](docs/usb-stack-linux.md#145-tshark-the-same-thing-in-a-script)
  - [14.6 Writing a dissector in Lua](docs/usb-stack-linux.md#146-writing-a-dissector-in-lua)
  - [14.7 The course's reverse-engineering scripts](docs/usb-stack-linux.md#147-the-courses-reverse-engineering-scripts)
  - [14.8 HID devices](docs/usb-stack-linux.md#148-hid-devices)
  - [14.9 Looking inside the vendor's software](docs/usb-stack-linux.md#149-looking-inside-the-vendors-software)
  - [14.10 Hardware: seeing the packets](docs/usb-stack-linux.md#1410-hardware-seeing-the-packets)
  - [14.11 The legal frame](docs/usb-stack-linux.md#1411-the-legal-frame)

### Part IV — The Device Side and User-Space Programming

- [15. The Gadget Side: Making Linux a USB Device](docs/usb-stack-linux.md#15-the-gadget-side-making-linux-a-usb-device)
  - [15.1 Four places where USB code lives](docs/usb-stack-linux.md#151-four-places-where-usb-code-lives)
  - [15.2 Which approach for a gadget](docs/usb-stack-linux.md#152-which-approach-for-a-gadget)
  - [15.3 The UDC and dummy_hcd](docs/usb-stack-linux.md#153-the-udc-and-dummy_hcd)
  - [15.4 A composite gadget with configfs, step by step](docs/usb-stack-linux.md#154-a-composite-gadget-with-configfs-step-by-step)
  - [15.5 FunctionFS: a USB function in user space](docs/usb-stack-linux.md#155-functionfs-a-usb-function-in-user-space)
  - [15.6 The kernel way: usb_function](docs/usb-stack-linux.md#156-the-kernel-way-usb_function)
  - [15.7 A gadget in a product](docs/usb-stack-linux.md#157-a-gadget-in-a-product)
  - [15.8 Raw Gadget](docs/usb-stack-linux.md#158-raw-gadget)
  - [15.9 USB/IP: USB over a network](docs/usb-stack-linux.md#159-usbip-usb-over-a-network)
- [16. Programming USB in User Space: libusb](docs/usb-stack-linux.md#16-programming-usb-in-user-space-libusb)
  - [16.1 The API on one page](docs/usb-stack-linux.md#161-the-api-on-one-page)
  - [16.2 Finding and opening a device](docs/usb-stack-linux.md#162-finding-and-opening-a-device)
  - [16.3 Synchronous transfers](docs/usb-stack-linux.md#163-synchronous-transfers)
  - [16.4 Asynchronous transfers](docs/usb-stack-linux.md#164-asynchronous-transfers)
  - [16.5 Event handling and threads](docs/usb-stack-linux.md#165-event-handling-and-threads)
  - [16.6 Hotplug](docs/usb-stack-linux.md#166-hotplug)
  - [16.7 The same thing in Python](docs/usb-stack-linux.md#167-the-same-thing-in-python)
  - [16.8 Checklist](docs/usb-stack-linux.md#168-checklist)

### Part V — A Complete Project: From an Unknown Device to a Kernel Driver

- [17. Reverse Engineering the TH-1](docs/usb-stack-linux.md#17-reverse-engineering-the-th-1)
  - [17.1 Step 1: static introspection](docs/usb-stack-linux.md#171-step-1-static-introspection)
  - [17.2 Step 2: capture, one action at a time](docs/usb-stack-linux.md#172-step-2-capture-one-action-at-a-time)
  - [17.3 Step 3: decode the answer to request 01](docs/usb-stack-linux.md#173-step-3-decode-the-answer-to-request-01)
  - [17.4 Step 4: decode the reports](docs/usb-stack-linux.md#174-step-4-decode-the-reports)
  - [17.5 Step 5: the protocol sheet](docs/usb-stack-linux.md#175-step-5-the-protocol-sheet)
- [18. The User-Space Driver, with libusb](docs/usb-stack-linux.md#18-the-user-space-driver-with-libusb)
  - [18.1 The interface of the library](docs/usb-stack-linux.md#181-the-interface-of-the-library)
  - [18.2 Commands and decoding](docs/usb-stack-linux.md#182-commands-and-decoding)
  - [18.3 A stream that stops cleanly](docs/usb-stack-linux.md#183-a-stream-that-stops-cleanly)
  - [18.4 In use](docs/usb-stack-linux.md#184-in-use)
  - [18.5 Packaging](docs/usb-stack-linux.md#185-packaging)
- [19. The Kernel Driver, Host Side](docs/usb-stack-linux.md#19-the-kernel-driver-host-side)
  - [19.1 Should this driver be in the kernel?](docs/usb-stack-linux.md#191-should-this-driver-be-in-the-kernel)
  - [19.2 From libusb to the kernel, line by line](docs/usb-stack-linux.md#192-from-libusb-to-the-kernel-line-by-line)
  - [19.3 probe(): validate, allocate, talk, publish](docs/usb-stack-linux.md#193-probe-validate-allocate-talk-publish)
  - [19.4 The completion handler and locking](docs/usb-stack-linux.md#194-the-completion-handler-and-locking)
  - [19.5 Errors, retry and stop](docs/usb-stack-linux.md#195-errors-retry-and-stop)
  - [19.6 hwmon and the LED class](docs/usb-stack-linux.md#196-hwmon-and-the-led-class)
  - [19.7 Power management and reset](docs/usb-stack-linux.md#197-power-management-and-reset)
  - [19.8 disconnect() and lifetimes](docs/usb-stack-linux.md#198-disconnect-and-lifetimes)
- [20. The Kernel Gadget Function](docs/usb-stack-linux.md#20-the-kernel-gadget-function)
  - [20.1 From FunctionFS to usb_function](docs/usb-stack-linux.md#201-from-functionfs-to-usb_function)
  - [20.2 Descriptors and bind()](docs/usb-stack-linux.md#202-descriptors-and-bind)
  - [20.3 Periodic transmission](docs/usb-stack-linux.md#203-periodic-transmission)
  - [20.4 Vendor requests and configfs attributes](docs/usb-stack-linux.md#204-vendor-requests-and-configfs-attributes)
  - [20.5 Both ends in the kernel](docs/usb-stack-linux.md#205-both-ends-in-the-kernel)
- [21. Debugging, Performance and Robustness](docs/usb-stack-linux.md#21-debugging-performance-and-robustness)
  - [21.1 Which tool for which question](docs/usb-stack-linux.md#211-which-tool-for-which-question)
  - [21.2 The debug kernel is part of the job](docs/usb-stack-linux.md#212-the-debug-kernel-is-part-of-the-job)
  - [21.3 Performance](docs/usb-stack-linux.md#213-performance)
  - [21.4 Fault injection](docs/usb-stack-linux.md#214-fault-injection)
  - [21.5 Security of drivers and gadgets](docs/usb-stack-linux.md#215-security-of-drivers-and-gadgets)

### Part VI — Security

- [22. Threat Model, Attacks and the USB CVE Catalog](docs/usb-stack-linux.md#22-threat-model-attacks-and-the-usb-cve-catalog)
  - [22.1 The threat model](docs/usb-stack-linux.md#221-the-threat-model)
  - [22.2 Attack classes without a CVE](docs/usb-stack-linux.md#222-attack-classes-without-a-cve)
  - [22.3 The kernel-bug CVE catalog (USB2Shell-style)](docs/usb-stack-linux.md#223-the-kernel-bug-cve-catalog-usb2shell-style)
  - [22.4 A trigger-surface survey script](docs/usb-stack-linux.md#224-a-trigger-surface-survey-script)
- [23. Securing USB on a Workstation](docs/usb-stack-linux.md#23-securing-usb-on-a-workstation)
  - [23.1 Device authorization (the core control)](docs/usb-stack-linux.md#231-device-authorization-the-core-control)
  - [23.2 USBGuard (policy-driven allow-listing)](docs/usb-stack-linux.md#232-usbguard-policy-driven-allow-listing)
  - [23.3 Class-driver reduction](docs/usb-stack-linux.md#233-class-driver-reduction)
  - [23.4 udev policy](docs/usb-stack-linux.md#234-udev-policy)
  - [23.5 DMA defence for USB4 / Thunderbolt](docs/usb-stack-linux.md#235-dma-defence-for-usb4--thunderbolt)
  - [23.6 Firmware, physical and monitoring](docs/usb-stack-linux.md#236-firmware-physical-and-monitoring)
  - [23.7 A workstation hardening checklist](docs/usb-stack-linux.md#237-a-workstation-hardening-checklist)
- [24. Scanning an External USB Key Before Use](docs/usb-stack-linux.md#24-scanning-an-external-usb-key-before-use)
  - [24.1 Golden rules](docs/usb-stack-linux.md#241-golden-rules)
  - [24.2 Disable auto-mount, then mount safely](docs/usb-stack-linux.md#242-disable-auto-mount-then-mount-safely)
  - [24.3 Inspect the structure](docs/usb-stack-linux.md#243-inspect-the-structure)
  - [24.4 Scan for malware](docs/usb-stack-linux.md#244-scan-for-malware)
  - [24.5 One-way sanitisation: CIRCLean](docs/usb-stack-linux.md#245-one-way-sanitisation-circlean)
  - [24.6 What scanning cannot catch](docs/usb-stack-linux.md#246-what-scanning-cannot-catch)
  - [24.7 Procedure summary](docs/usb-stack-linux.md#247-procedure-summary)
- [25. Case Study: USB2Shell (CVE-2026-98232)](docs/usb-stack-linux.md#25-case-study-usb2shell-cve-2026-98232)
  - [25.1 What it is](docs/usb-stack-linux.md#251-what-it-is)
  - [25.2 Why it matters](docs/usb-stack-linux.md#252-why-it-matters)
  - [25.3 Affected and fixed](docs/usb-stack-linux.md#253-affected-and-fixed)
  - [25.4 Checking exposure](docs/usb-stack-linux.md#254-checking-exposure)
  - [25.5 Fix and mitigate](docs/usb-stack-linux.md#255-fix-and-mitigate)
- [26. usbkill — Anti-Forensic Kill-Switch](docs/usb-stack-linux.md#26-usbkill--anti-forensic-kill-switch)
  - [26.1 The idea](docs/usb-stack-linux.md#261-the-idea)
  - [26.2 Caveats](docs/usb-stack-linux.md#262-caveats)
  - [26.3 A safe, minimal re-implementation](docs/usb-stack-linux.md#263-a-safe-minimal-re-implementation)
- [27. A Catalog of Useful USB Projects](docs/usb-stack-linux.md#27-a-catalog-of-useful-usb-projects)
- [28. USB Forensics on Linux](docs/usb-stack-linux.md#28-usb-forensics-on-linux)
  - [28.1 Where a USB device leaves traces](docs/usb-stack-linux.md#281-where-a-usb-device-leaves-traces)
  - [28.2 Volatile data first](docs/usb-stack-linux.md#282-volatile-data-first)
  - [28.3 The history of connections](docs/usb-stack-linux.md#283-the-history-of-connections)
  - [28.4 Acquiring a USB disk](docs/usb-stack-linux.md#284-acquiring-a-usb-disk)
  - [28.5 Keystrokes in a capture: was it a human?](docs/usb-stack-linux.md#285-keystrokes-in-a-capture-was-it-a-human)
  - [28.6 Which files were copied? Rebuilding a disk from its traffic](docs/usb-stack-linux.md#286-which-files-were-copied-rebuilding-a-disk-from-its-traffic)
  - [28.7 From traces to protection](docs/usb-stack-linux.md#287-from-traces-to-protection)

### Part VII — The Course

- [29. A Two-Day Course: Schedule and Lab Bench](docs/usb-stack-linux.md#29-a-two-day-course-schedule-and-lab-bench)
  - [29.1 Audience and objective](docs/usb-stack-linux.md#291-audience-and-objective)
  - [29.2 Schedule](docs/usb-stack-linux.md#292-schedule)
  - [29.3 The lab bench](docs/usb-stack-linux.md#293-the-lab-bench)
  - [29.4 What was tested](docs/usb-stack-linux.md#294-what-was-tested)
- [30. The Six Labs](docs/usb-stack-linux.md#30-the-six-labs)
  - [30.1 Lab 1: who drives what (15 min)](docs/usb-stack-linux.md#301-lab-1-who-drives-what-15-min)
  - [30.2 Lab 2: a composite gadget (30 min)](docs/usb-stack-linux.md#302-lab-2-a-composite-gadget-30-min)
  - [30.3 Lab 3: libusb throughput (30 min)](docs/usb-stack-linux.md#303-lab-3-libusb-throughput-30-min)
  - [30.4 Lab 4: find the protocol of the TH-1 (45 min)](docs/usb-stack-linux.md#304-lab-4-find-the-protocol-of-the-th-1-45-min)
  - [30.5 Lab 5: write libth1 (45 min)](docs/usb-stack-linux.md#305-lab-5-write-libth1-45-min)
  - [30.6 Lab 6: th1.ko (60 min)](docs/usb-stack-linux.md#306-lab-6-th1ko-60-min)
  - [30.7 Going further](docs/usb-stack-linux.md#307-going-further)

### Part VIII — Reference

- [31. Timeline](docs/usb-stack-linux.md#31-timeline)
- [32. Reference Tables](docs/usb-stack-linux.md#32-reference-tables)
  - [32.1 Command cheat-sheet](docs/usb-stack-linux.md#321-command-cheat-sheet)
  - [32.2 Transfer types and class codes](docs/usb-stack-linux.md#322-transfer-types-and-class-codes)
  - [32.3 Power tiers](docs/usb-stack-linux.md#323-power-tiers)
  - [32.4 udev key quick-reference](docs/usb-stack-linux.md#324-udev-key-quick-reference)
  - [32.5 USB CVE table](docs/usb-stack-linux.md#325-usb-cve-table)
  - [32.6 Relevant kernel config and command line](docs/usb-stack-linux.md#326-relevant-kernel-config-and-command-line)
- [33. Glossary](docs/usb-stack-linux.md#33-glossary)
- [34. Bibliography and References](docs/usb-stack-linux.md#34-bibliography-and-references)
- [Appendix A. Main Listings of the TH-1 Project](docs/usb-stack-linux.md#appendix-a-main-listings-of-the-th-1-project)
  - [A.1 The emulated device: device-ffs/th1_ffs.c](docs/usb-stack-linux.md#a1-the-emulated-device-device-ffsth1_ffsc)
  - [A.2 The user-space library: libusb/th1.c](docs/usb-stack-linux.md#a2-the-user-space-library-libusbth1c)
  - [A.3 The kernel driver, host side: kernel-host/th1.c](docs/usb-stack-linux.md#a3-the-kernel-driver-host-side-kernel-hostth1c)
  - [A.4 The kernel gadget function: kernel-gadget/f_th1.c](docs/usb-stack-linux.md#a4-the-kernel-gadget-function-kernel-gadgetf_th1c)
  - [A.5 The gadget script: scripts/gadget.sh](docs/usb-stack-linux.md#a5-the-gadget-script-scriptsgadgetsh)
  - [A.6 The field analyser: reverse/fields.py](docs/usb-stack-linux.md#a6-the-field-analyser-reversefieldspy)

## Example scripts (`examples/`)

| Path | What |
|---|---|
| `th1/` | the project: emulated device, libusb driver, kernel driver, gadget function, labs, VM test bench ([README](examples/th1/README.md)) |
| `reverse/` | capture reader, device classifier, descriptor checker, request comparison, field and checksum analysis, HID decoder, replay generator, Wireshark dissector ([README](examples/reverse/README.md)) |
| `forensic/` | evidence collection, connection history, disk acquisition, keystroke and mass-storage recovery ([README](examples/forensic/README.md)) |
| `shell/usb-recon.sh` | read-only USB inventory (tree, sysfs, authorization policy) |
| `udev/90-usb-example.rules` | annotated catalog of USB udev rules (naming, access, power, security) |
| `security/usb-cve-check.sh` | read-only trigger-surface survey mapping loaded class drivers → CVE families |
| `security/usb2shell-check.sh` | compact read-only exposure check for CVE-2026-98232 |
| `security/usbkill-mini.py` | minimal, safe-by-default USB change watcher (log/lock; no destructive actions) |

## Run the project

```sh
cd examples/th1
lab/lab.sh setup          # Docker image, kernel, programs and modules, in ~/.cache/usb-lab
lab/lab.sh vm             # a shell in the VM
lab/lab.sh test           # every test
```

Requirements: Docker, `qemu-system-x86_64` and `/dev/kvm`. Section 29.4 of the book lists
what was tested and what was not.

## Build

```sh
docs/build-pdf.sh
```

Pipeline: Graphviz renders `docs/diagrams/*.dot`, `mkseq.py` renders
`docs/diagrams/*.seq`, the `<!-- include-code -->` directives inline the example
scripts, pandoc produces a self-contained HTML, then headless Chrome/Chromium
(or WeasyPrint) prints the PDF. Requirements: `pandoc`, `graphviz` (`dot`),
`python3`, and `google-chrome`/`chromium` or `weasyprint`; DejaVu fonts.

Output: `docs/usb-stack-linux.pdf` (158 pages, 26 diagrams).

## Related

- `usb2shell` — the CVE-2026-98232 defensive report and full audit script.
- `usbkill` — upstream anti-forensic kill-switch (github.com/hephaest0s/usbkill).
