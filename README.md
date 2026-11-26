# VocalProcessor

A VST3 and AUv2 effect (`aufx VoPr AECo`) for putting a voice through a
device: telephone, mobile phone, loud hailer, AM, ham and police radio, old
TV and radio, and the rest. It is one fixed chain of twelve blocks plus a
noise layer; every effect is a factory preset of that chain, and the
default patch is a bit-identical pass-through.

    Input > Pre-filter > Leveller > Drive > Modulator > Codec (+ vocoder)
          > Transmission > (+ Noise & squelch) > Speaker > Post-filter
          > Space > Output

Build and test:

```sh
tests/run-tests.sh                     # SDK-free DSP tests
./setup-xcode.sh --no-open
cmake --build build --config Release   # runs Steinberg's validator
auval -v aufx VoPr AECo
```

`PORTING-NOTES.md` has the decisions, the parameter and preset details,
the measured levels and the verification. `PORTING-GUIDE.md` and
`PORT-CHECKLIST.md` come with the template.
