#!/bin/bash
# Builds FFmpeg's H.264, AAC and MP3 decoders for wasm32. AIR for iOS leaves the first two to the phone's hardware, and
# its MP3 decoder isn't desktop Flash Player's. Containers, buffering, timing and the other codecs are AIR's own.
#   bash native/build/ffmpeg.sh <FFmpeg n7.1.1's source> [work folder, default $W]     -> <work folder>/codecs
# codecs/ffmpeg.patch makes them deviate where Flash Player's own decoders do. LGPL 2.1, without the GPL parts.

W=${2:-$W}
ffmpeg=$(cd "$1" && pwd)
source "$(dirname "$0")/common.sh"
out=$W/codecs
mkdir -p "$out"/{build,m}

grep -q ff_h264_stream_info "$ffmpeg/libavcodec/h264dec.c" || git -C "$ffmpeg" apply "$NATIVE/codecs/ffmpeg.patch"

target=(--target=wasm32-wasi ${WASI_SYSROOT:+--sysroot="$WASI_SYSROOT"})
flags="${target[*]} -msimd128 -mbulk-memory -mnontrapping-fptoint -msign-ext"
flags+=" -D_WASI_EMULATED_PROCESS_CLOCKS -D_WASI_EMULATED_SIGNAL -D_WASI_EMULATED_MMAN"

cd "$out/build"
"$ffmpeg/configure" --enable-cross-compile --target-os=none --arch=wasm32 \
  --cc=clang-18 --ld=clang-18 --ar=llvm-ar-18 --ranlib=llvm-ranlib-18 --nm=llvm-nm-18 \
  --extra-cflags="$flags" --extra-ldflags="$flags" --optflags=-O3 \
  --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network \
  --disable-avformat --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample --disable-postproc \
  --disable-pthreads --disable-asm --disable-debug --disable-runtime-cpudetect --disable-iconv \
  --enable-decoder=h264,aac,mp3float > configure.out 2>&1 || fail "$(tail -n 20 configure.out)"
{
  make -j"$(nproc)" libavcodec/libavcodec.a libavutil/libavutil.a &&
    make install-headers DESTDIR= INCDIR="$out/include"
} > make.out 2>&1 || fail "$(grep -m5 error make.out || tail -n 5 make.out)"
cp libavcodec/libavcodec.a libavutil/libavutil.a "$out"

# The mathematics the player's libc lacks, from wasi-libc, and clang's helpers for 128-bit numbers
libc=$(clang-18 "${target[@]}" -print-file-name=libc.a)
[ -f "$libc" ] || libc=/usr/lib/wasm32-wasi/libc.a
maths='__sindf|__cosdf|__expo2|__math_(divzero|invalid|oflow|uflow|xflow)f?|__rem_pio2f|__rem_pio2_large'
maths+='|cosf|sinf|cbrtf?|cosh|sinh|tanh|expm1|hypot|atanf|log2f|log2f_data|llrintf?'
cd "$out/m"
llvm-ar-18 x "$libc" $(llvm-ar-18 t "$libc" | grep -xE "($maths)\.o")
rm -f "${out:?}/libffm.a"
llvm-ar-18 rcs "$out/libffm.a" ./*.o
cp "$(clang-18 --target=wasm32-wasi -print-libgcc-file-name)" "$out/libffrt.a"
ls -l "$out"/*.a
