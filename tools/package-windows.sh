#!/bin/sh
# Builds dist/Clickity.exe on Linux, with Microsoft's headers and libraries from cargo-xwin.
# usage: tools/package-windows.sh
set -eu
cd "$(dirname "$0")/.."
xwin=${XWIN_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/cargo-xwin/xwin}
prefix=${XDG_DATA_HOME:-$HOME/.local/share}/clickity-windows-sdk

if [ ! -d "$xwin/crt" ]; then
    echo "The Windows SDK is missing. Fetch it with: cargo install cargo-xwin && cargo xwin cache xwin" >&2
    exit 1
fi

# Blood trusts headers beside its compiler, so the SDK goes into the same folder as a wrapper. Hard
# links keep it from taking up the space twice.
link() { cp -al "$1" "$2" 2>/dev/null || { rm -rf "$2"; cp -a "$1" "$2"; }; }
if [ ! -f "$prefix/complete" ]; then
    rm -rf "$prefix"
    mkdir -p "$prefix/bin" "$prefix/include" "$prefix/lib"
    link "$xwin/crt/include" "$prefix/include/crt"
    link "$xwin/crt/lib/x86_64" "$prefix/lib/crt"
    for part in ucrt um shared; do link "$xwin/sdk/include/$part" "$prefix/include/$part"; done
    for part in ucrt um; do
        for lib in "$xwin/sdk/lib/$part/x86_64" "$xwin"/sdk/lib/10.*/$part/x86_64; do
            if [ -d "$lib" ] && [ ! -d "$prefix/lib/$part" ]; then link "$lib" "$prefix/lib/$part"; fi
        done
    done
    touch "$prefix/complete"
fi
cat > "$prefix/bin/clang" <<'WRAPPER'
#!/bin/sh
prefix=$(dirname "$(dirname "$(readlink -f "$0")")")
# Blood links VCRUNTIME140.dll, which Windows does not come with, and has no setting for it yet
# (https://github.com/anomalyco/blood/issues/1470). This builds that part in. The rest of the C
# runtime stays a DLL, as it is part of Windows 10 and later.
for arg; do
    shift
    case $arg in
        -lmsvcrt) arg=-llibcmt ;;
        -lvcruntime) arg=-llibvcruntime ;;
    esac
    set -- "$@" "$arg"
done
exec clang -Wno-unused-command-line-argument \
    -Xlinker -nodefaultlib:msvcrt -Xlinker -nodefaultlib:libucrt \
    -isystem "$prefix/include/crt" -isystem "$prefix/include/ucrt" \
    -isystem "$prefix/include/um" -isystem "$prefix/include/shared" \
    -Xlinker "-libpath:$prefix/lib/crt" -Xlinker "-libpath:$prefix/lib/ucrt" -Xlinker "-libpath:$prefix/lib/um" "$@"
WRAPPER
chmod +x "$prefix/bin/clang"

mkdir -p dist
BLOOD_CPU=x86-64 BLOOD_CC="$prefix/bin/clang" blood build --target windows-x64 -o dist/Clickity.exe
