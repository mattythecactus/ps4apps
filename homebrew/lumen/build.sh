#!/bin/sh
# clang needs libtinfo5 shim; PkgTool needs OpenSSL 1.0 + ICU off
P=~/BotWork/Developer/ps4; cd "$(dirname "$0")"
PATH=$P/toolchains/clang+llvm-18.1.8-x86_64-linux-gnu-ubuntu-18.04/bin:$PATH LD_LIBRARY_PATH=$P/toolchains/shim OO_PS4_TOOLCHAIN=$P/toolchains/OpenOrbis/PS4Toolchain make eboot.bin
PATH=$P/toolchains/clang+llvm-18.1.8-x86_64-linux-gnu-ubuntu-18.04/bin:$PATH \
CLR_OPENSSL_VERSION_OVERRIDE=1.0.0 \
LD_LIBRARY_PATH=/lib/x86_64-linux-gnu:/usr/lib/x86_64-linux-gnu:/home/chris/.steam/debian-installation/ubuntu12_32/steam-runtime/lib/x86_64-linux-gnu \
OPENSSL_CONF=/dev/null DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1 \
OO_PS4_TOOLCHAIN=$P/toolchains/OpenOrbis/PS4Toolchain make
