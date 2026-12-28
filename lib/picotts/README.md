# Pico TTS

SVOX Pico text-to-speech engine (Apache-2.0, see NOTICE), from
https://github.com/naggety/picotts at commit
21089d223e177ba3cb7e385db8613a093dff74b5 (lib/; voice data from pico/lang, see below).

Changes for Pybricks:
- `picopal.c` replaced by `picopal_ev3.c` (no file system: lingware comes
  from extra data stored in flash after the firmware).
- `compat/endian.h` defines little endian for bare-metal ARM.
- `pb_picotts.c` is a small wrapper used by `speaker.say()`.

Voices: en-GB and de-DE. The voice data is not stored in git. Build with
`PB_SPEECH_DATA=1` to include it in the EV3 firmware image (stored in flash
after the firmware); `lang/fetch.py` downloads it from the pinned upstream
commit and checks its SHA-256. `PB_SPEECH_DEFAULT_LANGUAGE=de` changes the
default language (English otherwise).
