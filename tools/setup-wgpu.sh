#!/bin/sh
# Prepares the pinned wgpu-native library that Blood's Linux windows need, and wraps Clang so Blood
# finds it. Everything goes into one folder; nothing is installed system-wide.
# usage: tools/setup-wgpu.sh [--prebuilt] [FOLDER]   (default: ~/.local/share/wgpu-native-29.0.1.1)
#
# By default this compiles wgpu-native with its low-memory setting, which needs Rust and takes about
# a minute. The official build reserves some 200 MB of GPU memory for a window this small; this one
# uses under 30. --prebuilt downloads the official build instead.
set -eu

version=29.0.1.1
commit=6aed50955d934ac36049ba8d002034841633ae02
kind=low-memory
if [ "${1:-}" = --prebuilt ]; then
    kind=prebuilt
    shift
fi
prefix=${1:-${XDG_DATA_HOME:-$HOME/.local/share}/wgpu-native-$version}
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd)

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

install_library() { # LIBRARY HEADERS...
    mkdir -p "$prefix/lib" "$prefix/include/webgpu"
    # Without the shared library beside it, the linker builds one self-contained program.
    cp "$1" "$prefix/lib/libwgpu_native.a"
    shift
    cp "$@" "$prefix/include/webgpu/"
    echo "$kind" > "$prefix/kind"
}

build_low_memory() {
    command -v cargo >/dev/null || {
        echo "Building wgpu-native needs Rust. Install it, or run this again with --prebuilt." >&2
        exit 1
    }
    git -c advice.detachedHead=false clone -q --depth 1 --branch "v$version" --recurse-submodules \
        --shallow-submodules https://github.com/gfx-rs/wgpu-native.git "$work/src"
    cd "$work/src"
    [ "$(git rev-parse HEAD)" = "$commit" ] || { echo "wgpu-native v$version is not the expected commit." >&2; exit 1; }
    # The C API cannot set this, so it has to change in the source.
    sed -i 's/memory_hints: Default::default(),/memory_hints: wgt::MemoryHints::MemoryUsage,/' src/conv.rs
    grep -q MemoryHints::MemoryUsage src/conv.rs || { echo "Could not change the memory setting." >&2; exit 1; }
    RUSTUP_TOOLCHAIN=${RUSTUP_TOOLCHAIN:-stable} CARGO_TARGET_DIR="$work/target" cargo build --release --locked >&2
    install_library "$work/target/release/libwgpu_native.a" ffi/webgpu-headers/webgpu.h ffi/wgpu.h
    cd - >/dev/null
}

download_prebuilt() {
    case $(uname -m) in
        x86_64) sum=95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a ;;
        aarch64) sum=015fcdf1dbae82e614a783cc38017e5399ae0927a889fe9b69c9b664bc61b47a ;;
        *) echo "No prebuilt wgpu-native for $(uname -m)." >&2; exit 1 ;;
    esac
    curl -fsSL -o "$work/wgpu.zip" \
        "https://github.com/gfx-rs/wgpu-native/releases/download/v$version/wgpu-linux-$(uname -m)-release.zip"
    echo "$sum  $work/wgpu.zip" | sha256sum -c - >/dev/null
    unzip -q "$work/wgpu.zip" -d "$work/zip"
    install_library "$work/zip/lib/libwgpu_native.a" "$work/zip/include/webgpu/webgpu.h" "$work/zip/include/webgpu/wgpu.h"
}

if [ "$(cat "$prefix/kind" 2>/dev/null)" != "$kind" ]; then
    if [ "$kind" = prebuilt ]; then download_prebuilt; else build_low_memory; fi
fi

# Blood trusts headers beside its compiler, so the wrapper has to live in this same folder.
mkdir -p "$prefix/bin"
cat > "$prefix/bin/wgpu-clang" <<'WRAPPER'
#!/bin/sh
prefix=$(dirname "$(dirname "$(readlink -f "$0")")")
exec clang -DUI_LINUX_HAS_WGPU=1 -I"$prefix/include" -L"$prefix/lib" "$@"
WRAPPER
chmod +x "$prefix/bin/wgpu-clang"
# Quoted for eval, whatever the folder is called.
echo "export BLOOD_CC='$(printf %s "$prefix/bin/wgpu-clang" | sed "s/'/'\\\\''/g")'"
