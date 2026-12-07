# VocalProcessor 1.1.2.0

Puts a voice through a device - telephone, mobile phone, loud hailer, AM,
ham and police radio, old TV and radio, and more - for macOS and Windows,
as a **VST3** and, on the Mac, an **Audio Unit** effect. Free software under the GNU GPL, version 3 or
later.

## What is new in 1.1.2.0

* **VST3: presets picked on the panel now apply in Ableton Live**
  (previously the plug-in sounded bypassed there). Live never passed the
  panel's preset pick on to the audio side, so the knobs moved but the
  sound stayed on Clean. The panel now also sends the pick straight to the
  audio side; in hosts that already passed it on, it is applied once, as
  before. The Audio Unit is unchanged.

Presets and sessions saved by earlier versions load exactly as before. No
controls were added or changed.

## What it is

One fixed chain of twelve blocks plus a noise layer:

    Input > Pre-filter > Leveller > Drive > Modulator > Codec (+ vocoder)
          > Transmission > (+ Noise & squelch) > Speaker > Post-filter
          > Space > Output

Every effect is a factory preset of that chain, and every knob is there to
take it further. **Sixteen factory presets**: Clean, Telephone Line, Mobile
Phone, Loud Hailer, AM Radio, Ham Radio, Police Radio (FM), Police Radio
(Digital), Old TV, Old Radio, Mission Control, Gramophone 78, Ring-Mod Robot,
Drive-Thru Intercom, Channel Vocoder Robot and Broken Mixing Desk. Each is level-matched to its
input, so switching between them compares the sound, not the loudness, and
switching crossfades rather than clicking.

## Installing on a Mac

Download `VocalProcessor-1.1.2.0.pkg` and open it. The installer offers each
format separately:

    /Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3
    /Library/Audio/Plug-Ins/Components/VocalProcessor.component

It installs over earlier versions. Quit your DAW first - a running host
holds the old copy open. Signed with a Developer ID and notarised by Apple,
so it installs without any Privacy & Security detour.

Requires **macOS 12 or later**; runs natively on Apple silicon and Intel Macs.

## Installing on Windows

Download `VocalProcessor-1.1.2.0-windows-setup.exe` and run it. It installs
the plug-in into

    C:\Program Files\Common Files\VST3\VocalProcessor.vst3

over any earlier copy, and adds an uninstaller (Settings > Apps). Quit your
DAW first, then rescan plug-ins. The installer is not signed by a certificate
Windows knows, so SmartScreen may say "Windows protected your PC": choose
**More info**, then **Run anyway**.

Or, without the installer: download `VocalProcessor-1.1.2.0-windows-vst3.zip`,
unzip it, and copy the whole `VocalProcessor.vst3` **folder** (not just the
file inside it) to `C:\Program Files\Common Files\VST3`. If Windows blocked
the download, right-click the zip > Properties > **Unblock** before unzipping.

Requires **64-bit Windows 10 or 11**.

## Things that will look like bugs and are not

* **The default patch does nothing.** Clean is a bit-identical
  pass-through. Pick a preset from your host's preset menu, or from the
  preset display at the top of the panel.
* **It is stereo in, stereo out only.** On a mono track, insert it where
  your host offers stereo effects, or put it on a stereo bus.

## Uninstalling

On Windows, from Settings > Apps (or delete the `VocalProcessor.vst3` folder
if you copied it in by hand). On the Mac a `.pkg` never will, so:

```sh
sudo rm -rf /Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3
sudo rm -rf /Library/Audio/Plug-Ins/Components/VocalProcessor.component
```

## Checksum (Mac package)

```
SHA-256: 58fd203a3c9ec46c524e6e0225c70fa260a00e7392dff4d37808a065669a98a8
```

---

Copyright 2026 A. E. Cobley. GNU GPL v3 or later; see `LICENSE`.
VST is a registered trademark of Steinberg Media Technologies GmbH.
