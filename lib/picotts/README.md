# Pico TTS

SVOX Pico text-to-speech engine (Apache-2.0, see NOTICE), from
https://github.com/naggety/picotts at commit
21089d223e177ba3cb7e385db8613a093dff74b5 (lib/ and lang/).

Changes for Pybricks:
- `picopal.c` replaced by `picopal_ev3.c` (no file system: lingware comes
  from extra data stored in flash after the firmware).
- `compat/endian.h` defines little endian for bare-metal ARM.
- `pb_picotts.c` is a small wrapper used by `speaker.say()`.

Included voices: de-DE, en-GB (`lang/`).
