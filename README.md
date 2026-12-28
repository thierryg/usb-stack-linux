# The Linux USB Stack — architecture, kernel drivers, tooling and security

A single, self-contained technical reference ("bible") on **USB under Linux**,
in the style of the Bluetooth-on-Linux and Wi-Fi-on-Linux handbooks: narrative
chapters, diagrams and sequence diagrams, runnable commands, and a reference
section.

Audience: **system engineers, kernel/embedded developers, security engineers /
DevSecOps, and CISOs/RSSIs**. Language: technical US English.

## What it covers

- **The bus & protocol** — history, topology, speeds, transfers, endpoints,
  descriptors, enumeration, and **connectors / power / electrical** (Type-A/B/C,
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
- **The device side** — gadget/configfs/FunctionFS, dummy_hcd, raw-gadget, USB/IP.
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

### Part IV — The Device Side and Programming

- [14. The Gadget Side: Making Linux a USB Device](docs/usb-stack-linux.md#14-the-gadget-side-making-linux-a-usb-device)
  - [14.1 configfs gadgets](docs/usb-stack-linux.md#141-configfs-gadgets)
  - [14.2 dummy_hcd and raw-gadget](docs/usb-stack-linux.md#142-dummy_hcd-and-raw-gadget)
  - [14.3 USB/IP — USB over a network](docs/usb-stack-linux.md#143-usbip--usb-over-a-network)
- [15. Programming USB](docs/usb-stack-linux.md#15-programming-usb)

### Part V — Security

- [16. Threat Model, Attacks and the USB CVE Catalog](docs/usb-stack-linux.md#16-threat-model-attacks-and-the-usb-cve-catalog)
  - [16.1 The threat model](docs/usb-stack-linux.md#161-the-threat-model)
  - [16.2 Attack classes without a CVE](docs/usb-stack-linux.md#162-attack-classes-without-a-cve)
  - [16.3 The kernel-bug CVE catalog (USB2Shell-style)](docs/usb-stack-linux.md#163-the-kernel-bug-cve-catalog-usb2shell-style)
  - [16.4 A trigger-surface survey script](docs/usb-stack-linux.md#164-a-trigger-surface-survey-script)
- [17. Securing USB on a Workstation](docs/usb-stack-linux.md#17-securing-usb-on-a-workstation)
  - [17.1 Device authorization (the core control)](docs/usb-stack-linux.md#171-device-authorization-the-core-control)
  - [17.2 USBGuard (policy-driven allow-listing)](docs/usb-stack-linux.md#172-usbguard-policy-driven-allow-listing)
  - [17.3 Class-driver reduction](docs/usb-stack-linux.md#173-class-driver-reduction)
  - [17.4 udev policy](docs/usb-stack-linux.md#174-udev-policy)
  - [17.5 DMA defence for USB4 / Thunderbolt](docs/usb-stack-linux.md#175-dma-defence-for-usb4--thunderbolt)
  - [17.6 Firmware, physical and monitoring](docs/usb-stack-linux.md#176-firmware-physical-and-monitoring)
  - [17.7 A workstation hardening checklist](docs/usb-stack-linux.md#177-a-workstation-hardening-checklist)
- [18. Scanning an External USB Key Before Use](docs/usb-stack-linux.md#18-scanning-an-external-usb-key-before-use)
  - [18.1 Golden rules](docs/usb-stack-linux.md#181-golden-rules)
  - [18.2 Disable auto-mount, then mount safely](docs/usb-stack-linux.md#182-disable-auto-mount-then-mount-safely)
  - [18.3 Inspect the structure](docs/usb-stack-linux.md#183-inspect-the-structure)
  - [18.4 Scan for malware](docs/usb-stack-linux.md#184-scan-for-malware)
  - [18.5 One-way sanitisation: CIRCLean](docs/usb-stack-linux.md#185-one-way-sanitisation-circlean)
  - [18.6 What scanning cannot catch](docs/usb-stack-linux.md#186-what-scanning-cannot-catch)
  - [18.7 Procedure summary](docs/usb-stack-linux.md#187-procedure-summary)
- [19. Case Study: USB2Shell (CVE-2026-98232)](docs/usb-stack-linux.md#19-case-study-usb2shell-cve-2026-98232)
  - [19.1 What it is](docs/usb-stack-linux.md#191-what-it-is)
  - [19.2 Why it matters](docs/usb-stack-linux.md#192-why-it-matters)
  - [19.3 Affected and fixed](docs/usb-stack-linux.md#193-affected-and-fixed)
  - [19.4 Checking exposure](docs/usb-stack-linux.md#194-checking-exposure)
  - [19.5 Fix and mitigate](docs/usb-stack-linux.md#195-fix-and-mitigate)
- [20. usbkill — Anti-Forensic Kill-Switch](docs/usb-stack-linux.md#20-usbkill--anti-forensic-kill-switch)
  - [20.1 The idea](docs/usb-stack-linux.md#201-the-idea)
  - [20.2 Caveats](docs/usb-stack-linux.md#202-caveats)
  - [20.3 A safe, minimal re-implementation](docs/usb-stack-linux.md#203-a-safe-minimal-re-implementation)
- [21. A Catalog of Useful USB Projects](docs/usb-stack-linux.md#21-a-catalog-of-useful-usb-projects)

### Part VI — Reference

- [22. Timeline](docs/usb-stack-linux.md#22-timeline)
- [23. Reference Tables](docs/usb-stack-linux.md#23-reference-tables)
  - [23.1 Command cheat-sheet](docs/usb-stack-linux.md#231-command-cheat-sheet)
  - [23.2 Transfer types and class codes](docs/usb-stack-linux.md#232-transfer-types-and-class-codes)
  - [23.3 Power tiers](docs/usb-stack-linux.md#233-power-tiers)
  - [23.4 udev key quick-reference](docs/usb-stack-linux.md#234-udev-key-quick-reference)
  - [23.5 USB CVE table](docs/usb-stack-linux.md#235-usb-cve-table)
  - [23.6 Relevant kernel config and command line](docs/usb-stack-linux.md#236-relevant-kernel-config-and-command-line)
- [24. Glossary](docs/usb-stack-linux.md#24-glossary)
- [25. Bibliography and References](docs/usb-stack-linux.md#25-bibliography-and-references)

## Example scripts (`examples/`)

| Path | What |
|---|---|
| `shell/usb-recon.sh` | read-only USB inventory (tree, sysfs, authorization policy) |
| `udev/90-usb-example.rules` | annotated catalog of USB udev rules (naming, access, power, security) |
| `security/usb-cve-check.sh` | read-only trigger-surface survey mapping loaded class drivers → CVE families |
| `security/usb2shell-check.sh` | compact read-only exposure check for CVE-2026-98232 |
| `security/usbkill-mini.py` | minimal, safe-by-default USB change watcher (log/lock; no destructive actions) |

## Build

```sh
docs/build-pdf.sh
```

Pipeline: Graphviz renders `docs/diagrams/*.dot`, `mkseq.py` renders
`docs/diagrams/*.seq`, the `<!-- include-code -->` directives inline the example
scripts, pandoc produces a self-contained HTML, then headless Chrome/Chromium
(or WeasyPrint) prints the PDF. Requirements: `pandoc`, `graphviz` (`dot`),
`python3`, and `google-chrome`/`chromium` or `weasyprint`; DejaVu fonts.

Output: `docs/usb-stack-linux.pdf` (66 pages, 19 diagrams).

## Related

- `usb2shell` — the CVE-2026-98232 defensive report and full audit script.
- `usbkill` — upstream anti-forensic kill-switch (github.com/hephaest0s/usbkill).
