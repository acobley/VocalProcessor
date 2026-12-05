# VocalProcessor 1.1.0.0

Puts a voice through a device - telephone, mobile phone, loud hailer, AM,
ham and police radio, old TV and radio, and more - for macOS and Windows,
as a **VST3** and, on the Mac, an **Audio Unit** effect. Free software under the GNU GPL, version 3 or
later.

## What is new in 1.1.0.0

* **Megaphone feedback howl.** Two new knobs in the SPEAKER section, **Howl**
  and **Howl Pitch** (500 Hz - 4 kHz), make the loud hailer's
  microphone-to-horn feedback: a ring that builds when the voice pushes,
  pitched near the knob but steered by the speaker's own peaks, and held by
  a limiter so it never runs away. Off in every preset until you turn it up.
* **Speaker impulse responses.** A new **Type** switch in the SPEAKER section
  chooses between the modelled speaker and an **IR** loaded with the panel's
  **LOAD** button: any WAV or AIFF up to half a second, mono or stereo, at any
  sample rate. It plays with no added latency, is level-matched so switching
  Model / IR compares the sound and not the loudness, and is saved inside your
  session, so a project sounds the same on another machine without the file.
  The speaker's rattle, horn, Amount and the new howl all work with an IR; Size,
  Box and Modes belong to the model, so they dim while an IR plays. Two IRs
  come with the plug-in - **Transistor Radio** and **PA Horn** - in a
  `Speaker IRs` folder inside the plug-in, which is where LOAD opens.
* **A sixteenth preset: Broken Mixing Desk.** Somebody spilled tea in it: the
  bass has gone, the wet op-amps clip lopsided, a corroded contact crackles
  in time with the voice and now and then cuts out, and the earth hums.
* **Freq Shift no longer ticks through 0 Hz.** Sweeping Freq Shift across
  exactly zero used to switch the shifter out with a small tick; it now fades.
* **The LPC vocoder level checked at every rate.** The reported 5 dB loss at
  96 kHz turned out to be in the test signal, not the plug-in; the vocoder
  presets are level-matched at 44.1 to 192 kHz.

Presets and sessions saved by earlier versions load exactly as before; the
new controls start Off (Howl) and Model (Type).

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

Download `VocalProcessor-1.1.0.0.pkg` and open it. The installer offers each
format separately:

    /Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3
    /Library/Audio/Plug-Ins/Components/VocalProcessor.component

It installs over earlier versions. Quit your DAW first - a running host
holds the old copy open. Signed with a Developer ID and notarised by Apple,
so it installs without any Privacy & Security detour.

Requires **macOS 12 or later**; runs natively on Apple silicon and Intel Macs.

## Installing on Windows

Download `VocalProcessor-1.1.0.0-windows-setup.exe` and run it. It installs
the plug-in into

    C:\Program Files\Common Files\VST3\VocalProcessor.vst3

over any earlier copy, and adds an uninstaller (Settings > Apps). Quit your
DAW first, then rescan plug-ins. The installer is not signed by a certificate
Windows knows, so SmartScreen may say "Windows protected your PC": choose
**More info**, then **Run anyway**.

Or, without the installer: download `VocalProcessor-1.1.0.0-windows-vst3.zip`,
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
SHA-256: 6361ce69adc01cce5b2cd2a4d0a0e359b48ae644f48a18370116811663212bca
```

---

Copyright 2026 A. E. Cobley. GNU GPL v3 or later; see `LICENSE`.
VST is a registered trademark of Steinberg Media Technologies GmbH.
