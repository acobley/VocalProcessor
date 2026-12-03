# VocalProcessor 1.0.0.0

Puts a voice through a device - telephone, mobile phone, loud hailer, AM,
ham and police radio, old TV and radio, and more - for macOS, as a **VST3**
and an **Audio Unit** effect. Free software under the GNU GPL, version 3 or
later.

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

## Installing

Download `VocalProcessor-1.0.0.0.pkg` and open it. The installer offers each
format separately:

    /Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3
    /Library/Audio/Plug-Ins/Components/VocalProcessor.component

Quit your DAW first - a running host holds the old copy open. Signed with a
Developer ID and notarised by Apple, so it installs without any
Privacy & Security detour.

Requires macOS 12 or later; runs natively on Apple silicon and Intel Macs.

## Things that will look like bugs and are not

* **The default patch does nothing.** Clean is a bit-identical
  pass-through. Pick a preset from your host's preset menu, or from the
  preset display at the top of the panel.
* **It is stereo in, stereo out only.** On a mono track, insert it where
  your host offers stereo effects, or put it on a stereo bus.

## Uninstalling

A `.pkg` never will, so:

```sh
sudo rm -rf /Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3
sudo rm -rf /Library/Audio/Plug-Ins/Components/VocalProcessor.component
```

## Checksum

```
SHA-256: 05d159f586f57c448bc4c9ff16b2c9866957178033cdb068c73fe0df62f09e01
```

---

Copyright 2026 A. E. Cobley. GNU GPL v3 or later; see `LICENSE`.
VST is a registered trademark of Steinberg Media Technologies GmbH.
