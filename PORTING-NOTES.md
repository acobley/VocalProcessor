# VocalProcessor: engineering notes

A new plug-in, not a port: there was no DXi. It was scaffolded from
`vst3-port-template` (the `blank-vst3-plugin` recipe) and built to the
design sketch "Vocal Processor Chain"
(https://claude.ai/artifact/15SP4PpGHZM3TWjGhRyQVq). This file records what
was decided, what was measured, and what was deliberately left out.

---

## 1. Decisions

| Question | Answer | Why |
|---|---|---|
| Effect or instrument | **Effect**, `aufx`, `PlugType::kFxDistortion` | It processes its input; no event bus |
| Bus layout | **Stereo in, stereo out only** | The design's suggestion. `setBusArrangements` accepts exactly that, and `au-info.plist` lists exactly `2/2` - the template's extra `1/1` was removed so auval and the VST3 agree |
| Name and codes | `VocalProcessor`, manufacturer `AECo`, subtype **`VoPr`** | `AECo` is shared by all the AE Cobley plug-ins; the subtype is new. Checked against every `au-info.plist` under `~/DXi-DEv`: SpyB, SDub, FTrn, VcFl, WVnl, SmDr, FDrm, MLud, Prj6, SiSy are taken, VoPr is not |
| Editor | **The black panel** (added 26 Nov 2026) | After R2Synth's Polivoks-style design, in the 70s sci-fi lettering. See section 11 |
| Folder | `~/DXi-DEv/VocalProcessor` | As asked, rather than the usual `<Name>-VSTi` |

## 2. Permanent identity

Never change any of these after a build ships - hosts store them in
projects.

| What | Value | Where |
|---|---|---|
| Processor UID | `34307FD1 3E266E97 D52ADBE2 433BE457` | `source/VocalProcessorIDs.h` |
| Controller UID | `339A509B 5E40BA8F C11FC826 C4B99CA0` | same |
| AU | `aufx VoPr AECo`, name `AE Cobley: VocalProcessor` | `resource/au-info.plist` |
| Bundle ids | `audio.vocalprocessor.vst3`, `audio.vocalprocessor.audiounit` | `CMakeLists.txt` |
| VST3 vendor | `AE Cobley` (no full stops - REAPER cuts an AU name at one) | `version.h`, `CMakeLists.txt` |
| Parameter ids | 0-75, plus `kBypass` 1000 and `kProgram` 1001 | `source/VocalProcessorParams.h` - **append, never insert** |
| Preset list id | 1 | `VocalProcessorIDs.h` |

## 3. Structure

| File | Holds | SDK? |
|---|---|---|
| `VocalProcessorParams.*` | the table: three ranges per parameter, tapers, display and parsing | no |
| `VocalProcessorDsp.*` | the chain | no |
| `DspBlocks.h` | biquad, one-pole, delay line, smoother, random, SpyBand's envelope follower and `clean`/`bounded` | no |
| `VoiceDetector.*` | talk gate; SpyBand's voiced/unvoiced detector | no |
| `SpeechVocoder.*` | LPC vocoder and the SpyBand-style filter-bank "robot" | no |
| `VocalProcessorPresets.*` | the 15 factory presets | no |
| `DenormalGuard.h` | SpyBand's flush-to-zero guard, namespace renamed | no |
| `VocalProcessorProcessor.*`, `Controller.*`, `Entry.cpp`, `IDs.h`, `version.h` | VST3 plumbing | yes |

**Why the DSP is SDK-free.** It builds with plain `c++ -std=c++17`, so
`tests/DspTests.cpp` tests the actual sound code before anything is built,
and because VST3 splits processor from controller, anything both need -
the parameter mappings, the preset table - lives in one SDK-free place
both call. The processor applies a factory preset to the sound and the
controller applies the same preset to the displayed values, from the
same table, so they cannot disagree.

### The three ranges

Normalised (host), plain (what the user sees), internal (what the DSP is
handed). Internal equals plain everywhere **except percentages**, which
reach the DSP as fractions: 0..100 % becomes 0..1 and -100..+100 % becomes
-1..+1. Frequencies and times use a **log taper**, so the controller does
not use the SDK's `RangeParameter` (which assumes a straight line); it uses
`TableParameter`, which asks the table for `toPlain`, `toNormalized`, the
display text and the parsing. Units go into the value text ("300 Hz"),
with an empty units field, so an off low cut reads "Off" and not "Off Hz".

## 4. What reuses SpyBand (read only; nothing in SpyBand-VSTi was modified)

- **NaN and denormal guards**: `clean()` and `bounded()` on every piece of
  recursive state, `finiteOr0()` on the audio itself (input non-finite
  values become silence), and `ScopedFlushDenormals` around `process()`.
  `clean()` is deliberately *not* used on the audio path because it zeroes
  values below 1e-30, which would break the bit-identical pass-through.
- **Envelope follower**: `CSpyBand::setEnvChar` / `envFollow`, as
  `EnvelopeFollower`. Used by the leveller, drive sag, talk gate, vocoder
  bands and voiced detector.
- **Voiced/unvoiced detector**: 600 Hz low pass and 5800 Hz high pass, two
  cascaded each with SpyBand's one-octave alpha, its followers at
  SpyBand's default 13.5 ms / 6 ms, sensitivity 0.2, and SpyBand's
  debounce (3 ms to unvoiced, 6 ms to voiced). It picks the vocoder's
  excitation: pulses or noise.
- **Filter bank**: SpyBand's constant 0 dB-peak cookbook bandpass, two per
  band (its "Medium" slope), became the vocoder's second mode, **Robot**:
  a channel vocoder with the voice as modulator and a PolyBLEP sawtooth at
  Robot Pitch (noise while unvoiced) as carrier.

## 5. The chain, as built

The design's twelve blocks in the design's order, each **skipped** (not
merely set to unity) at its neutral value, so the default patch is a
pass-through to the bit. Control rate is 32 samples: smoothers (20 ms) and
filter coefficients update there; gains (input, trim, mix, width) ramp per
sample between control steps.

Choices the design left open, and what was chosen:

- **Pre-filter slopes** are Butterworth cascades (6 = one first-order
  section, 12/24/48 = 1/2/4 biquads); Corner Resonance multiplies the Q of
  the highest-Q section by up to 6. Changing a slope resets that filter.
- **Leveller** is linked, feed-forward, 6 dB soft knee, with **automatic
  make-up that brings a -12 dBFS input back to -12 dBFS**. Without it the
  AGC presets (-30 dB threshold, 8:1) lose 15 dB. What is below the
  threshold therefore rises, which is how broadcast AGC sounds.
- **Drive** has **full make-up** (-Drive dB after the shaper): a small
  signal passes at unity, so Drive changes the character and not the
  level of quiet passages. A 10 Hz DC blocker follows the shaper (bias and
  Rectify make DC). Sag: an envelope (5 ms / 150 ms) on the drive's input
  adds up to 3x the drive gain and +0.3 of bias, and pulls the output down
  by up to 1/2.5. Tilt: an 800 Hz split, up to 12 dB of bass or treble
  before the shaper, the inverse after. Drive, Sag and Tilt do nothing
  while Drive is 0 dB and Bias 0 %.
  **The curve runs at 4x with first-order ADAA** (added 2026-11-28 after
  THE_LAB found a spur 6.7 dB under a 10 kHz tone). Up/down sampling is two
  polyphase IIR half-bands per direction (`HalfBand` in DspBlocks.h, HIIR's
  design formulae): 4 coefficients at transition 0.1 for 1x<->2x, 3 at 0.25
  for 2x<->4x. Gain, bias and make-up are all applied at 4x, and the ADAA's
  remembered argument is re-scaled when gain or bias moves, or every control
  step would leave a tick. Cost, measured: aliasing below 16 kHz from
  -16..+5 dB to -47..-90 dB re the loudest harmonic (Rectify and Fold worst);
  what is left folds into 19-24 kHz from the half-band's transition band;
  ~2.8 samples group delay at 1 kHz, 7 at 20 kHz; -0.47 dB at 20 kHz; about
  110 ns/sample more CPU. Because of the delay the block fades in and out
  over 5 ms instead of cutting (a cut steps ~2.7x the signal's own slope).
- **Modulator**: AM gain is `1 - depth(1 - c)/2`, ring is
  `(1 - depth) + depth c`, morphed by AM-Ring. Carrier Shape blends the sine
  towards `tanh(20 sin)/tanh(20)`, which since 6 Dec 2026 is summed from its
  own odd harmonics (exact Fourier series, 69 terms to -110 dB). Harmonics are
  at full weight below 0.40 fs and faded out by 0.45 fs. Evaluating the curve
  per sample had aliased at -22 dB with a 3 kHz carrier; the result is now
  below -170 dB (`testCarrierAliasing`). The frequency shifter is a
  Niemitalo 90-degree allpass pair.
- **Codec**: order is vocoder, anti-alias filter, sample and hold,
  companding and quantising, reconstruction filter. Anti-alias moves both
  4th-order filters from 0.45 x the codec rate (100 %) up to 0.49 x the
  host rate (0 %, which lets the aliasing through). Companding is mu-law
  with mu from 0 to 255.
- **Transmission**: fade is a smooth random level, gain `1 - depth x u`.
  Fade selectivity adds two peaking cuts (up to -30 and -20 dB, Q 2.5) that
  drift from 300 Hz to 4.8 kHz on their own random at the fade rate, and
  dig deeper as the fade deepens. Dropouts are Poisson with 2 ms ramps;
  fill is silence, noise (white, 6 dB under the RMS of the signal it replaces - a 1 ms / 60 ms
  envelope frozen during the dropout - so FM "picket fencing"; it was a fixed
  -20 dBFS until THE_LAB, 2026-11-28, showed it 35 dB over the hiss on silence) or hold
  (loops the last 20 ms). Wobble is a modulated delay,
  `A(1 - cos wt)` with `A = depth / (2 pi rate)`, so it is exactly zero at
  rest.
- **Noise**: added after transmission, before the speaker. Noise Follow
  (+ rides with the voice, - fills the gaps) applies to hiss, crackle, hum
  and whistle, not to the beep or the squelch tail. The talk gate opens at
  -42 dBFS and closes 220 ms after the input falls below -48 dBFS, on the
  **dry** input, so Input Gain does not move it. On close: the beep (150
  ms) then the squelch tail. "Start and end" plays the beep at the pitch on
  open and at 2475/2525 of it on close, which is Quindar's spacing.
  Whistle keying is a random morse generator at a 70 ms dit.
- **Feedback howl** (added 5 Dec 2026, ids 73-74): the speaker's cone
  output (model or IR, by Amount; before the rattle and the horn, whose
  resonances fed back sustained or smothered it) comes round to the
  speaker's input about 6 ms later (rounded to whole periods of Howl
  Pitch, 500 Hz-4 kHz), through a Q 4 band at the pitch. The loop gain is
  sqrt(Howl) x (0.75 + 0.6 x voice), voice being the level at the speaker
  (10/120 ms follower, full at -22 dBFS): loud words tip it past 1 from
  Howl 55 %, and it dies in about a quarter second when they stop. The
  loop is divided by the largest gain band x speaker reach over
  150 Hz-8 kHz (so the speaker's peaks steer the note, a quiet loop
  still dies, and a speaker weak at the pitch is made up by up to
  18 dB). A tanh limiter inside the loop holds the ring under -6 dBFS
  at the speaker's input; the speaker can lift it by up to ~3 dB. Off by default and
  in every preset; cleared when it starts from Off and when fully
  bypassed. Tested by `testHowl` at 44.1-192 kHz.
- **Speaker IR** (added 5 Dec 2026, id 75 Speaker Type: Model / IR;
  `source/SpeakerIr.*`): a WAV or AIFF (PCM 8-32 bit, float, AIFC
  sowt/fl32/fl64; first two channels; cut at 0.5 s) replaces the modelled
  cone and box - rattle and horn still follow, Speaker Amount still
  blends. The editor reads the file, the controller sends it to the
  processor as one binary IMessage, and the IR's samples go into the
  session after the preset index (appended, so older builds still read
  new sessions). The processor resamples it to the host rate
  (windowed sinc), normalises it to 0 dB over 100 Hz-8 kHz, and
  convolves with ZERO LATENCY: 64 direct taps, then 64- and 1024-sample
  FFT partitions, each starting as many taps in as its block delays.
  Kernels are built off the audio thread and handed over by pointer; one
  is freed only after the audio thread acknowledges a newer one. Model
  <-> IR, and swapping IRs while heard, fade through the model over 5 ms
  each way. Two modelled IRs live in `resource/speaker-irs/` (made by
  `tools/make-speaker-irs.cpp`). The build copies them into the .vst3 at
  `Contents/Resources/Speaker IRs`, so the Mac .pkg (and the AU, which
  embeds the .vst3), the Windows installer and the Windows zip all carry
  them with no installer changes. LOAD opens that folder, found from the
  plug-in binary's own path (`irFolder()` in the editor), or the folder of
  the last IR loaded while the host runs. The response screen shows the IR's
  response when Type is IR; Size, Box and Modes are dimmed while an IR
  plays. Tested by `testSpeakerIr`.
- Version bumped to **1.1.0.0** (AU 0x00010100) for the howl, the speaker
  IR loader, the Freq Shift fix and the Broken Mixing Desk preset (new
  parameters, so the minor number moves); notes in
  `installer/release-notes-1.1.0.0.md`.
- Version bumped to **1.1.1.0** (AU 0x00010101) for the About box and the
  band-limited Carrier Shape square; notes in `installer/release-notes-1.1.1.0.md`.
- Version bumped to **1.1.2.0** (AU 0x00010102) for the VST3 preset fix in
  Ableton Live (`PresetHandoff`); notes in `installer/release-notes-1.1.2.0.md`.
- **Speaker**: cone resonance `1600 / size` Hz as a high pass whose Q rises
  with Box; box colour a peak at `5000 / size` Hz, up to +9 dB; top end a
  low pass at `9000 (10 / size)^0.4` Hz. Modes add two peaks at
  `9000 / size^0.6` Hz and 1.83 times that, up to +10 and +7 dB, sharper as
  the control rises. Horn is a damped comb whose length is the round trip
  of the horn at 343 m/s, normalised by `sqrt(1 - fb^2)`. Rattle is noise
  riding on whatever exceeds 0.2 of full scale, high-passed at 1.5 kHz.
- **Post-filter** is fixed at 12 dB/oct.
- **Space**: echo up to 800 ms with a 4 kHz damped feedback; Room is a
  Schroeder room (four combs 11.7-17.4 ms, two allpasses), the right
  channel's delays stretched 3.7 %.
- **Output**: width (mid/side), then mix against the **clean dry input**,
  then trim. Bypass crossfades over 10 ms.

### The vocoder

Both modes run at an internal rate near 11 kHz (44.1 and 48 kHz decimate
by 4, 96 kHz by 9), behind 4th-order Butterworth filters at 0.42 of that
rate. Neither adds latency: the frame that shapes the output is always the
one just finished.

LPC: every Frame (10-40 ms) a Hann-windowed autocorrelation (2 frames
long, at least 256 samples), white-noise correction 1.0001 and a 60 Hz lag
window, Levinson-Durbin to Order poles, reflection coefficients quantised
to 31 levels in the arcsine domain and capped at 0.985, gain from the
residual's RMS, pitch from the centre-clipped residual's autocorrelation
(60-400 Hz, voiced when the peak exceeds 0.25 and SpyBand's detector
agrees). Synthesis is a lattice, so the frame-to-frame coefficient steps -
the "watery" artefact - cannot make it unstable.

Robot: Order is the number of bands (4-20, log-spaced 150 Hz to 4.5 kHz),
Frame is the band envelopes' release, Robot Pitch the carrier. Its output
is level-matched to the voice by two slow followers.

## 6. Additions beyond the design's 0-70

Appended, per the rules: **71 Vocoder Mode** (LPC / Robot) and **72 Robot
Pitch** (40-400 Hz, 100 default), for the SpyBand filter-bank mode.

## 7. Factory presets

Fifteen, as a VST3 program list behind `kProgram` (1001). Steinberg's AU
wrapper turns that into AU factory presets. Each preset is the design
card's values, plus the emulation check's fixes:

| Preset | Additions used |
|---|---|
| Clean | (everything neutral) |
| Telephone Line | drive sag 25 % |
| Mobile Phone | LPC vocoder 35 %, dropouts filled with hold |
| Loud Hailer | drive sag 40 %, speaker modes 60 % |
| AM Radio | fade selectivity 50 % |
| Ham Radio | fade selectivity 70 %, whistle keying 70 % |
| Police Radio (FM) | dropout fill noise (picket fencing) |
| Police Radio (Digital) | **new**: LPC vocoder 100 %, hold dropouts, key-up beep, no squelch tail |
| Old TV | speaker modes 50 % |
| Old Radio | drive sag 50 %, tilt -40 (bass breaks up first) |
| Mission Control, Gramophone 78, Ring-Mod Robot, Drive-Thru Intercom | as the cards |
| Channel Vocoder Robot | **new**: the Robot mode, 16 bands at 90 Hz |

**THE AU PRESET INDEX TRAP.** The wrapper's `NewFactoryPresetSet` sends the
program parameter as `index / count`, not the VST3 `index / (count - 1)`.
Decoding with `round(v * (count - 1))` picks the preset *below* the one
chosen near the top of an AU host's menu. `presetIndexFromNormalized`
decodes both conventions (`floor(v * count + 1e-4)`, clamped), and
`tools/au-preset-check.cpp` proves it end to end.

**ProgramList::getParameter() is not used**: it builds its parameter with
null units, the null-string crash the template warns of. The controller
makes its own `StringListParameter`.

### Output level

Measured by `DspTests` on a synthetic voice (120 Hz glottal pulses through
changing formants, an "s" every third syllable, then a second of silence):
peak -12.0 dBFS, RMS -30.1 dBFS. **The default patch comes out at exactly
-12.00 dBFS peak - unity, and bit-identical.** Each preset's Output Trim
was then set so its RMS lands within 0.3 dB of the input's:

| Preset | Trim | Peak out | RMS vs in |
|---|---:|---:|---:|
| Clean | 0 | -12.0 | 0.0 |
| Telephone Line | -7.5 | -15.4 | -0.2 |
| Mobile Phone | -5.5 | -14.6 | -0.2 |
| Loud Hailer | -1 | -16.1 | -0.1 |
| AM Radio | -6 | -18.2 | 0.0 |
| Ham Radio | 0 | -16.9 | -0.2 |
| Police Radio (FM) | -6 | -17.8 | 0.0 |
| Police Radio (Digital) | -7.5 | -11.8 | -0.2 |
| Old TV | -4.5 | -16.2 | +0.1 |
| Old Radio | 0 | -17.5 | +0.3 |
| Mission Control | -11 | -16.8 | -0.2 |
| Gramophone 78 | 0 | -15.8 | +0.2 |
| Ring-Mod Robot | +4.5 | -11.6 | 0.0 |
| Drive-Thru Intercom | -6 | -17.6 | +0.2 |
| Channel Vocoder Robot | +2 | -15.3 | -0.1 |

Re-run the tests and update the trims if any block's gain changes. The
trims scale the noise layer too, so a preset's hiss sits that much below
the card's figure.

## 8. Deliberately left out

- **No `processContextRequirements`.** Nothing is tempo-synced. If an LFO
  ever is, add `processContextRequirements.needTempo ()` in the processor's
  constructor (the comment marks the place) - otherwise the tempo reads
  120 in every host and the validator just prints "- None".
- **One processor/controller message pair: which preset is playing.**
  Automating Preset reaches the processor, but many VST3 hosts never tell
  the controller, so the panel's name stayed put (2026-11-29). The editor's
  60 ms timer asks (`requestProgram`), the processor answers from
  `notify()`, and the controller moves the name and knobs only when the
  answer CHANGES - never a performEdit, so no automation is written. A
  message sent from `process()` is discarded by the host's connection
  proxy; see `VocalProcessorIDs.h`.
- **Changing settings without clicks** (2026-11-29). A preset change is a
  30 ms raised-cosine crossfade between two Dsps (`Engine` in
  VocalProcessorDsp.h): the incoming preset is reset, warmed on the last
  50 ms of input, and the old one plays on until the fade ends; a preset
  asked for mid-fade waits for it. Gliding every parameter instead clicked
  in 54 of 210 preset pairs (up to +24 dB); now the worst of the 210 is
  +0.8 dB. Low/High Cut, Post Low/High Cut and Codec Rate never glide to or
  from Off: going to Off the block holds its last setting and fades out over
  5 ms (`BlockFade`), coming from Off it jumps to the setting and fades in
  (these clicked +4 to +20 dB). Echo Time no longer glides - a gliding delay
  is a pitch sweep (+23 dB) - it crossfades between two taps over 30 ms.
  Low Cut Slope still resets its filter when moved on its own (+4 dB); in a
  preset change the crossfade hides it.
- **Only the Drive is oversampled.** The ring modulator, frequency shifter and
  codec are not; the codec's aliasing is its point.
- From the design's own list: no station-bleed sidechain. (The megaphone
  feedback howl was added on 5 Dec 2026, ids 73-74, and the speaker
  impulse-response loader the same day, id 75 - see the Speaker notes.)
- The talk gate's thresholds are fixed, not parameters.

Cleared 5 Dec 2026: "the LPC vocoder runs about 5 dB quiet at 96 kHz" was
the test signal, not the vocoder. The synthetic voice's 's' was all the
noise above 4 kHz, so at 96 kHz most of its energy sat above 20 kHz, where
no speech codec (and no voice) has any. The vocoder works at about 11 kHz
at every host rate and so is band-limited at about 4.6 kHz everywhere;
with the 's' kept to 4-9 kHz it reads -0.2 to -0.7 dB at 44.1 to 96 kHz
and -1.5 dB at 192 kHz, and `testLpc` now checks all five rates within
1.5 dB of each other. No DSP change.

Fixed 5 Dec 2026: moving Freq Shift through exactly 0 Hz used to switch the
shifter out, which ticked (+21 dB third-difference over steady when parked
at 0 and moved off again). The Hilbert pair is two allpass chains, so the
shifter at 0 Hz is not a wire and no delay can match it. Now the shift
glides onto 0, the shifter fades out over 5 ms still running at 0 Hz, and
fades in from cleared state as the shift leaves 0. No added latency; at
rest on 0 the path is bit-identical to before. Tested by
`testFreqShiftThroughZero`.

## 9. Verification, as run on Andy's Mac (26 Nov 2026, Xcode 27.2)

```sh
tests/run-tests.sh                       # 2064 checks, 0 failures
./setup-xcode.sh --no-open
cmake --build build --config Release     # BUILD SUCCEEDED; Steinberg validator 47 passed, 0 failed
auval -v aufx VoPr AECo                  # AU VALIDATION SUCCEEDED
c++ -std=c++17 tools/au-preset-check.cpp -framework AudioToolbox \
    -framework CoreFoundation -o /tmp/au-preset-check && /tmp/au-preset-check   # OK, all 15
```

auval's two warnings (Tail Time not supported; "implements
MusicDeviceMIDIEvent but is of type aufx") come from Steinberg's wrapper:
SpyBand gets the same two.

The test suite covers: the parameter table at both ends and the middle of
each taper; the default patch bit-identical at 44.1, 48 and 96 kHz and on
the voice; a **negative control** (half gain must fail the identity check,
and measures -6.02 dB); each of 30 block settings switched on alone must
change the sound, stay finite, and return to bit-identical once put back
to neutral; the 48 dB trim jump never steps more than 0.68 % per sample;
zero frames, null buffers, and NaN / infinite input; Levinson-Durbin on a
known AR(2); the vocoder's voicing, pitch (105-135 Hz on a 120 Hz voice)
and level at three rates; the squelch tail and beep after the voice ends;
every preset in range, both preset-index conventions, and every preset
finite and unclipped at 22.05, 48 and 96 kHz.

## 10. The SDK

In-tree, under `external/` (git-ignored), so the project stands on its
own. Rather than clone ~250 MB again, the two checkouts were **copied**
from SpyBand-VSTi's `external/`; they are the template's pins exactly:
VST3 SDK `v3.8.1_build_84`, AudioUnitSDK `AudioUnitSDK-1.1.0`. Delete
`external/` and the first configure clones them fresh.

The build links `VocalProcessor.vst3` into `~/Library/Audio/Plug-Ins/VST3`
and copies `VocalProcessor.component` into
`~/Library/Audio/Plug-Ins/Components`, as the template does.

## 11. The editor: the black panel

`docs/panel.png` is the panel with the Loud Hailer preset loaded, rendered
by `tools/au-view-check.mm` through the real AU.

**WHY AN AU FROM THIS TEMPLATE MUST HAVE AN EDITOR.** The first build had
none, and opening its UI crashed SimpleDaw: Steinberg's AU wrapper always
advertises a Cocoa view, and when `createView()` returns null its failure
path (`AUView::ObjCClass::initWithEditController`) does `[self dealloc]`
on a half-built NSView - EXC_BAD_ACCESS in the *host*. The validator and
auval never open a view, so neither catches it. `tools/au-view-check.mm`
does: it opens the view the way an AU host does, twice, and picks a
preset while it is open.

The design is R2Synth's black panel (`R2Synth-VSTi/Designs/
R2Synth-Polivoks-1b-SciFiLettering.png`): matte black, white printing,
boxed sections with their titles in their own boxes, black knurled knobs
with printed scales, chicken-head selectors with the set position in red,
an OLED screen, chevrons for the signal's direction, and every letter in
Andy's 70s sci-fi lettering. Carried across from R2Synth (read only):
`SciFiLettering.h` as it was, and from `R2SynthPanelViews` the lettering
renderer, the Knob, the RotarySwitch and the Scope, without the worn-panel
marks. Changed here:

- **Selectors take up to five positions** (Curve has five, the slopes
  four). A selector's view is 22 px wider than its cell each side, so its
  printed names are not clipped, and `hitTest` limits clicks to the cell.
- **The response screen** in PRE-FILTER draws the gain of every linear
  filter in the chain - pre-filter, honk, speaker (by its Amount),
  post-filter, input gain and trim. `chainResponse()` in the DSP designs
  those filters with the *same functions the chain uses*, and the tests
  hold the screen to the chain within 0.2 dB with real sines.
- **The preset display** in the header: `< 04 LOUD HAILER >`. The arrows
  step, the name opens the whole list, and a `*` follows the name once a
  knob has moved away from the preset.
- Readings are the host's own text for each value (the controller's
  `getParamStringByValue`), so panel and host agree. Zero reads "0", not
  "0.000 %".

The layout is data, in `VocalProcessorLayout.h` (no VSTGUI), and
`DspTests` checks it: every parameter and Bypass on the panel exactly
once, every control inside its section, no two overlapping, every label
and **the widest reading over each knob's whole travel** fitting its
cell, and every selector's position names inside the section.

Verified 26 Nov 2026: `tools/au-view-check` opens the AU view (1396 x
720) twice with no crash; Steinberg's `editorhost` opened the VST3's view
at the same size and was still running after four seconds.

### The About box (5 Dec 2026)

Click VOCAL PROCESSOR in the header and an About box opens over the dimmed
panel, as in WornVinyl (and SpaceDub before it). It shows the version, the git
commit it was built from, VST3 or AU, the host, the sample rate, channels and
block size, where it was loaded from, and the authors. A click anywhere or Escape
closes it. `source/AboutInfo.h` (no VSTGUI) decides what it says and is tested by
`testAboutBox`. `Panel::LogoButton` / `Panel::AboutBox` draw it. The processor
sends its ProcessSetup from setActive (`kAudioSettingsMessage`). The commit is
stamped on every build by `cmake-git-version.cmake` into
`build/generated/VocalProcessorGitVersion.h`.

## 12. Windows (branch WindowsBuild, 3 Dec 2026)

One codebase, one `main`: the Windows VST3 is built from the same sources,
UIDs, four-character codes and `PLUGIN_VERSION` as the Mac one, so a project
saved on either opens with the plug-in on the other. Only the build differs.

**Files.** `.gitattributes` (LF for `*.sh`, CRLF for `*.bat`, so a Windows
checkout can never commit `setup-xcode.sh` back with CRLF); `setup-vs.bat`
(configure an x64 Visual Studio build in `build\`; no `-G`, so CMake picks
the newest Visual Studio installed); `.github/workflows/build.yml`.

**CMake, Windows block** (`if(WIN32)`, before the SDK is added):
- `SMTG_USE_STATIC_CRT ON` and `CMAKE_MSVC_RUNTIME_LIBRARY` = static (/MT).
  Without it the plug-in needs the Visual C++ Redistributable, and a PC that
  lacks it silently fails to load the plug-in. Both are set so CMake's own
  /MD default never competes with the SDK's /MT.
- `PORT_PLUGIN_LINK` (drives `SMTG_CREATE_PLUGIN_LINK`): OFF on Windows,
  where the link into `C:\Program Files\Common Files\VST3` needs admin rights
  and fails an ordinary build; ON on the Mac as before. Pass
  `-DPORT_PLUGIN_LINK=OFF` for a throwaway Mac build, or it repoints
  `~/Library/Audio/Plug-Ins/VST3/VocalProcessor.vst3` at that build.
- No `/arch:AVX2` or similar anywhere: MSVC's x64 default (SSE2) runs on any
  64-bit PC, and the test PC may be old.
- `/utf-8` on our targets; `-ffile-prefix-map` is skipped under MSVC.

**CMake, shared.**
- `enable_language(OBJC OBJCXX)` on Apple: the SDK enables Objective-C++ only
  in its own subdirectory, which Xcode tolerates but the Makefile generator
  (used by CI) does not - "Missing variable is: CMAKE_OBJCXX_COMPILE_OBJECT".
- `VocalProcessorTests` + `ctest`: the same SDK-free sources as
  `tests/run-tests.sh`, now built by CMake on both platforms
  (`-DPORT_BUILD_TESTS=OFF` to skip).
- **`-fno-finite-math-only` (Mac) / `/fp:precise` (Windows) on the plug-in
  and the tests.** Found
  by the new ctest: under the Xcode generator the SDK compiles everything with
  `-ffast-math`, which lets clang fold `std::isfinite()` to true - and a
  hand-written exponent-bits test too (tried; clang recognises the idiom).
  On arm64 a NaN input sample came out of the default patch as NaN instead of
  silence; the x86_64 slice and `tests/run-tests.sh` (no fast-math) passed,
  which is how it went unnoticed. **Released 1.0.0.0 for the Mac was built
  without this flag**, so its arm64 NaN guards may be compiled out. The rest
  of fast-math is unchanged. Version bumped to **1.0.1.0** for it (AU 0x00010001,
  so AU hosts drop their cached 1.0.0); notes in
  `installer/release-notes-1.0.1.0.md`.
- **Windows fast-math too: the codec's anti-alias filters.** The SDK also
  sets `/fp:fast` on every Windows target. The first Actions run failed
  "Codec Rate Off -> 8000 clicks +32.4 dB": `Dsp` started `mLast[]` at NaN
  so `changed()` would design every block on first sight, and under
  /fp:fast `x != NaN` came out false. A block switched on from Off then
  never designed its filters, so the codec ran with no anti-alias filters.
  Reproduced on the Mac by making that comparison false: exactly +32.4 dB.
  Fixed at the root (`mLast[]` starts at `numeric_limits<double>::lowest()`,
  which no parameter can equal) and by `/fp:precise` on our targets, the
  only MSVC switch that restores NaN semantics. Lesson: **no NaN sentinels,
  and no NaN comparisons outside `std::isfinite` guards** - the SDK's
  fast-math on both platforms makes them unreliable.
  Version bumped to **1.0.2.0** (AU 0x00010002) for this and the first
  Windows release; notes in `installer/release-notes-1.0.2.0.md`.

**DSP portability.** Already clean: `kPi` in `DspBlocks.h` (no `M_PI`),
explicit standard headers, no VLAs or builtins. `DenormalGuard.h` now uses
`_ReadWriteBarrier()` as its compiler barrier under MSVC (no inline asm on
x64 MSVC), beside the existing `_mm_setcsr` FTZ/DAZ path.

**CI.** `.github/workflows/build.yml` builds Release on `macos-latest` and
`windows-latest` on every push to `main` and `WindowsBuild` and on pull
requests, runs `ctest`, and uploads `build/VST3/Release/*.vst3` from Windows
as the artifact **VocalProcessor-windows-vst3**. The SDK clone is cached,
keyed on `CMakeLists.txt` (which pins the tag). The repo is public, so
Actions minutes are free. Nothing is signed in CI; Mac releases stay with
`installer/`.

**Installing on the PC.** Actions > the run > Artifacts >
VocalProcessor-windows-vst3 (a zip, kept 90 days). If Windows blocked it,
right-click the zip > Properties > Unblock. Unzip and copy the whole
`VocalProcessor.vst3` **folder** to `C:\Program Files\Common Files\VST3`
(the DLL is inside at `Contents\x86_64-win\VocalProcessor.vst3`), then
rescan in the DAW. Needs 64-bit Windows 10 or 11.

**Verified on the Mac, 3 Dec 2026 (Xcode 27.2, CMake 4.4.3):**

```sh
./setup-xcode.sh --no-open && cmake --build build --config Release
                                       # BUILD SUCCEEDED, universal; validator 47 passed
ctest --test-dir build -C Release      # 100% passed (arm64; x86_64 slice 5228 checks, 0 failures)
auval -v aufx VoPr AECo                # AU VALIDATION SUCCEEDED
cmake -S . -B /tmp/bmake -DCMAKE_BUILD_TYPE=Release -DPORT_PLUGIN_LINK=OFF \
  && cmake --build /tmp/bmake && ctest --test-dir /tmp/bmake   # as CI: validator 47 passed, tests pass
tests/run-tests.sh                     # 5228 checks, 0 failures
```

MSVC itself cannot run on the Mac: the first real Windows compile is the
GitHub Actions run.

### Windows installer and signing (5 Dec 2026)

Copied from WornVinyl-VSTi (its PORTING-NOTES section 10), same layout.
`installer/windows/VocalProcessor.iss` (Inno Setup 6) is built by the Windows
job after the plug-in: artifact **VocalProcessor-windows-installer**,
`VocalProcessor-<version>-windows-setup.exe`, version read from
`PLUGIN_VERSION`. It installs the whole `VocalProcessor.vst3` folder into
`C:\Program Files\Common Files\VST3`, clears an older copy first, needs
admin, x64 Windows 10+, shows the GPL, and adds an uninstaller. Its **AppId
`{CAE1D5A3-4416-458C-BEE2-7218B93DC0BD}` is permanent**: change it and an
upgrade installs beside the old version.

`installer/windows/sign.ps1` signs the plug-in DLL (before the vst3 artifact
is uploaded) and the setup .exe (SHA-256, DigiCert timestamp) when the
repository secrets `WIN_CERT_PFX_BASE64` and `WIN_CERT_PASSWORD` exist;
without them everything builds unsigned and the log says so. The certificate
is WornVinyl's self-signed **CN=AE Cobley** code-signing certificate (valid
to 2 Dec 2031), kept on the Mac in `~/R2Project-keys/WornVinyl/` and never in
the repo (`.gitignore` blocks `*.key *.crt *.pem *.pfx *.p12 *.cer`).
Self-signed means: the file is shown to be unchanged since signing, and a PC
that has `wv-codesign.crt` in *Trusted Root* and *Trusted Publishers* names
"AE Cobley"; everywhere else Windows says "Unknown publisher" and
SmartScreen still warns.

Secrets are per repository, so VocalProcessor needs its own copy. The old
.pfx's password was lost, so make a fresh .pfx from the .crt and .key with a
new password (the same certificate and key, so the signature is identical):

```sh
cd ~/R2Project-keys/WornVinyl
openssl pkcs12 -export -inkey wv-codesign.key -in wv-codesign.crt \
    -out vp-codesign.pfx -name "AE Cobley"        # asks for a new export password
base64 -i vp-codesign.pfx | gh secret set WIN_CERT_PFX_BASE64 -R acobley/VocalProcessor
gh secret set WIN_CERT_PASSWORD -R acobley/VocalProcessor   # type the same password
```

If Windows' signtool refuses the .pfx ("password is not correct" when it is),
OpenSSL 3's default AES encryption is the cause: add `-legacy` (or
`-certpbe PBE-SHA1-3DES -keypbe PBE-SHA1-3DES -macalg sha1`) to the export.
