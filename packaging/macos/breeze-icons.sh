#!/usr/bin/env bash
# Gets the Breeze icon theme that a non-Linux build compiles in, and prints its directory.
# cmake/BranchTruceBreezeIcons.cmake runs it at configure time, unless BRANCH_TRUCE_BREEZE_ICONS_DIR
# names a theme directory already.
#
#   breeze-icons.sh <dir>
#
# The Craft breeze-icons blueprint installs only a compiled icon library on macOS
# (SKIP_INSTALL_ICONS), not the theme files. So this script downloads the breeze-icons release of
# the KDE Frameworks version that Craft installs (packaging/macos/CraftSettings.ini), checks its
# SHA-256 and unpacks it into <dir>. Then it writes icons/index.theme as the breeze-icons build
# does: breeze.theme.in followed by commonthemeinfo.theme.in. The icons are the SVG files of the
# release. The 24 px copies that the breeze-icons build makes are left out, since SVG icons scale.
#
# BREEZE_ICONS_ARCHIVE names a local copy of the release archive to use instead of a download. Its
# SHA-256 is checked too.
#
# Exit status: 0 the theme is ready, 1 a download, checksum or unpack failure, 2 usage error.
set -euo pipefail

version=6.32.0
sha256=3e14087f180ece104dbf9cb23f2c7140759b9dd7c35d8d9defdfcfdee538628f
url="https://download.kde.org/stable/frameworks/${version%.*}/breeze-icons-$version.tar.xz"

usage() { echo "usage: $0 <dir>"; }
fail() { echo "FAIL: $*" >&2; exit 1; }

# file_sha256 FILE: prints the SHA-256 of FILE.
file_sha256() {
    local sum
    if command -v sha256sum >/dev/null; then
        sum=$(sha256sum -- "$1")
    else
        sum=$(shasum -a 256 -- "$1")
    fi
    printf '%s\n' "${sum%% *}"
}

# theme_index ICONS: writes ICONS/index.theme from the theme templates in ICONS.
theme_index() {
    local icons=$1
    cat -- "$icons/breeze.theme.in" "$icons/commonthemeinfo.theme.in" > "$icons/index.theme" \
        || fail "cannot write $icons/index.theme"
}

main() {
    if [ $# -ne 1 ] || [ -z "$1" ]; then usage >&2; exit 2; fi
    case "$1" in -h|--help) usage; exit 0 ;; -*) usage >&2; exit 2 ;; esac
    mkdir -p -- "$1"
    local dir archive actual
    dir=$(cd -- "$1" && pwd)
    archive=${BREEZE_ICONS_ARCHIVE:-$dir/breeze-icons-$version.tar.xz}
    if [ -z "${BREEZE_ICONS_ARCHIVE:-}" ]; then
        curl --fail --silent --show-error --location --retry 3 --output "$archive" "$url" \
            || fail "cannot download $url"
    fi
    actual=$(file_sha256 "$archive") || fail "cannot read $archive"
    [ "$actual" = "$sha256" ] || fail "$archive has SHA-256 $actual, not $sha256"
    rm -rf -- "$dir/breeze-icons-$version"
    tar -xf "$archive" -C "$dir" || fail "cannot unpack $archive"
    theme_index "$dir/breeze-icons-$version/icons"
    printf '%s\n' "$dir/breeze-icons-$version/icons"
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    main "$@"
fi
