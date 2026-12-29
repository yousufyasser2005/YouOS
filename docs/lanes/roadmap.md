# Roadmap
A wave ends when both lanes have pushed their part. Do not start the next one early.

| Wave | System lane | Apps lane |
|---|---|---|
| 0 | Prepare the split | Only new, separate files: ZIP and image decoders with their own tests |
| 1 | FPU/SSE state first; atomic stages 2 and 3; faster small-file copy and `rm`; user heap; threads; SMP | ZIP in File Manager; more image formats; File Manager and Notepad leftovers; WAV player redesign; after FPU: MP3, FLAC |
| 2 | Networking (DHCP, DNS, sockets, TCP); windows for separate programs; small C library | Video (MP4, MKV, AVI, WebM); PDF viewer; full media player; Settings leftovers |
| 3 | Package format, install / remove backend, signing | Web browser (TLS, HTML, CSS, limited JavaScript); package installer GUI |
| 4 | **Real hardware, one lane only:** AHCI, NVMe, xHCI, UEFI, installer, VMware, e1000; then Wi-Fi, Bluetooth, GPS | (paused) |
| 5 | System updates: download, verify, apply, roll back | System updates page in Settings |

## Notes for the next roadmap
* **Widget panel: to be revisited** (his words, after S12). Include the CPU meter: he sees about 21-40% on an idle
  desktop and 70-100% briefly while something runs. Not investigated. Measure what keeps an idle desktop busy.
