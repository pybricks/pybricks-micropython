/* Pico TTS expects glibc-style byte order macros. EV3 (ARM) is little endian. */
#define __LITTLE_ENDIAN 1234
#define __BIG_ENDIAN 4321
#define __BYTE_ORDER __LITTLE_ENDIAN
