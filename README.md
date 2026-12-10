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
