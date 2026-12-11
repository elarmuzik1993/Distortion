#!/usr/bin/env bash
# =============================================================================
# build_pkg.sh — build a macOS distribution .pkg for Sledge Distortion.
#
# Assembles the built VST3 + AU + Standalone artefacts into a single
# double-clickable installer that drops each format into its system location:
#   VST3       -> /Library/Audio/Plug-Ins/VST3
#   AU         -> /Library/Audio/Plug-Ins/Components
#   Standalone -> /Applications
#
# Component .pkgs are built with pkgbuild and stitched together with
# productbuild + installer/macos/distribution.xml.
#
# The installer .pkg is signed with a "Developer ID Installer" identity ONLY
# when APPLE_INSTALLER_IDENTITY is set (mirrors the inert-until-secrets Windows
# signing). Without it an unsigned .pkg is produced — Gatekeeper will warn, but
# the build still succeeds so CI stays green before an Apple account exists.
#
# Usage:
#   installer/macos/build_pkg.sh <version> <vst3> <au> <app> [out_dir]
# Env:
#   APPLE_INSTALLER_IDENTITY  "Developer ID Installer: … (TEAMID)"  (optional)
# =============================================================================
set -euo pipefail

VERSION="${1:?usage: build_pkg.sh <version> <vst3> <au> <app> [out_dir]}"
VST3_PATH="${2:?missing VST3 bundle path}"
AU_PATH="${3:?missing AU (.component) bundle path}"
APP_PATH="${4:?missing Standalone (.app) bundle path}"
OUT_DIR="${5:-dist}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# Installer receipt identifiers. macOS keys upgrade tracking off these, so they
# must stay stable once a .pkg ships publicly — set them to the current product
# name now, before the first macOS release. Must match distribution.xml's
# pkg-ref ids exactly or productbuild fails to resolve the components.
PKG_ID_BASE="com.monolitbeatz.SledgeDistortion"

for p in "$VST3_PATH" "$AU_PATH" "$APP_PATH"; do
    if [[ ! -e "$p" ]]; then
        echo "error: artefact not found: $p" >&2
        exit 1
    fi
    # Refuse to package a bundle whose signature does not cover it (ad-hoc or
    # Developer ID). v2.5.0 shipped bundles changed after linking (licence copy,
    # moduleinfo fix) and never resealed, which Apple Silicon hosts may refuse.
    if ! codesign --verify --deep --strict "$p" 2>/dev/null; then
        echo "error: $p is not validly signed; seal it first (codesign --force --deep --sign - for ad-hoc)" >&2
        codesign --verify --deep --strict --verbose=2 "$p" >&2 || true
        exit 1
    fi
done

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT_DIR" "$WORK/pkgs"

# --- Stage each format under its own payload root -------------------------
stage_component() {
    # $1 bundle  $2 staging-subdir  $3 identifier-suffix  $4 install-location
    local bundle="$1" subdir="$2" idsuffix="$3" location="$4"
    local root="$WORK/root-$subdir"
    mkdir -p "$root"
    cp -R "$bundle" "$root/"
    # Make the bundle NON-relocatable. pkgbuild's default lets Installer.app
    # "relocate" an upgrade onto any other copy of the same bundle id it finds
    # (a build folder, an old Downloads copy), updating that one and leaving
    # the plugin missing from the system folder. With this plist the bundle is
    # always written to --install-location, replacing the old version in place.
    local plist="$WORK/component-$subdir.plist"
    cat > "$plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
    <dict>
        <key>RootRelativeBundlePath</key>
        <string>$(basename "$bundle")</string>
        <key>BundleIsRelocatable</key>
        <false/>
        <key>BundleIsVersionChecked</key>
        <false/>
        <key>BundleHasStrictIdentifier</key>
        <true/>
        <key>BundleOverwriteAction</key>
        <string>upgrade</string>
    </dict>
</array>
</plist>
PLIST
    # Every component carries the shared postinstall (quarantine clear, AU
    # registrar restart). pkgbuild wants a folder holding a file of that name.
    local scripts="$WORK/scripts-$subdir"
    mkdir -p "$scripts"
    cp "$SCRIPT_DIR/postinstall" "$scripts/postinstall"
    chmod 755 "$scripts/postinstall"
    pkgbuild \
        --root "$root" \
        --component-plist "$plist" \
        --scripts "$scripts" \
        --identifier "$PKG_ID_BASE.$idsuffix" \
        --version "$VERSION" \
        --install-location "$location" \
        "$WORK/pkgs/$subdir.pkg"
}

stage_component "$VST3_PATH" vst3 vst3 "/Library/Audio/Plug-Ins/VST3"
stage_component "$AU_PATH"   au   au   "/Library/Audio/Plug-Ins/Components"
stage_component "$APP_PATH"  app  app  "/Applications"

# --- Combine into a distribution product ----------------------------------
# Stage a resources dir so distribution.xml's <license file="LICENSE"/> and
# <readme file="THIRD-PARTY-NOTICES.txt"/> resolve (both live at the repo root,
# not next to this script). The readme pane is how the .pkg reproduces the
# Orbitron OFL and Steinberg VST3 notices, which the license pane does not cover.
RES="$WORK/resources"
mkdir -p "$RES"
# Hard-fail rather than skipping: distribution.xml declares both panes, and
# productbuild does not error on a declared-but-missing resource, so a silent
# skip would ship a .pkg with an empty Read Me and a green CI run.
for src in LICENSE THIRD-PARTY-NOTICES.md; do
    [[ -f "$SCRIPT_DIR/../../$src" ]] || {
        echo "error: $src not found at repo root - cannot build a compliant .pkg" >&2
        exit 1
    }
done
cp "$SCRIPT_DIR/../../LICENSE" "$RES/LICENSE"
cp "$SCRIPT_DIR/../../THIRD-PARTY-NOTICES.md" "$RES/THIRD-PARTY-NOTICES.txt"
cp "$SCRIPT_DIR/conclusion.html" "$RES/conclusion.html"

OUT_PKG="$OUT_DIR/SledgeDistortion-$VERSION-macOS.pkg"
PRODUCT_ARGS=(
    --distribution "$SCRIPT_DIR/distribution.xml"
    --package-path "$WORK/pkgs"
    --resources "$RES"
    --version "$VERSION"
)

if [[ -n "${APPLE_INSTALLER_IDENTITY:-}" ]]; then
    echo "Signing installer with: $APPLE_INSTALLER_IDENTITY"
    productbuild "${PRODUCT_ARGS[@]}" --sign "$APPLE_INSTALLER_IDENTITY" "$OUT_PKG"
else
    echo "APPLE_INSTALLER_IDENTITY unset — building UNSIGNED installer."
    productbuild "${PRODUCT_ARGS[@]}" "$OUT_PKG"
fi

echo "Built: $OUT_PKG"
