#!/bin/sh
# Writes LICENSES.txt for a download: the notices of everything built into the program.
#   tools/release/licenses.sh [out] [--windows]    (default build/release/LICENSES.txt; --windows adds
#                                                  the MinGW-w64 runtime the Windows exe links in)
# SDL3's, FreeType's and zlib's come from their release tarballs in build/deps (tools/mac/deps.sh);
# curl's and mbedTLS's (the Android build's) from build/deps/android (tools/android/deps.sh).
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-build/release/LICENSES.txt}
D=build/deps
[ -f $D/SDL3.tar.gz ] && [ -f $D/freetype.tar.xz ] && [ -f $D/zlib.tar.gz ] || tools/mac/deps.sh
mkdir -p "$(dirname "$OUT")"
sec() { printf '\n\n==============================================================================\n%s\n==============================================================================\n\n' "$1"; }
{
echo "Third-party software in Virtua Fighter 2 Recomp, and its licences."
sec "MAME (BSD-3-Clause): the Intel i960 core and disassembler, the Motorola 68000 core, the Fujitsu MB86233 (TGP) core, the Yamaha SCSP and its DSP, the polygon rasterizer, and the Model 2 machine, video and sound board code it is based on"
cat <<'BSD'
From MAME (https://github.com/mamedev/mame):
  cpu/i960 (i960 core and disassembler): Farfetch'd, R. Belmont
  cpu/m68000 (68000 core and its generated handlers): Olivier Galibert
  cpu/mb86233 (TGP core): Olivier Galibert
  sound/scsp.cpp, sound/scspdsp.cpp (SCSP and its DSP): ElSemi, R. Belmont; thanks to kingshriek
  sega/model2.cpp, model2_v.cpp, model2rd.ipp, model2.h (Model 2 driver and video): R. Belmont,
    Olivier Galibert, ElSemi, Angelo Salese, Matthew Daniels
  sega/segaic24.cpp (System 24 tile chip): Olivier Galibert
  sega/315_5649.cpp (I/O chip): Dirk Best
  machine/eepromser.cpp (93C46 EEPROM): Aaron Giles
  machine/i8251.cpp (UART): smf, Robbbert
  machine/gen_fifo.cpp (FIFOs): Olivier Galibert
  video/poly.h (polygon scan conversion): Ville Linde, Aaron Giles
  emu/schedule.cpp, emu/diexec.cpp (scheduling): Aaron Giles
  emu/disound.cpp (sound streams): Aaron Giles, Olivier Galibert
  emu/diserial.cpp (serial link): Carl, Miodrag Milanovic

Copyright-holders: Farfetch'd, R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew
Daniels, Dirk Best, Aaron Giles, smf, Robbbert, Ville Linde, Carl, Miodrag Milanovic, and the
MAME team.

Redistribution and use in source and binary forms, with or without modification, are permitted
provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions
   and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of
   conditions and the following disclaimer in the documentation and/or other materials provided
   with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to
   endorse or promote products derived from this software without specific prior written
   permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
BSD
sec "MAME: for Virtua Fighter Kids (the ST-V board), the Hitachi SH-2 (SH7604), the Yamaha SCSP and its DSP as MAME 0.289 has them, the SCU DSP, the SCU, the SMPC, the 93C46 EEPROM, and the scheduler and screen timing (BSD-3-Clause)"
cat <<'BSD'
From MAME 0.289 (https://github.com/mamedev/mame), the ST-V board's (src/stv, third_party/mame/scsp and scudsp):
  cpu/sh (SH-2 / SH7604 core): David Haywood, Juergen Buchmueller, R. Belmont
  sound/scsp.cpp, sound/scspdsp.cpp (SCSP and its DSP): ElSemi, R. Belmont
  cpu/scudsp (SCU DSP): Angelo Salese, Mariusz Wojcieszek
  machine/smpc.cpp, the SCU (machine/saturn's DMA and interrupt glue): Angelo Salese
  machine/eepromser.cpp (93C46 EEPROM), emu/schedule.cpp and emu/screen.cpp (scheduling, screen timing): Aaron Giles
  cpu/m68000 (the 68000, shared with the sound board above): Olivier Galibert

Copyright-holders: David Haywood, Juergen Buchmueller, R. Belmont, Olivier Galibert, ElSemi, Angelo Salese,
Mariusz Wojcieszek, Aaron Giles, and the MAME team.

Redistribution and use in source and binary forms, with or without modification, are permitted
provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions
   and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of
   conditions and the following disclaimer in the documentation and/or other materials provided
   with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to
   endorse or promote products derived from this software without specific prior written
   permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
BSD
sec "SLJIT, Zoltan Herczeg (BSD-2-Clause): the native code the game is recompiled to"; cat third_party/sljit/LICENSE
sec "RmlUi (MIT)"; cat third_party/rmlui/LICENSE.txt
sec "robin_hood and itlib (MIT), built into RmlUi"; cat third_party/rmlui/Include/RmlUi/Core/Containers/LICENSE.txt
sec "stb_image, Sean Barrett (MIT option)"; sed -n '/ALTERNATIVE A - MIT License/,/^SOFTWARE\.$/p' third_party/stb/stb_image.h
sec "SDL 3 (zlib)"; tar xzf $D/SDL3.tar.gz -O SDL3-3.4.18/LICENSE.txt
sec "FreeType (FreeType License)"
echo "Portions of this software are copyright (c) The FreeType Project (www.freetype.org). All rights reserved."
echo; tar xJf $D/freetype.tar.xz -O freetype-2.14.3/docs/FTL.TXT
sec "zlib, Jean-loup Gailly and Mark Adler"; tar xzf $D/zlib.tar.gz -O zlib-1.3.1/LICENSE
# curl and mbedTLS are the Android build's (it links both; the desktop uses the system's libcurl at
# run time): their tarballs are tools/android/deps.sh's, in build/deps/android.
if [ -f $D/android/curl.tar.gz ] && [ -f $D/android/mbedtls.tar.bz2 ]; then
	sec "libcurl, Daniel Stenberg and contributors (curl licence) — the Android build's lobby HTTPS"; tar xzf $D/android/curl.tar.gz -O curl-8.23.0/COPYING
	sec "mbedTLS, The Mbed TLS Contributors (Apache License 2.0) — libcurl's TLS, Android"; tar xjf $D/android/mbedtls.tar.bz2 -O mbedtls-3.6.7/LICENSE
fi
sec "Barlow Condensed font (SIL Open Font License 1.1)"; cat assets/fonts/OFL.txt
sec "JetBrains Mono font (SIL Open Font License 1.1)"; cat assets/fonts/OFL-JetBrainsMono.txt
sec "Noto Sans KR, JP, SC and TC fonts (SIL Open Font License 1.1)"; cat assets/fonts/OFL-NotoSansCJK.txt
sec "Noto Sans font (SIL Open Font License 1.1)"; cat assets/fonts/OFL-NotoSans.txt
sec "flag-icons, Panayiotis Lipiridis (MIT): the countries' flags"; cat assets/ui/flags-LICENSE.txt
if [ "$2" = --windows ]; then
	sec "MinGW-w64 runtime (the Windows build links it in)"; cat tools/win/licenses/mingw-w64-runtime.txt
	sec "winpthreads, the MinGW-w64 project (the Windows build links it in)"; cat tools/win/licenses/winpthreads.txt
fi
} > "$OUT"
