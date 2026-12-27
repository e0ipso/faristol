#!/usr/bin/env bash
# Turns the built Faristol.app into a self-contained disk image for macOS on Apple silicon.
#
#   make-dmg.sh --app <Faristol.app> --version <semver> --craft-root <dir> --out-dir <dir>
#               [--require-signing]
#
#   --app         The bundle that the CMake build makes in <build>/bin. It is changed in place.
#   --version     The release version. The image is <out-dir>/faristol-<version>-arm64.dmg, the
#                 name that dmgIdentity in packaging/ci/packages.mjs gives.
#   --craft-root  The KDE Craft root: the Qt prefix with bin/macdeployqt and the QML modules of
#                 Qt and the KDE Frameworks.
#   --out-dir     The directory for the image. It is made when it does not exist.
#   --require-signing
#                 Fail when an Apple secret is missing, instead of making an unsigned image.
#                 CI gives it on main pushes, so a misconfigured release uploads nothing.
#
# 1. macdeployqt copies the Qt and KDE Frameworks libraries, plugins and the QML modules that
#    src/*.qml imports into the bundle. The KDE Frameworks QML modules are outside the Qt QML
#    directory, so each Craft QML directory is given with -qmlimport. sign_ad_hoc then signs the
#    whole bundle ad hoc and verifies it, which Apple silicon needs to start it.
# 2. check_bundle checks that the bundle has every row of packaging/runtime-modules.txt except
#    org.kde.desktop (the Linux style), the OpenSSL TLS backend, libcrypto, KSyntaxHighlighting
#    and QtKeychain. It prints each missing item.
# 3. hdiutil makes a compressed (UDZO) image of the bundle and an /Applications link.
# 4. sign_and_notarize signs the bundle and the image with a Developer ID, notarizes the image
#    and staples the ticket, but only when APPLE_CERTIFICATE_P12_BASE64 (base64 of the .p12),
#    APPLE_CERTIFICATE_PASSWORD, APPLE_SIGNING_IDENTITY, APPLE_ID, APPLE_TEAM_ID and
#    APPLE_APP_SPECIFIC_PASSWORD are all set. Then it checks the Gatekeeper assessment and the
#    stapled ticket of the image. Without every secret it prints that signing is skipped, or
#    fails with --require-signing. It never prints these values.
#
# Sourcing the script defines its functions and runs nothing.
#
# Exit status: 0 the image is made, 1 a step failed, 2 usage error.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
packaging=$(dirname -- "$here")
repo=$(dirname -- "$packaging")
apple_secrets="APPLE_CERTIFICATE_P12_BASE64 APPLE_CERTIFICATE_PASSWORD APPLE_SIGNING_IDENTITY APPLE_ID APPLE_TEAM_ID APPLE_APP_SPECIFIC_PASSWORD"
# 1 when --require-signing is given.
require_signing=${require_signing:-0}

usage() { echo "usage: $0 --app <Faristol.app> --version <semver> --craft-root <dir> --out-dir <dir> [--require-signing]"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { echo "ok: $*"; }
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

# check_bundle APP: prints each runtime item that APP does not have, and fails when one is
# missing. QML modules are under Contents/Resources/qml, plugins under Contents/PlugIns and
# libraries under Contents/Frameworks, where macdeployqt puts them.
check_bundle() {
    local app=$1 kind path missing=0
    local qml="$app/Contents/Resources/qml" plugins="$app/Contents/PlugIns" frameworks="$app/Contents/Frameworks"
    while IFS=$'\t' read -r kind path; do
        case "$kind" in
            qml)
                [ "$path" != org.kde.desktop ] || continue
                [ -f "$qml/${path//.//}/qmldir" ] \
                    || { echo "missing: Contents/Resources/qml/${path//.//}/qmldir (QML module $path)" >&2; missing=$((missing + 1)); } ;;
            plugin)
                path=${path%.so}.dylib
                [ -f "$plugins/$path" ] \
                    || { echo "missing: Contents/PlugIns/$path (Qt plugin)" >&2; missing=$((missing + 1)); } ;;
            *) fail "packaging/runtime-modules.txt: unknown kind '$kind'" ;;
        esac
    done < <(rows "$packaging/runtime-modules.txt")
    [ -f "$plugins/tls/libqopensslbackend.dylib" ] \
        || { echo "missing: Contents/PlugIns/tls/libqopensslbackend.dylib (OpenSSL TLS backend)" >&2; missing=$((missing + 1)); }
    compgen -G "$frameworks/libcrypto*.dylib" >/dev/null \
        || { echo "missing: Contents/Frameworks/libcrypto*.dylib (OpenSSL libcrypto)" >&2; missing=$((missing + 1)); }
    compgen -G "$frameworks/*KF6SyntaxHighlighting*" >/dev/null \
        || { echo "missing: Contents/Frameworks/*KF6SyntaxHighlighting* (KSyntaxHighlighting)" >&2; missing=$((missing + 1)); }
    compgen -G "$frameworks/libqt6keychain*.dylib" >/dev/null \
        || { echo "missing: Contents/Frameworks/libqt6keychain*.dylib (QtKeychain)" >&2; missing=$((missing + 1)); }
    [ "$missing" -eq 0 ] || fail "$missing runtime items are missing from $app"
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
    hdiutil create -volname Faristol -srcfolder "$stage" -ov -format UDZO "$dmg" \
        || { rm -rf -- "$stage"; fail "hdiutil cannot make $dmg"; }
    rm -rf -- "$stage"
    pass "made $dmg"
}

# signing_enabled: succeeds when every Apple secret is set and not empty.
signing_enabled() {
    local name
    for name in $apple_secrets; do
        [ -n "${!name-}" ] || return 1
    done
}

# sign_and_notarize APP DMG: when every Apple secret is set, imports the certificate into a
# temporary keychain, signs APP with the hardened runtime, makes DMG again from the signed APP,
# signs DMG, notarizes it, staples the ticket and checks the result. Otherwise prints that
# signing is skipped and changes nothing, or fails when require_signing is 1.
sign_and_notarize() {
    local app=$1 dmg=$2 password line
    if ! signing_enabled; then
        [ "$require_signing" != 1 ] || fail "signing is required, but an Apple secret is not set"
        echo "Signing skipped: Apple secrets not set"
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
    printf '%s' "$APPLE_CERTIFICATE_P12_BASE64" | base64 --decode > "$work/certificate.p12" \
        || fail "APPLE_CERTIFICATE_P12_BASE64 is not base64"
    security import "$work/certificate.p12" -k "$keychain" -f pkcs12 -P "$APPLE_CERTIFICATE_PASSWORD" \
        -T /usr/bin/codesign >/dev/null || fail "cannot import the signing certificate"
    rm -f -- "$work/certificate.p12"
    security set-key-partition-list -S apple-tool:,apple: -s -k "$password" "$keychain" >/dev/null \
        || fail "cannot allow codesign to use the signing key"
    security list-keychains -d user -s "$keychain" ${saved_keychains[@]+"${saved_keychains[@]}"} \
        || fail "cannot add the signing keychain to the search list"

    codesign --deep --force --options runtime --timestamp --keychain "$keychain" \
        --sign "$APPLE_SIGNING_IDENTITY" "$app" || fail "cannot sign $app"
    codesign --verify --deep --strict "$app" || fail "the signature of $app does not verify"
    pass "signed $app"
    make_dmg "$app" "$dmg"
    codesign --force --timestamp --keychain "$keychain" --sign "$APPLE_SIGNING_IDENTITY" "$dmg" \
        || fail "cannot sign $dmg"
    xcrun notarytool submit "$dmg" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" \
        --password "$APPLE_APP_SPECIFIC_PASSWORD" --wait || fail "notarization of $dmg failed"
    xcrun stapler staple "$dmg" || fail "cannot staple the notarization ticket to $dmg"
    xcrun stapler validate "$dmg" || fail "the notarization ticket of $dmg does not validate"
    spctl --assess --type open --context context:primary-signature --verbose=2 "$dmg" \
        || fail "Gatekeeper rejects $dmg"
    pass "signed, notarized and stapled $dmg"
}

# deploy APP CRAFT_ROOT: runs the macdeployqt of CRAFT_ROOT on APP with the QML modules that
# src/*.qml imports and every Craft QML directory.
deploy() {
    local app=$1 craft=$2 dir
    local macdeployqt="$craft/bin/macdeployqt"
    [ -x "$macdeployqt" ] || fail "$macdeployqt is not an executable"
    local args=("$app" "-qmldir=$repo/src" "-libpath=$craft/lib")
    for dir in "$craft/qml" "$craft/lib/qml"; do
        [ -d "$dir" ] && args+=("-qmlimport=$dir")
    done
    [ -f "$craft/qml/org/kde/kirigami/qmldir" ] || [ -f "$craft/lib/qml/org/kde/kirigami/qmldir" ] \
        || fail "no Kirigami QML module in $craft/qml or $craft/lib/qml"
    "$macdeployqt" "${args[@]}" || fail "macdeployqt failed"
    pass "deployed the Qt and KDE runtime into $app"
}

# sign_ad_hoc APP: signs every file of APP ad hoc again and checks the signature. Apple silicon
# runs no code without a valid signature, and macdeployqt can leave a copied framework with a
# signature that no longer matches its files. A Developer ID signature replaces this one later.
sign_ad_hoc() {
    local app=$1
    codesign --force --deep --sign - "$app" || fail "cannot sign $app ad hoc"
    codesign --verify --deep --strict "$app" || fail "the ad hoc signature of $app does not verify"
    pass "signed $app ad hoc"
}

main() {
    local app='' version='' craft='' out=''
    while [ $# -gt 0 ]; do
        case "$1" in
            --app|--version|--craft-root|--out-dir)
                [ $# -ge 2 ] || { usage >&2; exit 2; }
                case "$1" in
                    --app) app=$2 ;; --version) version=$2 ;; --craft-root) craft=$2 ;; --out-dir) out=$2 ;;
                esac
                shift 2 ;;
            --require-signing) require_signing=1; shift ;;
            -h|--help) usage; exit 0 ;;
            *) usage >&2; exit 2 ;;
        esac
    done
    if [ -z "$app" ] || [ -z "$version" ] || [ -z "$craft" ] || [ -z "$out" ] || [ ! -d "$app" ] || [ ! -d "$craft" ]; then
        usage >&2; exit 2
    fi
    # native-version.sh treats an option such as --help as a request, not a version.
    [[ $version != -* ]] || { printf '%s is not a version.\n' "$version" >&2; exit 2; }
    "$packaging/scripts/native-version.sh" "$version" >/dev/null || exit 2

    trap cleanup EXIT
    deploy "$app" "$craft"
    sign_ad_hoc "$app"
    check_bundle "$app"
    mkdir -p -- "$out"
    local dmg
    dmg="$(cd -- "$out" && pwd)/faristol-$version-arm64.dmg"
    make_dmg "$app" "$dmg"
    sign_and_notarize "$app" "$dmg"
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    main "$@"
fi
