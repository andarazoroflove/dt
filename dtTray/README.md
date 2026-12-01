# dtTray — Native CDE Front Panel Embedded System Tray & Live Perfmeter

Embeds a double-buffered X11/Motif mini system tray and live scrolling CPU/Memory `perfmeter` directly into the bottom row of the CDE Front Panel `Switch` area beneath workspace buttons `[ One ]` and `[ Two ]`, resolving bevel shading directly from CDE's active `ColorServer` / `Xrm` palette.

## Controls
1. **Wi-Fi Status Icon** — Left-click launches `dtWifi`; Right-click launches `dtWWAN`.
2. **Bluetooth Icon** — Left-click launches `dtBluetooth`; Middle/Right-click toggles Bluetooth power.
3. **Audio Volume Icon** — Left-click launches `dtAudio`; Right/Middle-click toggles mute; Scroll wheel adjusts volume `±5%`.
4. **Battery % & AC Indicator** — Shows live charge % and AC state; Click launches `dtPower`.
5. **Live Perfmeter Strip-Chart** — Real-time CPU + RAM graph; Click launches `dtPerf`.

## Installation

```bash
./install.sh
```
