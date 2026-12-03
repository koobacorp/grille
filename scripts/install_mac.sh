#!/bin/bash
# Run on the Mac from the unzipped GRILLE folder:  sudo bash install_mac.sh
# Installs "GRILLE.vst3" into /Library/Audio/Plug-Ins/VST3 and clears the macOS "downloaded file" block.
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
USER_HOME="$HOME"
if [ -n "$SUDO_USER" ]; then USER_HOME=$(eval echo "~$SUDO_USER"); fi
DEST="/Library/Audio/Plug-Ins/VST3"
BUNDLE="GRILLE.vst3"
[ -d "$DIR/$BUNDLE" ] || { echo "$BUNDLE not found next to this script"; exit 1; }
mkdir -p "$DEST"
rm -rf "$DEST/$BUNDLE"
cp -R "$DIR/$BUNDLE" "$DEST/"
xattr -dr com.apple.quarantine "$DEST/$BUNDLE" 2>/dev/null || true
codesign --force --deep --sign - "$DEST/$BUNDLE"
if [ -n "$SUDO_USER" ]; then chown -R "$SUDO_USER" "$DEST/$BUNDLE" || true; fi
echo "Installed $DEST/$BUNDLE"
echo "Done. In FL Studio: Options > Manage plugins > Find plugins"
