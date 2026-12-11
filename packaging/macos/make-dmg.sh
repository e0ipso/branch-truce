#!/usr/bin/env bash
# Turns the built "Branch Truce.app" into a self-contained disk image for macOS on Apple silicon,
# and prints the path of the image.
#
#   make-dmg.sh --app <Branch Truce.app> --craft-root <dir> --out-dir <dir> [--version <semver>]
#               [--require-signing]
#
#   --app         The bundle that the CMake build makes in <build>/src/app. It is changed in place.
#   --craft-root  The KDE Craft root: the Qt prefix with bin/macdeployqt and the QML modules of
#                 Qt and the KDE Frameworks.
#   --out-dir     The directory for the image. It is made when it does not exist.
#   --version     The release version. Without it, the version is CFBundleLongVersionString of the
#                 bundle, which CMake sets to the version it resolved. With it, the two must be the
#                 same. The image is <out-dir>/branch-truce-<version>-arm64.dmg, the name that
#                 packaging/ci/semantic-release.js expects.
#   --require-signing
#                 Fail before any work when an Apple value is not set. Release builds use it, so a
#                 release never gets an unsigned image.
#
# 1. macdeployqt copies the Qt and KDE Frameworks libraries, plugins and the QML modules that
#    src/ui/*.qml imports into the bundle. The KDE Frameworks QML modules are outside the Qt QML
#    directory, so each Craft QML directory is given with -qmlimport. macdeployqt signs the
#    bundle ad hoc, which Apple silicon needs to start it.
# 2. check_bundle checks that the bundle has every row of packaging/runtime-modules.txt except
#    the Linux-only ones (the org.kde.desktop style and the Wayland shell plugin), and the
#    KSyntaxHighlighting and Kirigami libraries. It prints each missing item.
# 3. hdiutil makes a compressed (UDZO) image of the bundle and an /Applications link.
# 4. sign_and_notarize signs the bundle and the image with a Developer ID, notarizes the image,
#    staples the ticket and checks the result with codesign, spctl and stapler, but only when
#    APPLE_CERTIFICATE_P12_BASE64 (base64 of the .p12), APPLE_CERTIFICATE_PASSWORD,
#    APPLE_SIGNING_IDENTITY, APPLE_ID, APPLE_TEAM_ID and APPLE_APP_SPECIFIC_PASSWORD are all set.
#    Otherwise it prints that signing is skipped. It never prints these values.
#
# Progress goes to standard error; standard output has only the path of the image.
#
# Sourcing the script defines its functions and runs nothing.
#
# Exit status: 0 the image is made, 1 a step failed, 2 usage error.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
packaging=$(dirname -- "$here")
repo=$(dirname -- "$packaging")
apple_secrets="APPLE_CERTIFICATE_P12_BASE64 APPLE_CERTIFICATE_PASSWORD APPLE_SIGNING_IDENTITY APPLE_ID APPLE_TEAM_ID APPLE_APP_SPECIFIC_PASSWORD"

usage() { echo "usage: $0 --app <Branch Truce.app> --craft-root <dir> --out-dir <dir> [--version <semver>] [--require-signing]"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { echo "ok: $*" >&2; }
# rows FILE: the non-comment, non-blank lines of FILE.
rows() { grep -v -e '^#' -e '^[[:space:]]*$' "$1"; }

# cleanup: removes the temporary files and the signing keychain, and restores the keychain
# search list. It never changes the exit status.
work='' keychain=''
saved_keychains=()
cleanup() {
    if [ -n "$keychain" ]; then
        if [ "${#saved_keychains[@]}" -gt 0 ]; then
            security list-keychains -d user -s "${saved_keychains[@]}" || true
        fi
        security delete-keychain "$keychain" 2>/dev/null || true
    fi
    if [ -n "$work" ]; then rm -rf -- "$work" 2>/dev/null || echo "warning: cannot remove $work" >&2; fi
}

# bundle_version APP: prints CFBundleLongVersionString from the Info.plist of APP.
bundle_version() {
    plutil -extract CFBundleLongVersionString raw -o - "$1/Contents/Info.plist" \
        || fail "cannot read CFBundleLongVersionString from $1/Contents/Info.plist"
}

# has_library DIR NAME: succeeds when DIR has libNAME.dylib, libNAME.<n>...dylib or
# NAME.framework/NAME as a regular file. -f follows links, so a dangling link does not count.
has_library() {
    local dir=$1 name=$2 candidate
    for candidate in "$dir/lib$name.dylib" "$dir/$name.framework/$name" "$dir/lib$name".[0-9]*.dylib; do
        [ -f "$candidate" ] && return 0
    done
    return 1
}

# check_bundle APP: prints each runtime item that APP does not have, and fails when one is
# missing. A QML module <a.b.c> is Contents/Resources/qml/a/b/c/qmldir, a plugin <dir>/<name>.so
# is Contents/PlugIns/<dir>/<name>.dylib, and libraries are in Contents/Frameworks, where
# macdeployqt puts them.
check_bundle() {
    local app=$1 kind path missing=0 name
    local qml="$app/Contents/Resources/qml" plugins="$app/Contents/PlugIns" frameworks="$app/Contents/Frameworks"
    while IFS=$'\t' read -r kind path; do
        case "$kind" in
            qml)
                # The KDE desktop style is for Linux; macOS uses Qt's own styles.
                [ "$path" != org.kde.desktop ] || continue
                [ -f "$qml/${path//.//}/qmldir" ] \
                    || { echo "missing: Contents/Resources/qml/${path//.//}/qmldir (QML module $path)" >&2; missing=$((missing + 1)); } ;;
            plugin)
                # macOS has no Wayland.
                [[ $path != wayland-shell-integration/* ]] || continue
                path=${path%.so}.dylib
                [ -f "$plugins/$path" ] \
                    || { echo "missing: Contents/PlugIns/$path (Qt plugin)" >&2; missing=$((missing + 1)); } ;;
            *) fail "packaging/runtime-modules.txt: unknown kind '$kind'" ;;
        esac
    done < <(rows "$packaging/runtime-modules.txt")
    # KF6 names the Kirigami library libKirigami; libKirigamiPlatform alone does not count.
    for name in KF6SyntaxHighlighting Kirigami; do
        has_library "$frameworks" "$name" \
            || { echo "missing: Contents/Frameworks/lib$name*.dylib ($name)" >&2; missing=$((missing + 1)); }
    done
    if [ "$missing" -ne 0 ]; then
        echo "Contents/Frameworks holds:" >&2
        ls -1 -- "$frameworks" >&2 || true
        fail "$missing runtime items are missing from $app"
    fi
    pass "$app has every runtime item"
}

# make_dmg APP DMG: makes DMG, a compressed image with APP and a link to /Applications.
make_dmg() {
    local app=$1 dmg=$2 stage
    stage=$(mktemp -d)
    # ditto keeps the symbolic links and signatures of the frameworks.
    ditto "$app" "$stage/$(basename -- "$app")" || { rm -rf -- "$stage"; fail "cannot copy $app"; }
    ln -s /Applications "$stage/Applications"
    rm -f -- "$dmg"
    hdiutil create -volname "Branch Truce" -srcfolder "$stage" -ov -format UDZO "$dmg" >&2 \
        || { rm -rf -- "$stage"; fail "hdiutil cannot make $dmg"; }
    rm -rf -- "$stage"
    pass "made $dmg"
}

# missing_secrets: prints the name of each Apple value that is not set or is empty.
missing_secrets() {
    local name
    for name in $apple_secrets; do
        [ -n "${!name-}" ] || echo "$name"
    done
}

# signing_enabled: succeeds when every Apple value is set and not empty.
signing_enabled() { [ -z "$(missing_secrets)" ]; }

# require_signing: fails and names each Apple value that is not set.
require_signing() {
    local missing
    missing=$(missing_secrets)
    [ -z "$missing" ] || fail "signing is required, but these values are not set: ${missing//$'\n'/ }"
}

# sign_and_notarize APP DMG: when every Apple secret is set, imports the certificate into a
# temporary keychain, signs APP with the hardened runtime, makes DMG again from the signed APP,
# signs DMG, notarizes it and staples the ticket. Otherwise prints that signing is skipped and
# changes nothing.
sign_and_notarize() {
    local app=$1 dmg=$2 password line
    if ! signing_enabled; then
        echo "Signing skipped: Apple secrets not set" >&2
        return 0
    fi
    trap cleanup EXIT
    [ -n "$work" ] || work=$(mktemp -d)
    keychain="$work/signing.keychain-db"
    password=$(uuidgen)
    # security list-keychains prints each path indented and in double quotes.
    while IFS= read -r line; do
        line=${line#"${line%%[![:space:]]*}"}; line=${line#\"}; saved_keychains+=("${line%\"}")
    done < <(security list-keychains -d user)
    security create-keychain -p "$password" "$keychain" || fail "cannot create the signing keychain"
    security set-keychain-settings -lut 21600 "$keychain"
    security unlock-keychain -p "$password" "$keychain" || fail "cannot unlock the signing keychain"
    (umask 077 && printf '%s' "$APPLE_CERTIFICATE_P12_BASE64" | base64 --decode > "$work/certificate.p12") \
        || fail "APPLE_CERTIFICATE_P12_BASE64 is not base64"
    security import "$work/certificate.p12" -k "$keychain" -f pkcs12 -P "$APPLE_CERTIFICATE_PASSWORD" \
        -T /usr/bin/codesign >/dev/null || fail "cannot import the signing certificate"
    rm -f -- "$work/certificate.p12"
    security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$password" "$keychain" >/dev/null \
        || fail "cannot allow codesign to use the signing key"
    security list-keychains -d user -s "$keychain" ${saved_keychains[@]+"${saved_keychains[@]}"} \
        || fail "cannot add the signing keychain to the search list"

    codesign --deep --force --options runtime --timestamp --keychain "$keychain" \
        --sign "$APPLE_SIGNING_IDENTITY" "$app" >&2 || fail "cannot sign $app"
    codesign --verify --deep --strict "$app" >&2 || fail "the signature of $app does not verify"
    pass "signed $app"
    make_dmg "$app" "$dmg"
    codesign --force --timestamp --keychain "$keychain" --sign "$APPLE_SIGNING_IDENTITY" "$dmg" >&2 \
        || fail "cannot sign $dmg"
    xcrun notarytool submit "$dmg" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" \
        --password "$APPLE_APP_SPECIFIC_PASSWORD" --wait >&2 || fail "notarization of $dmg failed"
    xcrun stapler staple "$dmg" >&2 || fail "cannot staple the notarization ticket to $dmg"
    codesign --verify --strict --verbose=2 "$dmg" >&2 || fail "the signature of $dmg does not verify"
    spctl --assess --type open --context context:primary-signature --verbose=2 "$dmg" >&2 \
        || fail "Gatekeeper rejects $dmg"
    xcrun stapler validate "$dmg" >&2 || fail "the notarization ticket of $dmg does not validate"
    pass "signed, notarized and stapled $dmg"
}

# deploy APP CRAFT_ROOT: runs the macdeployqt of CRAFT_ROOT on APP with the QML modules that
# src/ui/*.qml imports and every Craft QML directory.
deploy() {
    local app=$1 craft=$2 dir
    local macdeployqt="$craft/bin/macdeployqt"
    [ -x "$macdeployqt" ] || fail "$macdeployqt is not an executable"
    local args=("$app" "-qmldir=$repo/src/ui" "-libpath=$craft/lib")
    for dir in "$craft/qml" "$craft/lib/qml"; do
        [ -d "$dir" ] && args+=("-qmlimport=$dir")
    done
    [ -f "$craft/qml/org/kde/kirigami/qmldir" ] || [ -f "$craft/lib/qml/org/kde/kirigami/qmldir" ] \
        || fail "no Kirigami QML module in $craft/qml or $craft/lib/qml"
    "$macdeployqt" "${args[@]}" >&2 || fail "macdeployqt failed"
    pass "deployed the Qt and KDE runtime into $app"
}

# resolve_version APP VERSION: prints VERSION, or the bundle version when VERSION is empty. Fails
# when they differ, or when the version cannot be a package version.
resolve_version() {
    local app=$1 version=$2 bundle
    bundle=$(bundle_version "$app")
    if [ -z "$version" ]; then
        version=$bundle
    elif [ "$version" != "$bundle" ]; then
        fail "--version $version is not the bundle version $bundle"
    fi
    # native-version.sh treats an option such as --help as a request, not a version.
    [[ $version != -* ]] || { printf '%s is not a version.\n' "$version" >&2; exit 2; }
    "$packaging/scripts/native-version.sh" "$version" >/dev/null || exit 2
    printf '%s\n' "$version"
}

main() {
    local app='' version='' craft='' out='' require=0
    while [ $# -gt 0 ]; do
        case "$1" in
            --app|--version|--craft-root|--out-dir)
                if [ $# -lt 2 ] || [ -z "$2" ]; then usage >&2; exit 2; fi
                case "$1" in
                    --app) app=$2 ;; --version) version=$2 ;; --craft-root) craft=$2 ;; --out-dir) out=$2 ;;
                esac
                shift 2 ;;
            --require-signing) require=1; shift ;;
            -h|--help) usage; exit 0 ;;
            *) usage >&2; exit 2 ;;
        esac
    done
    if [ -z "$app" ] || [ -z "$craft" ] || [ -z "$out" ] || [ ! -d "$app" ] || [ ! -d "$craft" ]; then
        usage >&2; exit 2
    fi
    [ "$require" -eq 0 ] || require_signing
    version=$(resolve_version "$app" "$version")

    trap cleanup EXIT
    deploy "$app" "$craft"
    check_bundle "$app"
    mkdir -p -- "$out"
    local dmg
    dmg="$(cd -- "$out" && pwd)/branch-truce-$version-arm64.dmg"
    make_dmg "$app" "$dmg"
    sign_and_notarize "$app" "$dmg"
    printf '%s\n' "$dmg"
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    main "$@"
fi
