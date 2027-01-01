# Licences for the ESP32-C3 program

## The files in this folder

All of them are ours, under [Apache-2.0](../../LICENSE).

| Files | What they are |
|---|---|
| `voice/kt_c3.c`, `voice/kt_pf.h`, `voice/kt_rv32.S`, `voice/kt_clz8.inc` | the voice for the C3 |
| `voice/kt_c3_tables.h` | the weights of `engine/kt_weights.h`, unpacked |
| `voice/tables.c` | writes that file |
| `main/main.c`, `main/speaker.c`, `main/speaker.h`, `main/kanti_c3.h` | the program |
| `main/CMakeLists.txt`, `main/Kconfig.projbuild`, `CMakeLists.txt`, `sdkconfig.defaults`, `partitions.csv` | the build settings |
| `listen.py` | the computer's side |
| `test/Makefile`, `test/emulator.sh`, `test/pf_test.c`, `test/chip/main.c`, `test/chip/start.S`, `test/chip/virt.ld` | the tests |
| `README.md`, `LICENCES.md`, `.gitignore` | text and settings |

The program also uses `engine/g2p.c` and its headers. The dictionary in `engine/g2p_words_data.h` is made from the CMU Pronouncing Dictionary. Its licence is in [`CMUDICT-LICENSE`](../../CMUDICT-LICENSE).

## What your build adds

The files above contain no code from Espressif. When you build, ESP-IDF adds its own parts to the image. If you pass on an image or a product, these licences go with it:

| Part | Licence |
|---|---|
| Kanti Tiny | Apache-2.0, with [`NOTICE`](../../NOTICE) |
| Dictionary data from CMUdict | BSD style, [`CMUDICT-LICENSE`](../../CMUDICT-LICENSE) |
| ESP-IDF v6.1.1 | Apache-2.0 |
| FreeRTOS, in ESP-IDF | MIT |
| Mbed TLS, in ESP-IDF | Apache-2.0 or GPL-2.0-or-later, your choice |
| TLSF memory allocator, in ESP-IDF | BSD-3-Clause |
| Picolibc, the C library of the compiler | several, mostly BSD style |
| GCC runtime | GPL-3.0 with the GCC Runtime Library Exception |

The full texts are in the ESP-IDF folder and in the folder of its compiler.

## Tools that are not in here

You install these yourself. None of their code is in this project.

| Tool | Licence |
|---|---|
| [esptool](https://github.com/espressif/esptool) | GPL-2.0-or-later |
| [pyserial](https://github.com/pyserial/pyserial) | BSD-3-Clause |
| [Espressif's QEMU](https://github.com/espressif/qemu) | GPL-2.0 |
