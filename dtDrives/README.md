# dtDrives — Native OSF/Motif Removable Media Mounter & Netlink Automounter for CDE

Pairs a native C11 / OSF Motif 2.3 removable storage manager (`cde-drives` / `dtDrives`) with a zero-polling `AF_NETLINK` (`NETLINK_KOBJECT_UEVENT`) background automounter daemon (`cde-automount`). Mounts, unmounts, safe-ejects (`udisksctl power-off`), and opens USB drives and SD/MMC cards directly in CDE `dtfile`.

## Installation

```bash
./install.sh
```
