# VocalProcessor 1.0.2.0

Puts a voice through a device - telephone, mobile phone, loud hailer, AM,
ham and police radio, old TV and radio, and more - for macOS and Windows,
as a **VST3** and, on the Mac, an **Audio Unit** effect. Free software under the GNU GPL, version 3 or
later.

## What is new in 1.0.2.0

* **Windows.** VocalProcessor is now released for 64-bit Windows as well as
  the Mac, from the same sources: a VST3 with an installer, or as a plain
  zip.
* **A click switching the Codec on, fixed.** Turning the Codec on from Off
  could skip setting up its filters on Windows, giving a loud click and an
  unfiltered codec. It was found while testing the Windows build; the same
  guard now holds on every system. Presets and saved sessions load exactly
  as before.

## What it is

One fixed chain of twelve blocks plus a noise layer:

    Input > Pre-filter > Leveller > Drive > Modulator > Codec (+ vocoder)
          > Transmission > (+ Noise & squelch) > Speaker > Post-filter
          > Space > Output

Every effect is a factory preset of that chain, and every knob is there to
take it further. **Fifteen factory presets**: Clean, Telephone Line, Mobile
Phone, Loud Hailer, AM Radio, Ham Radio, Police Radio (FM), Police Radio
(Digital), Old TV, Old Radio, Mission Control, Gramophone 78, Ring-Mod Robot,
Drive-Thru Intercom and Channel Vocoder Robot. Each is level-matched to its
input, so switching between them compares the sound, not the loudness, and
switching crossfades rather than clicking.

## Installing on a Mac

Download `VocalProcessor-1.0.2.0.pkg` and open it. The installer offers each
format separately:

    /Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3
    /Library/Audio/Plug-Ins/Components/VocalProcessor.component

It installs over earlier versions. Quit your DAW first - a running host
holds the old copy open. Signed with a Developer ID and notarised by Apple,
so it installs without any Privacy & Security detour.

Requires **macOS 12 or later**; runs natively on Apple silicon and Intel Macs.

## Installing on Windows

Download `VocalProcessor-1.0.2.0-windows-setup.exe` and run it. It installs
the plug-in into

    C:\Program Files\Common Files\VST3\VocalProcessor.vst3

over any earlier copy, and adds an uninstaller (Settings > Apps). Quit your
DAW first, then rescan plug-ins. The installer is not signed by a certificate
Windows knows, so SmartScreen may say "Windows protected your PC": choose
**More info**, then **Run anyway**.

Or, without the installer: download `VocalProcessor-1.0.2.0-windows-vst3.zip`,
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
SHA-256: 56202429e847186d3e1d8add8f087a4ff372788a71abe8828b88d2c633bb6019
```

---

Copyright 2026 A. E. Cobley. GNU GPL v3 or later; see `LICENSE`.
VST is a registered trademark of Steinberg Media Technologies GmbH.
