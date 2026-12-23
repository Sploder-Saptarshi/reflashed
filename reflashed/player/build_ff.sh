#!/bin/bash
# build_ff.sh <ffmpeg source> <workdir>: FFmpeg's H.264, AAC and MP3 decoders for wasm32 -> <workdir>/ff/{libavcodec,libavutil}.a.
# AIR's iOS library left the first two to the phone's hardware, and its MP3 decoder isn't desktop Flash Player's; everything else (containers, buffering, timing, the other
# codecs) is AIR's own. The archives link into the player, which reflashed/ff/airff.c calls (LGPL 2.1, no GPL parts).
# ff/ffmpeg.patch gives them the deviations of Flash Player's own decoders; it is made for FFmpeg n7.1.1.
set -e
P=$(cd "$(dirname "$0")/../ff" && pwd)/ffmpeg.patch
SRC=$(cd "$1" && pwd); grep -q ff_h264_stream_info "$SRC/libavcodec/h264dec.c" || git -C "$SRC" apply "$P"
O=$2/ff; mkdir -p $O/build; O=$(cd $O && pwd); cd $O/build
RT=${WASI_SYSROOT:+--sysroot=$WASI_SYSROOT}
CF="--target=wasm32-wasi $RT -msimd128 -mbulk-memory -mnontrapping-fptoint -msign-ext -D_WASI_EMULATED_PROCESS_CLOCKS -D_WASI_EMULATED_SIGNAL -D_WASI_EMULATED_MMAN"
"$SRC/configure" --cc=clang-18 --ld=clang-18 --ar=llvm-ar-18 --ranlib=llvm-ranlib-18 --nm=llvm-nm-18 --enable-cross-compile --target-os=none --arch=wasm32 \
  --extra-cflags="$CF" --extra-ldflags="$CF" --optflags=-O3 --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network \
  --disable-avformat --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample --disable-postproc \
  --disable-pthreads --disable-asm --disable-debug --disable-runtime-cpudetect --disable-iconv \
  --enable-decoder=h264,aac,mp3float > configure.out 2>&1 || { tail -20 configure.out ffbuild/config.log; exit 1; }
make -j$(nproc) libavcodec/libavcodec.a libavutil/libavutil.a > make.out 2>&1 && make install-headers DESTDIR= INCDIR=$O/include >> make.out 2>&1 || { grep -m5 "error" make.out; tail -5 make.out; exit 1; }
cp libavcodec/libavcodec.a libavutil/libavutil.a $O
# the maths functions the player's libc lacks, from wasi-libc, and clang's 128-bit helpers
LC=$(clang-18 --target=wasm32-wasi $RT -print-file-name=libc.a); [ -f "$LC" ] || LC=/usr/lib/wasm32-wasi/libc.a
RTB=$(clang-18 --target=wasm32-wasi -print-libgcc-file-name)
mkdir -p $O/m; cd $O/m; llvm-ar-18 x $LC $(llvm-ar-18 t $LC | grep -xE "(__sindf|__cosdf|__expo2|__math_(divzero|invalid|oflow|uflow|xflow)f?|__rem_pio2f|__rem_pio2_large|cosf|sinf|cbrtf?|cosh|sinh|tanh|expm1|hypot|atanf|log2f|log2f_data|llrintf?)\.o")
rm -f $O/libffm.a; llvm-ar-18 rcs $O/libffm.a *.o; cp $RTB $O/libffrt.a; ls -l $O/*.a
