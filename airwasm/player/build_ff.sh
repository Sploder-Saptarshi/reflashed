#!/bin/bash
# build_ff.sh <ffmpeg source> <workdir>: FFmpeg's H.264 and AAC decoders for wasm32 -> <workdir>/ff/{libavcodec,libavutil}.a.
# AIR's iOS library left these two to the phone's hardware; everything else (containers, buffering, timing, the other
# codecs) is AIR's own. The archives link into the player, which airwasm/plat/ffdec.c calls (LGPL 2.1, no GPL parts).
set -e
SRC=$(cd "$1" && pwd); O=$2/ff; mkdir -p $O/build; O=$(cd $O && pwd); cd $O/build
RT=${WASI_SYSROOT:+--sysroot=$WASI_SYSROOT}
CF="--target=wasm32-wasi $RT -msimd128 -mbulk-memory -mnontrapping-fptoint -msign-ext -D_WASI_EMULATED_PROCESS_CLOCKS -D_WASI_EMULATED_SIGNAL -D_WASI_EMULATED_MMAN"
"$SRC/configure" --cc=clang-18 --ld=clang-18 --ar=llvm-ar-18 --ranlib=llvm-ranlib-18 --nm=llvm-nm-18 --enable-cross-compile --target-os=none --arch=wasm32 \
  --extra-cflags="$CF" --extra-ldflags="$CF" --optflags=-O3 --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network \
  --disable-avformat --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample --disable-postproc \
  --disable-pthreads --disable-asm --disable-debug --disable-runtime-cpudetect --disable-iconv \
  --enable-decoder=h264,aac > configure.out 2>&1 || { tail -20 configure.out ffbuild/config.log; exit 1; }
make -j$(nproc) libavcodec/libavcodec.a libavutil/libavutil.a > make.out 2>&1 || { grep -m5 "error" make.out; tail -5 make.out; exit 1; }
cp libavcodec/libavcodec.a libavutil/libavutil.a $O; ls -l $O/*.a
