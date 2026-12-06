# VocalProcessor 1.1.1.0

Puts a voice through a device - telephone, mobile phone, loud hailer, AM,
ham and police radio, old TV and radio, and more - for macOS and Windows,
as a **VST3** and, on the Mac, an **Audio Unit** effect. Free software under the GNU GPL, version 3 or
later.

## What is new in 1.1.1.0

* **An About box.** Click **VOCAL PROCESSOR** at the top left of the panel to
  see the version, the build, whether it is running as a VST3 or an Audio
  Unit, the host, the sample rate, channels and block size, and where the
  plug-in was loaded from. Click anywhere, or press Esc, to close it.
* **A cleaner square carrier in the MODULATOR.** With **Carrier Shape**
  turned up, the squared-off carrier used to fold harmonics back below
  Nyquist (aliasing at about -22 dB with a 3 kHz carrier). It is now built
  only from harmonics that fit, so it sounds the same without the aliasing.
  No factory preset uses Carrier Shape, so the presets sound exactly as
  before.
* **Checked: denormals.** A new test runs every preset, and a patch with
  every tail and loop turned on, through 20 seconds of silence after the
  voice: no denormal numbers and no extra CPU in the silent tail.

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

Download `VocalProcessor-1.1.1.0.pkg` and open it. The installer offers each
format separately:

    /Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3
    /Library/Audio/Plug-Ins/Components/VocalProcessor.component

It installs over earlier versions. Quit your DAW first - a running host
holds the old copy open. Signed with a Developer ID and notarised by Apple,
so it installs without any Privacy & Security detour.

Requires **macOS 12 or later**; runs natively on Apple silicon and Intel Macs.

## Installing on Windows

Download `VocalProcessor-1.1.1.0-windows-setup.exe` and run it. It installs
the plug-in into

    C:\Program Files\Common Files\VST3\VocalProcessor.vst3

over any earlier copy, and adds an uninstaller (Settings > Apps). Quit your
DAW first, then rescan plug-ins. The installer is not signed by a certificate
Windows knows, so SmartScreen may say "Windows protected your PC": choose
**More info**, then **Run anyway**.

Or, without the installer: download `VocalProcessor-1.1.1.0-windows-vst3.zip`,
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
SHA-256: a18849b22221eac424a8361fec733d952ff0901fb402cf84d271c32139925a85
```

---

Copyright 2026 A. E. Cobley. GNU GPL v3 or later; see `LICENSE`.
VST is a registered trademark of Steinberg Media Technologies GmbH.
