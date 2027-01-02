#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build a Debian-managed generic or locally optimised package.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
VERSION=$(tr -d '\n\r' <"$ROOT/VERSION")
PACKAGE_VERSION=${DEB_PACKAGE_VERSION:-$VERSION}
ARCH=${DEB_HOST_ARCH:-$(dpkg --print-architecture)}
BUILD_FLAVOR=${LD_BUILD_FLAVOR:-generic}
BUILD_TESTING=${LD_BUILD_TESTING:-OFF}
BUILD=${BUILD_DIR:-"$ROOT/build-deb-$BUILD_FLAVOR"}
OUTPUT=${OUTPUT_PATH:-"$ROOT/Defragmenter-${PACKAGE_VERSION}-${ARCH}.deb"}
[ ! -L /Temporary ] || { echo '/Temporary must not be a symbolic link' >&2; exit 1; }
# Source and Debian package builds run without system privileges.
scratch=/Temporary
if [ ! -d "$scratch" ] || [ ! -w "$scratch" ]; then scratch=${TMPDIR:-/tmp}; fi
case "$scratch" in /*) ;; *) echo 'An absolute build directory is required' >&2; exit 1 ;; esac
STAGE=$(mktemp -d -- "$scratch/defragmenter-deb.XXXXXX")
export TMPDIR="$STAGE" TMP="$STAGE" TEMP="$STAGE"
trap 'rm -rf "$STAGE"' EXIT HUP INT TERM

if [ "$ARCH" != amd64 ]; then
    printf '%s\n' "Defragmenter $VERSION release packages support amd64 only." >&2
    exit 1
fi
case "$BUILD_FLAVOR" in
    generic) FLAVOR_DESCRIPTION='Generic x86-64 build for broad amd64 compatibility.' ;;
    native) FLAVOR_DESCRIPTION='Locally compiled build optimised for this machine CPU.' ;;
    *) printf 'Unknown LD_BUILD_FLAVOR: %s\n' "$BUILD_FLAVOR" >&2; exit 1 ;;
esac
case "$BUILD_TESTING" in ON|OFF) ;; *) printf 'LD_BUILD_TESTING must be ON or OFF, not %s\n' "$BUILD_TESTING" >&2; exit 1 ;; esac

default_build_jobs() {
    online=$(getconf _NPROCESSORS_ONLN 2>/dev/null || printf '2')
    case "$online" in ''|*[!0-9]*) online=2 ;; esac
    [ "$online" -gt 1 ] && printf '%s\n' "$((online - 1))" || printf '1\n'
}
BUILD_JOBS_EFFECTIVE=${BUILD_JOBS:-$(default_build_jobs)}

set -- -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DLD_ENABLE_WERROR=ON \
    -DBUILD_TESTING="$BUILD_TESTING" -DCMAKE_INSTALL_PREFIX=/usr
if [ "$BUILD_FLAVOR" = generic ]; then
    set -- "$@" -DLD_GENERIC_AMD64=ON -DLD_NATIVE_OPTIMIZATION=OFF
else
    set -- "$@" -DLD_GENERIC_AMD64=OFF -DLD_NATIVE_OPTIMIZATION=ON
fi
cmake "$@"
cmake --build "$BUILD" -j"$BUILD_JOBS_EFFECTIVE"
DESTDIR="$STAGE/root" cmake --install "$BUILD"

# Install the versioned, CI-qualified manual without running a generator.
DOC_ROOT="$STAGE/root/System/Resources/Manuals/Programs"
mkdir -p "$DOC_ROOT"
install -m 0644 "$ROOT/packaging/Defragmenter.pdf" "$DOC_ROOT/Defragmenter.pdf"
[ "$(head -c 5 "$DOC_ROOT/Defragmenter.pdf")" = '%PDF-' ] || {
    echo 'Defragmenter user manual is not a PDF' >&2; exit 1;
}
[ ! -e "$DOC_ROOT/Defragmenter" ] || {
    echo 'Old Defragmenter documentation folder is still staged' >&2; exit 1;
}
[ "$(find "$DOC_ROOT" -maxdepth 1 -type f | wc -l)" -eq 1 ] || {
    echo 'Exactly one Defragmenter manual must be staged' >&2; exit 1;
}

# The native OS keeps all launchable programs directly in /Programs.
# Defragmenter's private executables live in /System/Commands/Defragmenter,
# not in the OS-owned filesystem implementation namespace.
for program in Defragmenter "Defragmenter Test Media"; do
    [ -x "$STAGE/root/Programs/$program" ] || {
        printf "Missing /Programs/%s from package stage\n" "$program" >&2
        exit 1
    }
    [ ! -e "$STAGE/root/usr/bin/$program" ] || {
        printf "Obsolete /usr/bin/%s shipped by package\n" "$program" >&2
        exit 1
    }
done

# The shipped package has exactly two user-launchable Defragmenter files.
[ ! -e "$STAGE/root/Programs/defragmenter-desktop" ] || {
    echo 'Unapproved third Defragmenter executable' >&2; exit 1;
}
[ ! -e "$STAGE/root/System/Libraries/Filesystems/Defragmenter" ] || {
    echo 'Defragmenter private programs must not be filesystem drivers' >&2; exit 1;
}
# The old Linux private application roots must not remain in this package.
for old in usr/lib/defragmenter usr/share/doc/defragmenter; do
    [ ! -e "$STAGE/root/$old" ] || {
        printf 'Obsolete private Defragmenter path still packaged: %s\n' "$old" >&2
        exit 1
    }
done
for resource in \
    System/Commands/Defragmenter/Mapper \
    "System/Commands/Defragmenter/Operation Engine" \
    "System/Commands/Defragmenter/Privileged Helper" \
    System/Resources/Manuals/Programs/Defragmenter.pdf \
    "System/Resources/Themes/Defragmenter/Hero Landscape.jpg"
do
    [ -f "$STAGE/root/$resource" ] || {
        printf 'Missing required native system resource: %s\n' "$resource" >&2
        exit 1
    }
done

# Only the generic native consumers may be installed. A format-specific
# command, including a legacy metadata worker, cannot ship in this package.
if find "$STAGE/root/System/Commands/Defragmenter" -mindepth 2 -type f -print -quit | grep -q .; then
    echo 'Filesystem-specific command escaped the test-only build' >&2
    exit 1
fi

# Menu launchers must point to canonical native artwork. Nemo's icon for
# an executable file is a separate per-user metadata concern.
grep -Fxq 'Icon=/System/Resources/Icons/Programs/Defragmenter.png' \
    "$ROOT/packaging/io.github.defragmenter.desktop"
grep -Fxq 'Icon=/System/Resources/Icons/Programs/Defragmenter.png' \
    "$ROOT/packaging/io.github.defragmenter.TestMedia.desktop"
SOURCE_ICON="$ROOT/packaging/io.github.defragmenter.png"
for INSTALLED_ICON in \
    "$STAGE/root/System/Resources/Icons/Programs/Defragmenter.png" \
    "$STAGE/root/usr/share/icons/hicolor/96x96/apps/io.github.defragmenter.png" \
    "$STAGE/root/usr/share/app-install/icons/defragmenter.png"
do
    [ -f "$INSTALLED_ICON" ] || { printf 'Required Defragmenter icon missing from package stage: %s\n' "$INSTALLED_ICON" >&2; exit 1; }
    cmp -s "$SOURCE_ICON" "$INSTALLED_ICON" || { printf 'Packaged Defragmenter icon differs from approved artwork: %s\n' "$INSTALLED_ICON" >&2; exit 1; }
done

# MB Corpo is persistent machine state. The package owns only the bootstrap,
# never another copy of the three TTF files.
if find "$STAGE/root" -type f -name 'mb_corpo_*.ttf' | grep -q .; then
    printf '%s\n' 'Defragmenter package must not contain duplicate MB Corpo font binaries.' >&2
    exit 1
fi
install -D -m 0755 "$ROOT/packaging/ensure-native-fonts.sh" \
    "$STAGE/root/System/Commands/Defragmenter/Ensure Fonts"

mkdir -p "$STAGE/root/DEBIAN"
INSTALLED_SIZE=$(du -sk "$STAGE/root/usr" "$STAGE/root/Programs" "$STAGE/root/System" | awk '{sum += $1} END {print sum}')
{
    printf 'Package: defragmenter\n'
    printf 'Version: %s\n' "$PACKAGE_VERSION"
    printf 'Section: utils\n'
    printf 'Priority: optional\n'
    printf 'Architecture: %s\n' "$ARCH"
    printf 'Maintainer: Shannon Smith\n'
    printf 'X-Defragmenter-Build: %s\n' "$BUILD_FLAVOR"
    printf 'Depends: expansion (>= 0.3.0), filesystem (>= 0.2.0), dos (>= 0.4.0), intuition (>= 0.5.1), graphics (>= 0.2.1), gadtools (>= 0.5.1), asl (>= 0.5.1), libgtk-3-0t64, fontconfig, pkexec | policykit-1, polkitd | policykit-1, ca-certificates, xz-utils, wget | curl, desktop-file-utils, udisks2, libssl3t64, libstdc++6\n'
    printf 'Installed-Size: %s\n' "$INSTALLED_SIZE"
    printf 'Description: Safe direct filesystem analysis and canonical layout rewriting\n'
    printf ' Defragmenter analyses filesystem allocation and safely rewrites\n'
    printf ' supported unmounted volumes through independently installed Common V2 modules.\n'
    printf ' Filesystem support and operation availability are determined at runtime by the providers.\n'
    printf ' The package also includes the separate all-C GTK\n'
    printf ' Defragmenter Test Media program for building sacrificial field-test disks.\n'
    printf ' Shared MB Corpo typography is established in the native machine font cache when required.\n'
    printf ' %s\n' "$FLAVOR_DESCRIPTION"
} >"$STAGE/root/DEBIAN/control"
cat >"$STAGE/root/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
"/System/Commands/Defragmenter/Ensure Fonts"
# Debian retires the two package-owned legacy files on upgrade. Remove only
# the now-empty folder; preserve any unrelated user files in it.
rmdir -- /System/Resources/Documentation/Defragmenter 2>/dev/null || true
command -v update-desktop-database >/dev/null 2>&1 && \
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && \
    gtk-update-icon-cache -q /usr/share/icons/hicolor >/dev/null 2>&1 || true
exit 0
EOF
cat >"$STAGE/root/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
# Shared native fonts and their Fontconfig registration deliberately survive
# removal of any individual application.
command -v update-desktop-database >/dev/null 2>&1 && \
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && \
    gtk-update-icon-cache -q /usr/share/icons/hicolor >/dev/null 2>&1 || true
exit 0
EOF
chmod 0755 "$STAGE/root/DEBIAN/postinst" "$STAGE/root/DEBIAN/postrm"
(
    cd "$STAGE/root"
    find usr Programs System -type f -print0 | sort -z | xargs -0 md5sum >DEBIAN/md5sums
)
chmod 0644 "$STAGE/root/DEBIAN/control" "$STAGE/root/DEBIAN/md5sums"
dpkg-deb --root-owner-group --build "$STAGE/root" "$OUTPUT"
printf '%s\n' "$OUTPUT"
