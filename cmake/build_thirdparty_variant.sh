#!/bin/sh
# Native Windows Release build of the FFmpeg extras for one compiler and architecture.
# Invoked from a Visual Studio environment (vcvarsall already ran):
#   build_thirdparty_variant.sh <msvc|clang> <x86|x64> <build-dir> <prefix> <source-root>
set -e

COMPILER=$1
ARCH=$2
BUILD_DIR=$3
PREFIX=$4
SOURCE_ROOT=$5

if [ -z "$SOURCE_ROOT" ]; then
    echo "usage: build_thirdparty_variant.sh <msvc|clang> <x86|x64> <build-dir> <prefix> <source-root>"
    exit 1
fi

export MSYS2_ARG_CONV_EXCL='*'
export MSYS_NO_PATHCONV=1

to_unix() {
    cygpath -u "$1"
}

BUILD_U=$(to_unix "$BUILD_DIR")
PREFIX_U=$(to_unix "$PREFIX")
ROOT_U=$(to_unix "$SOURCE_ROOT")
DL_U="$ROOT_U/build/thirdparty-dl"
SRC_U="$ROOT_U/build/thirdparty-src"

case "$ARCH" in
    x64|x86) ;;
    *)
        echo "Unknown architecture: $ARCH"
        exit 1
        ;;
esac

case "$COMPILER" in
    msvc|clang) ;;
    *)
        echo "Unknown compiler: $COMPILER"
        exit 1
        ;;
esac

# Meson and Ninja from pip live next to the user Python install.
for scripts in "$APPDATA"/Python/Python*/Scripts "$LOCALAPPDATA"/Python/*/Scripts; do
    if [ -d "$scripts" ]; then
        PATH="$(cygpath -u "$scripts"):$PATH"
    fi
done

if ! command -v meson >/dev/null 2>&1 || ! command -v ninja >/dev/null 2>&1; then
    echo "meson and ninja were not found. Install them with: python -m pip install meson ninja" >&2
    exit 1
fi

mkdir -p "$BUILD_U" "$PREFIX_U/include" "$PREFIX_U/lib/pkgconfig" "$DL_U" "$SRC_U"

download() {
    name=$1
    url=$2
    sha=$3
    dest="$DL_U/$name"
    if [ ! -f "$dest" ]; then
        curl -fsSL -o "$dest" "$url"
    fi
    actual=$(sha256sum "$dest" | awk '{print $1}')
    if [ "$actual" != "$sha" ]; then
        echo "$name checksum mismatch" >&2
        rm -f "$dest"
        exit 1
    fi
}

extract() {
    archive=$1
    dir=$2
    if [ ! -d "$SRC_U/$dir" ]; then
        tar -C "$SRC_U" -xf "$DL_U/$archive"
    fi
}

write_pc() {
    file=$1
    name=$2
    version=$3
    libs=$4
    cflags=$5
    cat > "$PREFIX_U/lib/pkgconfig/$file" << EOF
prefix=$PREFIX
exec_prefix=\${prefix}
libdir=\${exec_prefix}/lib
includedir=\${prefix}/include

Name: $name
Description: $name
Version: $version
Libs: -L\${libdir} $libs
Cflags: $cflags
EOF
}

ZCC="cl"
CXXC="cl"
CMAKE_C_COMPILER="cl"
CMAKE_CXX_COMPILER="cl"
CMAKE_C_FLAGS=""
CMAKE_CXX_FLAGS=""
MESON_C_ARGS=""
if [ "$COMPILER" = "clang" ]; then
    if [ "$ARCH" = "x86" ]; then
        cat > "$BUILD_U/clang-cl-x86.c" << 'EOF'
#include <process.h>
#include <stddef.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    char **args = calloc((size_t)argc + 2, sizeof(*args));
    int i;
    intptr_t rc;

    if (!args)
        return 1;
    args[0] = "clang-cl";
    args[1] = "-m32";
    for (i = 1; i < argc; i++)
        args[i + 1] = argv[i];
    args[argc + 1] = NULL;
    rc = _spawnvp(_P_WAIT, "clang-cl", (const char * const *)args);
    free(args);
    return rc < 0 ? 1 : (int)rc;
}
EOF
        # Meson and CMake identify clang-cl from the executable name. Keep the
        # real clang-cl on PATH so this wrapper can launch it with -m32.
        cl /nologo /O2 /MD /Fe:"$BUILD_DIR/clang-cl.exe" /Fo:"$BUILD_DIR/clang-cl-x86.obj" "$BUILD_DIR/clang-cl-x86.c"
        ZCC="$BUILD_DIR/clang-cl.exe"
        CXXC="$BUILD_DIR/clang-cl.exe"
        CMAKE_C_COMPILER="$BUILD_DIR/clang-cl.exe"
        CMAKE_CXX_COMPILER="$BUILD_DIR/clang-cl.exe"
    else
        ZCC="clang-cl"
        CXXC="clang-cl"
        CMAKE_C_COMPILER="clang-cl"
        CMAKE_CXX_COMPILER="clang-cl"
    fi
fi

download zlib-1.3.1.tar.gz \
    "https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz" \
    9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
download bzip2-1.0.8.tar.gz \
    "https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz" \
    ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
download speex-1.2.1.tar.gz \
    "https://downloads.xiph.org/releases/speex/speex-1.2.1.tar.gz" \
    4b44d4f2b38a370a2d98a78329fefc56a0cf93d1c1be70029217baae6628feea
download opencore-amr-0.1.6.tar.gz \
    "https://downloads.sourceforge.net/project/opencore-amr/opencore-amr/opencore-amr-0.1.6.tar.gz" \
    483eb4061088e2b34b358e47540b5d495a96cd468e361050fae615b1809dc4a1
download dav1d-1.6.0.tar.xz \
    "https://downloads.videolan.org/pub/videolan/dav1d/1.6.0/dav1d-1.6.0.tar.xz" \
    bf6e056c1260cd0de03bacc41a49c738809750c7c3544ec2629070dc512562b7
download libxml2-2.15.4.tar.xz \
    "https://download.gnome.org/sources/libxml2/2.15/libxml2-2.15.4.tar.xz" \
    98087fd181d9070724f3fbc65c7377db03038eb92bd882374daff44940138821

extract zlib-1.3.1.tar.gz zlib-1.3.1
extract bzip2-1.0.8.tar.gz bzip2-1.0.8
extract speex-1.2.1.tar.gz speex-1.2.1
extract opencore-amr-0.1.6.tar.gz opencore-amr-0.1.6
extract dav1d-1.6.0.tar.xz dav1d-1.6.0
extract libxml2-2.15.4.tar.xz libxml2-2.15.4

# zlib treats a defined HAVE_UNISTD_H as present even when FFmpeg later
# includes these headers with HAVE_UNISTD_H set to 0.
sed -i 's/^#ifdef HAVE_UNISTD_H/#if defined(HAVE_UNISTD_H) \&\& HAVE_UNISTD_H/' \
    "$SRC_U/zlib-1.3.1/zconf.h"

echo "Building zlib $COMPILER $ARCH"
ZLIB_OUT="$BUILD_U/zlib"
mkdir -p "$ZLIB_OUT"
if [ ! -f "$PREFIX_U/lib/zlib.lib" ]; then
    for zsrc in adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c \
        gzread.c gzwrite.c infback.c inffast.c inflate.c inftrees.c trees.c \
        uncompr.c zutil.c; do
        "$ZCC" /nologo /MD /O2 /c /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_DEPRECATE \
            /I"$SOURCE_ROOT/build/thirdparty-src/zlib-1.3.1" \
            /Fo"$BUILD_DIR/zlib/${zsrc%.c}.obj" \
            "$SOURCE_ROOT/build/thirdparty-src/zlib-1.3.1/$zsrc"
    done
    (cd "$ZLIB_OUT" && lib.exe /nologo /out:zlib.lib ./*.obj)
    cp -f "$ZLIB_OUT/zlib.lib" "$PREFIX_U/lib/zlib.lib"
    cp -f "$SRC_U/zlib-1.3.1/zlib.h" "$SRC_U/zlib-1.3.1/zconf.h" "$PREFIX_U/include/"
fi
write_pc zlib.pc zlib 1.3.1 "-lz" "-I\${includedir}"

echo "Building bzip2 $COMPILER $ARCH"
BZ_OUT="$BUILD_U/bzip2"
mkdir -p "$BZ_OUT"
if [ ! -f "$PREFIX_U/lib/bz2.lib" ]; then
    for bsrc in blocksort.c huffman.c crctable.c randtable.c compress.c decompress.c bzlib.c; do
        "$ZCC" /nologo /MD /O2 /c /D_CRT_SECURE_NO_WARNINGS \
            /I"$SOURCE_ROOT/build/thirdparty-src/bzip2-1.0.8" \
            /Fo"$BUILD_DIR/bzip2/${bsrc%.c}.obj" \
            "$SOURCE_ROOT/build/thirdparty-src/bzip2-1.0.8/$bsrc"
    done
    (cd "$BZ_OUT" && lib.exe /nologo /out:bz2.lib ./*.obj)
    cp -f "$BZ_OUT/bz2.lib" "$PREFIX_U/lib/bz2.lib"
    cp -f "$SRC_U/bzip2-1.0.8/bzlib.h" "$PREFIX_U/include/"
fi

echo "Building Speex $COMPILER $ARCH"
SPEEX_SRC="$SOURCE_ROOT/build/thirdparty-src/speex-1.2.1"
SPEEX_OUT="$BUILD_U/speex"
mkdir -p "$SPEEX_OUT" "$PREFIX_U/include/speex"
if [ ! -f "$PREFIX_U/lib/speex.lib" ]; then
    cat > "$SOURCE_ROOT/build/thirdparty-src/speex-1.2.1/include/speex/speex_config_types.h" << 'EOF'
#ifndef __SPEEX_TYPES_H__
#define __SPEEX_TYPES_H__
#include <stdint.h>
typedef int16_t spx_int16_t;
typedef uint16_t spx_uint16_t;
typedef int32_t spx_int32_t;
typedef uint32_t spx_uint32_t;
#endif
EOF
    cp -f "$SPEEX_SRC"/include/speex/*.h "$PREFIX_U/include/speex/"
    for ssrc in bits.c cb_search.c exc_10_16_table.c exc_10_32_table.c \
        exc_20_32_table.c exc_5_256_table.c exc_5_64_table.c exc_8_128_table.c \
        filters.c gain_table.c gain_table_lbr.c hexc_10_32_table.c \
        hexc_table.c high_lsp_tables.c kiss_fft.c kiss_fftr.c lpc.c lsp.c \
        lsp_tables_nb.c ltp.c modes.c modes_wb.c nb_celp.c quant_lsp.c \
        sb_celp.c speex.c speex_callbacks.c speex_header.c stereo.c vbr.c vorbis_psy.c \
        vq.c window.c; do
        if [ -f "$SPEEX_SRC/libspeex/$ssrc" ]; then
            "$ZCC" /nologo /MD /O2 /c /D_CRT_SECURE_NO_WARNINGS \
                /DFLOATING_POINT /DUSE_KISS_FFT /DEXPORT= \
                /I"$SPEEX_SRC/include" /I"$SPEEX_SRC/include/speex" /I"$SPEEX_SRC" \
                /Fo"$BUILD_DIR/speex/${ssrc%.c}.obj" \
                "$SPEEX_SRC/libspeex/$ssrc"
        fi
    done
    (cd "$SPEEX_OUT" && lib.exe /nologo /out:speex.lib ./*.obj)
    cp -f "$SPEEX_OUT/speex.lib" "$PREFIX_U/lib/speex.lib"
fi
write_pc speex.pc speex 1.2.1 "-lspeex" "-I\${includedir}"

compile_amr() {
    kind=$1
    outdir=$2
    libname=$3
    shift 3
    mkdir -p "$(to_unix "$outdir")"
    for src in "$@"; do
        base=$(basename "$src" .cpp)
        "$CXXC" /nologo /MD /O2 /EHsc /c /TP /D_CRT_SECURE_NO_WARNINGS \
            /DDISABLE_AMRNB_ENCODER /DDISABLE_AMRWB_ENCODER \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/oscl" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/$kind" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/opencore/codecs_v2/audio/gsm_amr/amr_nb/dec/src" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/opencore/codecs_v2/audio/gsm_amr/amr_nb/enc/src" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/opencore/codecs_v2/audio/gsm_amr/amr_nb/common/include" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/opencore/codecs_v2/audio/gsm_amr/amr_nb/dec/include" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/opencore/codecs_v2/audio/gsm_amr/common/dec/include" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/opencore/codecs_v2/audio/gsm_amr/amr_wb/dec/src" \
            /I"$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6/opencore/codecs_v2/audio/gsm_amr/amr_wb/dec/include" \
            /Fo"$(cygpath -w "$outdir")\\$base.obj" \
            "$src"
    done
    (cd "$(to_unix "$outdir")" && lib.exe /nologo /out:"$libname" ./*.obj)
}

AMR_ROOT="$SOURCE_ROOT/build/thirdparty-src/opencore-amr-0.1.6"
AMR_NB="$AMR_ROOT/opencore/codecs_v2/audio/gsm_amr/amr_nb"
AMR_WB="$AMR_ROOT/opencore/codecs_v2/audio/gsm_amr/amr_wb"

echo "Building OpenCORE AMR-NB $COMPILER $ARCH"
if [ ! -f "$PREFIX_U/lib/opencore-amrnb.lib" ]; then
    mkdir -p "$PREFIX_U/include/opencore-amrnb"
    cp -f "$AMR_ROOT/amrnb/interf_dec.h" "$PREFIX_U/include/opencore-amrnb/"
    nb_srcs="$AMR_ROOT/amrnb/wrapper.cpp"
    for src in "$AMR_NB"/dec/src/*.cpp "$AMR_NB"/common/src/*.cpp; do
        case "$(basename "$src")" in
            decoder_gsm_amr.cpp|pvgsmamrdecoder.cpp|bits2prm.cpp|copy.cpp|div_32.cpp|l_abs.cpp|r_fft.cpp|vad1.cpp|vad2.cpp)
                ;;
            *)
                nb_srcs="$nb_srcs $src"
                ;;
        esac
    done
    compile_amr amrnb "$BUILD_DIR/amrnb" opencore-amrnb.lib $nb_srcs
    cp -f "$(to_unix "$BUILD_DIR")/amrnb/opencore-amrnb.lib" "$PREFIX_U/lib/opencore-amrnb.lib"
fi
write_pc opencore-amrnb.pc opencore-amrnb 0.1.6 "-lopencore-amrnb" "-I\${includedir}"

echo "Building OpenCORE AMR-WB $COMPILER $ARCH"
if [ ! -f "$PREFIX_U/lib/opencore-amrwb.lib" ]; then
    mkdir -p "$PREFIX_U/include/opencore-amrwb"
    cp -f "$AMR_ROOT/amrwb/dec_if.h" "$AMR_ROOT/amrwb/if_rom.h" "$PREFIX_U/include/opencore-amrwb/"
    wb_srcs="$AMR_ROOT/amrwb/wrapper.cpp"
    for src in "$AMR_WB"/dec/src/*.cpp; do
        case "$(basename "$src")" in
            decoder_amr_wb.cpp) ;;
            *) wb_srcs="$wb_srcs $src" ;;
        esac
    done
    compile_amr amrwb "$BUILD_DIR/amrwb" opencore-amrwb.lib $wb_srcs
    cp -f "$(to_unix "$BUILD_DIR")/amrwb/opencore-amrwb.lib" "$PREFIX_U/lib/opencore-amrwb.lib"
fi
write_pc opencore-amrwb.pc opencore-amrwb 0.1.6 "-lopencore-amrwb" "-I\${includedir}"

echo "Building dav1d $COMPILER $ARCH"
DAV1D_BLD="$BUILD_U/dav1d"
if [ ! -f "$PREFIX_U/lib/dav1d.lib" ]; then
    rm -rf "$DAV1D_BLD"
    CC="$ZCC" CXX="$CXXC" meson setup "$BUILD_DIR/dav1d" "$SOURCE_ROOT/build/thirdparty-src/dav1d-1.6.0" \
        --buildtype=release --default-library=static --prefix="$PREFIX" --libdir=lib \
        -Denable_tools=false -Denable_examples=false -Denable_tests=false
    ninja -C "$BUILD_DIR/dav1d"
    ninja -C "$BUILD_DIR/dav1d" install
    if [ -f "$PREFIX_U/lib/libdav1d.a" ]; then
        cp -f "$PREFIX_U/lib/libdav1d.a" "$PREFIX_U/lib/dav1d.lib"
    elif [ -f "$DAV1D_BLD/src/libdav1d.a" ]; then
        cp -f "$DAV1D_BLD/src/libdav1d.a" "$PREFIX_U/lib/dav1d.lib"
    fi
fi
write_pc dav1d.pc dav1d 1.6.0 "-ldav1d" "-I\${includedir}"

echo "Building libxml2 $COMPILER $ARCH"
XML_BLD="$BUILD_U/libxml2"
if [ ! -f "$PREFIX_U/lib/xml2.lib" ]; then
    cmake -S "$SOURCE_ROOT/build/thirdparty-src/libxml2-2.15.4" -B "$BUILD_DIR/libxml2" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER="$CMAKE_C_COMPILER" \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        -DCMAKE_PREFIX_PATH="$PREFIX" \
        -DBUILD_SHARED_LIBS=OFF \
        -DLIBXML2_WITH_PYTHON=OFF \
        -DLIBXML2_WITH_ICONV=OFF \
        -DLIBXML2_WITH_LZMA=OFF \
        -DLIBXML2_WITH_ZLIB=ON \
        -DLIBXML2_WITH_PROGRAMS=OFF \
        -DLIBXML2_WITH_TESTS=OFF \
        -DLIBXML2_WITH_HTTP=OFF
    cmake --build "$BUILD_DIR/libxml2" --config Release
    cmake --install "$BUILD_DIR/libxml2" --config Release
    if [ ! -f "$PREFIX_U/lib/xml2.lib" ] && [ -f "$PREFIX_U/lib/libxml2s.lib" ]; then
        cp -f "$PREFIX_U/lib/libxml2s.lib" "$PREFIX_U/lib/xml2.lib"
    fi
    if [ ! -f "$PREFIX_U/lib/xml2.lib" ] && [ -f "$PREFIX_U/lib/libxml2.lib" ]; then
        cp -f "$PREFIX_U/lib/libxml2.lib" "$PREFIX_U/lib/xml2.lib"
    fi
    if [ ! -f "$PREFIX_U/lib/xml2.lib" ] && [ -f "$BUILD_U/libxml2/libxml2s.lib" ]; then
        cp -f "$BUILD_U/libxml2/libxml2s.lib" "$PREFIX_U/lib/xml2.lib"
    fi
fi
cat > "$PREFIX_U/lib/pkgconfig/libxml-2.0.pc" << EOF
prefix=$PREFIX
exec_prefix=\${prefix}
libdir=\${exec_prefix}/lib
includedir=\${prefix}/include

Name: libXML
Version: 2.15.4
Description: libXML library version2.
Libs: -L\${libdir} -lxml2 -lbcrypt -lz
Cflags: -I\${includedir}/libxml2 -DLIBXML_STATIC
Libs.private: -lbcrypt -lz
EOF

for required in zlib.lib bz2.lib speex.lib opencore-amrnb.lib opencore-amrwb.lib dav1d.lib xml2.lib; do
    if [ ! -f "$PREFIX_U/lib/$required" ]; then
        echo "Native third-party build did not produce $required" >&2
        exit 1
    fi
done

echo "Native third-party libraries are in $PREFIX"
