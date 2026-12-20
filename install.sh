#!/bin/sh
set -eu

REPO="circles-00/native_spotify"
APP_ID="native-spotify"
APP_NAME="Native Spotify"

if [ "$(id -u)" -eq 0 ]; then
    INSTALL_DIR="/usr/local/share/$APP_ID"
    BIN_DIR="/usr/local/bin"
    DESKTOP_DIR="/usr/local/share/applications"
    ICON_DIR="/usr/local/share/icons/hicolor/256x256/apps"
else
    INSTALL_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/$APP_ID"
    BIN_DIR="$HOME/.local/bin"
    DESKTOP_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
    ICON_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/256x256/apps"
fi

say() {
    printf '==> %s\n' "$*"
}

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

CHANNEL="stable"

case "${1:-}" in
    --beta|beta) CHANNEL="beta" ;;
esac

if [ "${1:-}" = "--uninstall" ] || [ "${1:-}" = "uninstall" ]; then
    say "Removing $APP_NAME..."
    rm -rf "$INSTALL_DIR"
    rm -f "$BIN_DIR/native-spotify" "$BIN_DIR/native_spotify"
    rm -f "$DESKTOP_DIR/$APP_ID.desktop" "$ICON_DIR/$APP_ID.png"
    say "Uninstalled $APP_NAME."
    exit 0
fi

OS="$(uname -s)"
ARCH="$(uname -m)"

if [ "$OS" != "Linux" ]; then
    die "This installer is for Linux. Download Windows or Android builds from https://github.com/$REPO/releases/latest"
fi

case "$ARCH" in
    x86_64|amd64) ;;
    *) die "Prebuilt Linux binaries currently target x86_64 (detected: $ARCH). See docs/BUILDING.md to build from source." ;;
esac

for cmd in curl unzip; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        die "Required tool '$cmd' is not installed. Please install it and re-run."
    fi
done

if [ "$CHANNEL" = "beta" ]; then
    say "Checking newest beta for $REPO..."

    # NOTE: The releases list is newest first; take the first one that is not
    # an alpha (a beta, or a stable release newer than every beta).
    BETA_TAG="$(curl -fsSL "https://api.github.com/repos/$REPO/releases?per_page=30" |
        grep -oE '"tag_name":[[:space:]]*"[^"]+"' | cut -d'"' -f4 | grep -v -- '-alpha\.' | head -n 1)"

    if [ -z "$BETA_TAG" ]; then
        die "Could not find a beta release."
    fi

    RELEASE_JSON="$(curl -fsSL "https://api.github.com/repos/$REPO/releases/tags/$BETA_TAG")"
else
    say "Checking latest release for $REPO..."
    RELEASE_JSON="$(curl -fsSL "https://api.github.com/repos/$REPO/releases/latest")"
fi

ASSET_URL="$(printf '%s\n' "$RELEASE_JSON" | grep -oE '"browser_download_url":[[:space:]]*"[^"]*linux-x64\.zip"' | head -n 1 | cut -d'"' -f4)"
TAG="$(printf '%s\n' "$RELEASE_JSON" | grep -oE '"tag_name":[[:space:]]*"[^"]+"' | head -n 1 | cut -d'"' -f4)"

if [ -z "$ASSET_URL" ]; then
    die "Could not find a linux-x64.zip asset in the latest GitHub release."
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

say "Downloading $APP_NAME ${TAG:-latest}..."
curl -fL --progress-bar "$ASSET_URL" -o "$TMP_DIR/release.zip"

say "Extracting to $INSTALL_DIR..."
mkdir -p "$TMP_DIR/extract"
unzip -qo "$TMP_DIR/release.zip" -d "$TMP_DIR/extract"

BIN_SRC="$(find "$TMP_DIR/extract" -type f -name 'native_spotify' | head -n 1)"
if [ -z "$BIN_SRC" ]; then
    die "Release archive did not contain the native_spotify binary."
fi

SRC_ROOT="$(dirname "$BIN_SRC")"
rm -rf "$INSTALL_DIR"
mkdir -p "$INSTALL_DIR" "$BIN_DIR" "$DESKTOP_DIR" "$ICON_DIR"
cp -a "$SRC_ROOT/." "$INSTALL_DIR/"
chmod 755 "$INSTALL_DIR/native_spotify"

ln -sf "$INSTALL_DIR/native_spotify" "$BIN_DIR/native-spotify"
ln -sf "$INSTALL_DIR/native_spotify" "$BIN_DIR/native_spotify"

if curl -fsSL "https://raw.githubusercontent.com/$REPO/main/assets/native_spotify.png" -o "$ICON_DIR/$APP_ID.png" 2>/dev/null; then
    ICON_ENTRY="$APP_ID"
else
    ICON_ENTRY="audio-x-generic"
fi

cat > "$DESKTOP_DIR/$APP_ID.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=$APP_NAME
Comment=Lightweight native Spotify client
Exec=$BIN_DIR/native-spotify
Icon=$ICON_ENTRY
Categories=AudioVideo;Audio;Music;Player;
Terminal=false
StartupWMClass=native_spotify
EOF

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$DESKTOP_DIR" >/dev/null 2>&1 || true
fi

if command -v ldd >/dev/null 2>&1; then
    MISSING="$(ldd "$INSTALL_DIR/native_spotify" 2>/dev/null | grep 'not found' || true)"
    if [ -n "$MISSING" ]; then
        printf '\nWarning: some runtime libraries are missing:\n%s\n\n' "$MISSING"
        printf 'Install them for your distro:\n'
        printf '  Debian/Ubuntu: sudo apt install libwayland-client0 libwayland-cursor0 libxkbcommon0 libx11-6 libxext6 libcairo2 libpango-1.0-0 libpangocairo-1.0-0 libfontconfig1 libjpeg-turbo8 libpng16-16 libwebp7 libcurl4 libssl3 libglib2.0-0\n'
        printf '  Arch Linux:    sudo pacman -S wayland libxkbcommon libx11 libxext cairo pango fontconfig libjpeg-turbo libpng libwebp curl openssl glib2\n'
        printf '  Fedora:        sudo dnf install wayland-client wayland-cursor libxkbcommon libX11 libXext cairo pango fontconfig libjpeg-turbo libpng libwebp libcurl openssl-libs glib2\n\n'
    fi
fi

say "Installed $APP_NAME ${TAG:-} to $INSTALL_DIR"
say "Run 'native-spotify' or launch '$APP_NAME' from your application menu."
say "To uninstall later, run: curl -fsSL https://raw.githubusercontent.com/$REPO/main/install.sh | sh -s -- --uninstall"

case ":$PATH:" in
    *":$BIN_DIR:"*) ;;
    *) printf '\nNote: add %s to your PATH to run `native-spotify` from any shell.\n' "$BIN_DIR" ;;
esac
