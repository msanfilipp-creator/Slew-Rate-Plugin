# Slew Rate

A slew-rate limiter, analog-style saturation and clipper in one plug-in for macOS (VST3 and AU), built with JUCE and CMake.

![Slew Rate](docs/screenshot.png)

The slew stage is modelled on the SPEED control of the Dave Hill Europa 1 preamp. It limits how fast the signal can change, so quiet material passes untouched and only loud, fast transients get slowed. The colour stage follows the controls of Dave Hill's RA plug-in. A clipper with a variable soft-to-hard knee comes last.

## Signal flow

```
Input Drive → Slew → Colour (Top, Bottom, Low Level, Peak/Hardness) → DC block
            → Output → Clip Drive → Clipper (Ceiling)
```

Everything from Input Drive to the clipper runs oversampled. The colour stages depend on level, like analog gear. Levels are voiced as if 0 dBFS = +18 dBu: a signal around −18 dBFS stays nearly clean, and the colour grows as it approaches 0 dBFS.

## Parameters

### Input
| Control | Range | What it does |
|---|---|---|
| **Drive** | −12 to +12 dB | Gain into the slew and colour stages. Because both react to level, more drive means more effect. Turn on Auto Gain to hear the colour without the level change. |

### Slew
| Control | Range | What it does |
|---|---|---|
| **Speed** (Slew Amount) | Off, 0–100 | The maximum rate of change. **Off** (default) takes the stage out of the path. As you turn it up, big fast transients get rounded off: first only full-scale content near 40 kHz, and at 100 a full-scale 500 Hz sine is already being slowed. Quiet signals stay clean at every setting. The slew sounds the same at every oversampling setting. |
| **Rise/Fall** | Slow Rise 100 … Even … Slow Fall 100 | Slows only the rising or only the falling edges, by up to 4×, for asymmetric transient shaping. |
| **Knee** | 0–100% | 0% is a hard digital rate limit (edgy, obvious). 100% is the soft bend of an op-amp running out of slew rate (smoother, more musical). |

### Colour
| Control | Range | What it does |
|---|---|---|
| **Top** | 0–100% | Rounds off the positive half of the wave only, which adds even (mostly 2nd) harmonics. It thickens the sound more than it sounds like distortion. |
| **Bottom** | 0–100% | The same for the negative half. Top and Bottom at equal settings cancel the even harmonics and leave 3rd harmonic. |
| **Low Level** | 0–100% | Brings up the low-level part of the signal (up to about +6.5 dB on quiet material) while 0 dBFS stays at unity. It acts like upward compression with no attack or release and adds 3rd harmonic. |
| **Peak** | 0–100% | An adjustable soft clip on the peaks only. Low-level signal is left alone. |
| **Hardness** | 0–100% | Sets where Peak limits and how sharply: 0 limits at about −3 dBFS with a wide knee, 100 limits at about −10 dBFS with a tight knee. |

A 5 Hz DC blocker follows the colour stage to remove the offset that uneven Top and Bottom settings create.

### Output
| Control | Range | What it does |
|---|---|---|
| **Mix** (Colour) | 0–100% | Blends the colour stage with the slewed signal before it. Affects only the colour; slew and clipping stay fully on. |
| **Output** | −24 to +24 dB | Level trim (vertical fader, 0 dB in the middle) after the colour stage and before the clipper, so the clipper still catches whatever it raises. |

### Clip (always the last stage)
| Control | Range | What it does |
|---|---|---|
| **Drive** | 0 to +24 dB | Pushes the signal into the clipper. |
| **Ceiling** | −24 to 0 dBFS | Where the clipper limits the signal. Peaks can come out slightly above it, but never above 0 dBFS, unless Strict Ceiling is on. |
| **Strict Ceiling** | Off / On | **Off** (default): the clean setting. Clipped peaks can go over the ceiling: about 1 to 2 dB in moderate use, and up to about 5.5 dB with a low ceiling and heavy Clip Drive. They never pass 0 dBFS: a short look-ahead dips the level around any peak that would (not in Bypass or Delta). **On**: nothing goes over the ceiling, but the extra clamp adds aliasing that oversampling can't remove. |
| **Soft/Hard** | 0–100% | Where clipping starts. At 0% (default) the signal is untouched until it hits the ceiling and is cut hard. As you raise it, the curve starts bending earlier, below the ceiling. At 100% the whole curve is a smooth tanh shape. The display draws this shape live. |

Down-sampling can make a clipped peak ring slightly above the ceiling. Strict Ceiling removes that with a final clamp at the session's sample rate. The oversampling filters are stronger than JUCE's standard ones, so content just above the top of the spectrum doesn't fold back and the slew stage gets a clean signal. Latency is about 145 samples with oversampling on.

From 4x up, the slew, colour and clip stages are also averaged over the time between samples. Harmonics too high for the oversampled rate mostly cancel there instead of folding back into the audio, which makes 4x about as clean as 16x would be without it. A small correction keeps the treble level.

### Global
| Control | What it does |
|---|---|
| **Oversampling** | 1x, 2x, 4x (default), 8x or 16x. Higher settings mean less aliasing from the slew, colour and clip stages, at the cost of more CPU and a little more latency. Latency is reported to the host, so the DAW compensates for it. Changing it during playback mutes the sound for a few milliseconds instead of clicking. |
| **Auto Gain** | Slowly matches the loudness of the processed signal to the input, so comparisons are fair. Clip Drive is not compensated. |
| **Delta** | Plays only what the plug-in adds or removes (output minus the dry input). |
| **Bypass** | Bypass that keeps the plug-in's latency, so the track stays in time. The DAW's bypass button uses it too. |

### The display
- **Curve:** the transfer curve of the drive, colour, mix, output and clip stages, from input (left to right) to output (bottom to top). The dashed lines mark the ceiling.
- **Waveform:** the live input (teal) and output (rose) scroll behind the curve.
- **Dots:** where the signal currently sits on the curve.
- **Not on the curve:** the slew stage reacts to how fast the signal changes, not how loud it is, so a curve can't show it. You see its effect in the output waveform.

## Building

You need macOS, CMake 3.22 or newer, Xcode or the Command Line Tools, and Git. JUCE 8.0.15 is downloaded automatically during configure.

The build is universal (Apple Silicon and Intel):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build
ctest --test-dir build --output-on-failure
```

If you don't have Ninja, drop `-G Ninja`.

The plug-ins end up in `build/SlewRate_artefacts/Release/VST3/` and `build/SlewRate_artefacts/Release/AU/`. To have them copied into your system plug-in folders after each build, add `-DSLEWRATE_COPY_PLUGIN=ON` to the first command.

### Tests
- `SlewRateDSPTests` checks the curves and the slew limiter: the clipper never exceeds the ceiling, the curves are monotonic, quiet signals pass the slew stage, slewing adds very little aliasing, the averaging between samples leaves neutral signals and treble alone, and the asymmetry goes the right way.
- `SlewRateHostTest` loads the built VST3 the way a DAW would. It checks that Slew starts off, that the defaults are transparent up to the ceiling, that invalid samples from another plug-in do no lasting harm, that the output never passes 0 dBFS, that changing oversampling doesn't click, that aliasing stays low at 4x and 16x with Strict Ceiling off, that moving controls and switching oversampling during playback stays stable, that the ceiling holds with it on and latency is correct at every oversampling factor, that a neutral Delta is silent, and that the state saves and restores.
- `SlewRateSnapshot docs/screenshot.png` renders the interface to a PNG without a DAW.

## Downloads (GitHub Actions)

Every push to `main` builds and tests the plug-in on macOS and runs [pluginval](https://github.com/Tracktion/pluginval) on them. Open the workflow run under **Actions** and download:

- `Slew-Rate-VST3-macOS`, `Slew-Rate-AU-macOS`: unzip and copy into `~/Library/Audio/Plug-Ins/VST3` or `~/Library/Audio/Plug-Ins/Components`

The CI builds have a valid ad hoc signature, but they are not signed with an Apple Developer ID or notarized, so macOS still blocks a copy that arrived by browser or AirDrop. Clear the download quarantine once before loading them in your DAW:

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Slew Rate.vst3" ~/Library/Audio/Plug-Ins/Components/"Slew Rate.component"
```

## Credits and license

The slew stage is inspired by the SPEED control of the Dave Hill Designs Europa 1, and the colour stage by the controls of the Dave Hill RA plug-in. This is an independent design and is not affiliated with Dave Hill Designs.

Licensed under the GNU AGPLv3 (see `LICENSE`), the same as the free license of JUCE.
