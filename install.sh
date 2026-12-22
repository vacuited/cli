#!/usr/bin/env bash
# install.sh — Build and install the vacuited C++ CLI (`caelestia`)

set -Eeuo pipefail

if [ -t 1 ]; then
    C_G=$'\033[1;32m'; C_Y=$'\033[1;33m'; C_R=$'\033[1;31m'; C_B=$'\033[1;34m'; C_0=$'\033[0m'
else
    C_G=''; C_Y=''; C_R=''; C_B=''; C_0=''
fi
log()  { printf '%s[+]%s %s\n' "$C_G" "$C_0" "$*"; }
info() { printf '%s[*]%s %s\n' "$C_B" "$C_0" "$*"; }
warn() { printf '%s[!]%s %s\n' "$C_Y" "$C_0" "$*" >&2; }
err()  { printf '%s[-]%s %s\n' "$C_R" "$C_0" "$*" >&2; }
die()  { err "$*"; exit 1; }

CLEANUP_PATHS=()
cleanup() {
    local p
    for p in "${CLEANUP_PATHS[@]+"${CLEANUP_PATHS[@]}"}"; do
        [ -n "$p" ] && rm -rf "$p" 2>/dev/null || true
    done
}
trap cleanup EXIT

SCRIPT_PATH="${BASH_SOURCE[0]:-}"
[ -n "$SCRIPT_PATH" ] && [ -e "$SCRIPT_PATH" ] || die "Do not pipe this script into bash. Clone the repo and run ./install.sh."
SCRIPT_PATH="$(readlink -f "$SCRIPT_PATH" 2>/dev/null || printf '%s' "$SCRIPT_PATH")"
SCRIPT_DIR="$(cd -P "$(dirname "$SCRIPT_PATH")" && pwd -P)"

CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
CACHE_HOME="${XDG_CACHE_HOME:-$HOME/.cache}"
STATE_HOME="${XDG_STATE_HOME:-$HOME/.local/state}"
PREFIX="${HOME}/.local"
BUILD_DIR="${CACHE_HOME}/vacuited/cli-build"

PAC_REQUIRED=(
    cmake ninja gcc pkgconf git
    qt6-base qt6-wayland qt6-imageformats
    xdg-utils wl-clipboard cliphist fuzzel wlr-randr power-profiles-daemon
    curl dconf
)
AUR_REQUIRED=(ftxui)
PAC_OPTIONAL=(gpu-screen-recorder dart-sass adw-gtk-theme)
AUR_OPTIONAL=(papirus-folders)

ASSUME_YES=0
SKIP_DEPS=0
WITH_OPTIONAL=0
NO_PATH=0
UNINSTALL=0
DRY_RUN=0
SUDO=""

usage() {
    cat <<EOF
Usage: ./install.sh [options]

  -y, --yes            Non-interactive (answer yes, pass --noconfirm to package managers)
      --skip-deps      Do not check or install dependencies
      --with-optional  Install optional runtime packages automatically (Arch)
      --prefix <dir>   Install prefix (default: ~/.local)
      --no-path        Do not modify shell RC files or fish_user_paths
      --uninstall      Remove installed caelestia binary and fish completions
      --dry-run        Print what would run without changing anything
  -h, --help           Show this help

Installs C++ vacuited-cli to <prefix>/bin/caelestia (default: ~/.local/bin/caelestia).
Requires caelestia-dots/lib installed (e.g. /usr/lib/cmake/caelestia/caelestiaConfig.cmake).
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        -y|--yes) ASSUME_YES=1 ;;
        --skip-deps) SKIP_DEPS=1 ;;
        --with-optional) WITH_OPTIONAL=1 ;;
        --no-path) NO_PATH=1 ;;
        --uninstall) UNINSTALL=1 ;;
        --dry-run) DRY_RUN=1 ;;
        --prefix)
            [ $# -ge 2 ] || die "--prefix requires a directory argument."
            PREFIX="$2"
            shift
            ;;
        --prefix=*) PREFIX="${1#--prefix=}" ;;
        -h|--help) usage; exit 0 ;;
        *) err "Unknown option: $1"; usage; exit 1 ;;
    esac
    shift
done

[ -n "$PREFIX" ] || die "--prefix cannot be empty."
PREFIX="$(readlink -m "$PREFIX" 2>/dev/null || printf '%s' "${PREFIX%/}")"
[ -n "$PREFIX" ] || PREFIX="/"
[ "${EUID:-$(id -u)}" -ne 0 ] || die "Do not run as root. The script uses sudo/doas only where needed."

if command -v sudo >/dev/null 2>&1; then
    SUDO=sudo
elif command -v doas >/dev/null 2>&1; then
    SUDO=doas
fi

run() {
    if [ "$DRY_RUN" -eq 1 ]; then
        printf '%s[dry-run]%s %s\n' "$C_Y" "$C_0" "$*"
    else
        "$@"
    fi
}

run_priv() {
    if [ "$DRY_RUN" -eq 1 ]; then
        printf '%s[dry-run]%s %s %s\n' "$C_Y" "$C_0" "${SUDO:-sudo}" "$*"
    else
        [ -n "$SUDO" ] || die "Neither sudo nor doas is installed; cannot execute privileged command: $*"
        "$SUDO" "$@"
    fi
}

confirm() {
    local prompt="$1" def="${2:-n}" reply hint
    [ "$ASSUME_YES" -eq 1 ] && return 0
    [ "$def" = y ] && hint="[Y/n]" || hint="[y/N]"
    if ! (: </dev/tty) 2>/dev/null; then
        [ "$def" = y ]
        return
    fi
    read -r -p "$prompt $hint " reply </dev/tty || reply=""
    reply="${reply:-$def}"
    [[ "$reply" =~ ^[Yy] ]]
}

IS_ARCH=0
command -v pacman >/dev/null 2>&1 && IS_ARCH=1
AUR_HELPER=""
YES_FLAG=()
[ "$ASSUME_YES" -eq 1 ] && YES_FLAG=(--noconfirm)

if [ "$UNINSTALL" -eq 1 ]; then
    echo "=== Uninstalling vacuited-cli ==="
    confirm "Remove caelestia CLI from $PREFIX and fish completions?" y || exit 0
    if [ -e "$PREFIX/bin/caelestia" ] || [ -L "$PREFIX/bin/caelestia" ]; then
        run rm -f "$PREFIX/bin/caelestia"
    fi
    if [ -e "$CONFIG_HOME/fish/completions/caelestia.fish" ]; then
        run rm -f "$CONFIG_HOME/fish/completions/caelestia.fish"
    fi
    if [ -e "$PREFIX/share/fish/vendor_completions.d/caelestia.fish" ]; then
        run rm -f "$PREFIX/share/fish/vendor_completions.d/caelestia.fish"
    fi
    if [ -f /usr/local/bin/caelestia ] && grep -qF '# vacuited-cli-shim' /usr/local/bin/caelestia 2>/dev/null && [ -n "$SUDO" ]; then
        run_priv rm -f /usr/local/bin/caelestia
    fi
    log "vacuited-cli uninstalled."
    exit 0
fi

echo "=== Installing vacuited-cli (C++ / v2) ==="
[ -f "$SCRIPT_DIR/CMakeLists.txt" ] && [ -f "$SCRIPT_DIR/src/main.cpp" ] || die "Run this script from inside the cli repository."

pac_missing() { pacman -T "$@" 2>/dev/null || true; }
read_list() {
    local -n _out="$1"
    local line
    _out=()
    while IFS= read -r line; do
        [ -n "$line" ] && _out+=("$line")
    done
}
detect_aur_helper() {
    local h
    for h in paru yay; do
        if command -v "$h" >/dev/null 2>&1; then AUR_HELPER="$h"; return 0; fi
    done
    return 1
}

if [ "$SKIP_DEPS" -eq 1 ]; then
    warn "Skipping dependency installation (--skip-deps)."
elif [ "$IS_ARCH" -eq 1 ]; then
    pac_need=()
    aur_need=()
    read_list pac_need < <(pac_missing "${PAC_REQUIRED[@]}")
    read_list aur_need < <(pac_missing "${AUR_REQUIRED[@]}")
    if [ -n "$(pac_missing 'ftxui>=7')" ] && pacman -Q ftxui >/dev/null 2>&1; then
        ftxui_ver="$(pacman -Q ftxui 2>/dev/null | awk '{print $2}' || true)"
        warn "Installed ftxui (${ftxui_ver:-unknown}) is older than required version 7; it will be upgraded."
        aur_need+=(ftxui)
    fi
    if [ ! -f /usr/lib/cmake/caelestia/caelestiaConfig.cmake ] && [ ! -f /usr/local/lib/cmake/caelestia/caelestiaConfig.cmake ]; then
        if [ -n "$(pac_missing caelestia-lib)" ]; then
            aur_need+=(caelestia-lib)
        fi
    fi
    if [ ${#pac_need[@]} -eq 0 ] && [ ${#aur_need[@]} -eq 0 ]; then
        log "All required dependencies are installed."
    else
        [ ${#pac_need[@]} -gt 0 ] && info "Missing (official repos): ${pac_need[*]}"
        [ ${#aur_need[@]} -gt 0 ] && info "Missing (AUR): ${aur_need[*]}"
        confirm "Install the missing packages?" y || die "Cannot continue without required dependencies."
        [ ${#pac_need[@]} -gt 0 ] && run_priv pacman -S --needed "${YES_FLAG[@]}" "${pac_need[@]}"
        if [ ${#aur_need[@]} -gt 0 ]; then
            detect_aur_helper || die "Install an AUR helper (paru/yay) and install: ${aur_need[*]}"
            run "$AUR_HELPER" -S --needed "${YES_FLAG[@]}" "${aur_need[@]}"
        fi
    fi

    opt_pac=()
    opt_aur=()
    read_list opt_pac < <(pac_missing "${PAC_OPTIONAL[@]}")
    read_list opt_aur < <(pac_missing "${AUR_OPTIONAL[@]}")
    if [ $(( ${#opt_pac[@]} + ${#opt_aur[@]} )) -gt 0 ]; then
        info "Optional extras not installed: ${opt_pac[*]-} ${opt_aur[*]-}"
        if [ "$WITH_OPTIONAL" -eq 1 ] || { [ "$ASSUME_YES" -eq 0 ] && confirm "Install optional extras too?" n; }; then
            [ ${#opt_pac[@]} -gt 0 ] && run_priv pacman -S --needed "${YES_FLAG[@]}" "${opt_pac[@]}"
            if [ ${#opt_aur[@]} -gt 0 ]; then
                detect_aur_helper || die "Install an AUR helper (paru/yay) and install: ${opt_aur[*]}"
                run "$AUR_HELPER" -S --needed "${YES_FLAG[@]}" "${opt_aur[@]}"
            fi
        fi
    fi
else
    warn "Not an Arch-based system: verify dependencies manually."
fi

if [ ! -f /usr/lib/cmake/caelestia/caelestiaConfig.cmake ] && [ ! -f /usr/local/lib/cmake/caelestia/caelestiaConfig.cmake ]; then
    if [ "$DRY_RUN" -eq 1 ]; then
        warn "(dry-run) caelestia-lib not found yet (would need to be installed before building)."
    else
        die "caelestia-lib not found. Build and install https://github.com/caelestia-dots/lib first."
    fi
fi

CLI_VERSION="1.1.4"
CLI_GIT_REV="unknown"
detect_git_meta() {
    local git_top="" v=""
    git_top="$(git -C "$SCRIPT_DIR" rev-parse --show-toplevel 2>/dev/null || true)"
    if [ -n "$git_top" ]; then
        git_top="$(readlink -f "$git_top" 2>/dev/null || printf '%s' "$git_top")"
    fi
    if [ "$git_top" = "$SCRIPT_DIR" ]; then
        v="$(git -C "$SCRIPT_DIR" describe --tags --abbrev=0 2>/dev/null || true)"
        v="${v#v}"
        if [[ "$v" =~ ^[0-9]+(\.[0-9]+){1,3}$ ]]; then
            CLI_VERSION="$v"
        fi
        CLI_GIT_REV="$(git -C "$SCRIPT_DIR" rev-parse HEAD 2>/dev/null || echo unknown)"
    fi
}
detect_git_meta

log "Configuring and building vacuited-cli (version $CLI_VERSION, revision ${CLI_GIT_REV:0:9})..."
if [ -f "$BUILD_DIR/CMakeCache.txt" ]; then
    if ! grep -qxF "CMAKE_HOME_DIRECTORY:INTERNAL=$SCRIPT_DIR" "$BUILD_DIR/CMakeCache.txt" \
        || ! grep -qxF "CMAKE_GENERATOR:INTERNAL=Ninja" "$BUILD_DIR/CMakeCache.txt" \
        || ! grep -qxF "CMAKE_INSTALL_PREFIX:PATH=$PREFIX" "$BUILD_DIR/CMakeCache.txt"; then
        info "Resetting stale CMake build cache ($BUILD_DIR)..."
        run rm -rf "$BUILD_DIR"
    fi
fi
run mkdir -p "$BUILD_DIR"
run cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DBUILD_TESTING=OFF \
    -DVERSION="$CLI_VERSION" \
    -DGIT_REVISION="$CLI_GIT_REV" \
    -DDISTRIBUTOR=vacuited
run cmake --build "$BUILD_DIR" -j "$(nproc 2>/dev/null || echo 4)"

log "Installing to $PREFIX..."
run cmake --install "$BUILD_DIR"

if command -v fish >/dev/null 2>&1 || [ -d "$CONFIG_HOME/fish" ]; then
    log "Installing fish completions..."
    run install -Dm644 "$SCRIPT_DIR/completions/caelestia.fish" "$CONFIG_HOME/fish/completions/caelestia.fish"
    if [ "$DRY_RUN" -eq 0 ] && command -v fish >/dev/null 2>&1; then
        fish -n "$CONFIG_HOME/fish/completions/caelestia.fish" || warn "Fish completion syntax check failed."
    fi
fi

# Deploy custom vacuited schemes & templates for vanilla caelestia-lib
if [ -d "$SCRIPT_DIR/data/vacuited" ]; then
    log "Installing vacuited custom schemes and templates to $CONFIG_HOME/caelestia/..."
    if [ -f "$SCRIPT_DIR/data/vacuited/schemes/astra/default/dark.txt" ]; then
        run install -Dm644 "$SCRIPT_DIR/data/vacuited/schemes/astra/default/dark.txt" \
            "$CONFIG_HOME/caelestia/schemes/astra/default/dark.txt"
    fi
    for tpl in hyprtoolkit.conf limusic.css spotifast.json gtk-3.0.css gtk-4.0.css; do
        if [ -f "$SCRIPT_DIR/data/vacuited/templates/$tpl" ]; then
            run install -Dm644 "$SCRIPT_DIR/data/vacuited/templates/$tpl" \
                "$CONFIG_HOME/caelestia/themes/$tpl"
        fi
    done

    if [ "$DRY_RUN" -eq 1 ]; then
        info "[dry-run] would merge custom entries into $CONFIG_HOME/caelestia/themes/templates.json"
    elif command -v python3 >/dev/null 2>&1; then
        python3 - "$CONFIG_HOME/caelestia/themes/templates.json" <<'EOF'
import json, sys
from pathlib import Path

path = Path(sys.argv[1])
path.parent.mkdir(parents=True, exist_ok=True)
try:
    entries = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(entries, list):
        entries = []
except Exception:
    entries = []

desired = [
    {"from": "hyprtoolkit.conf", "to": ".config/hypr/hyprtoolkit.conf"},
    {"from": "limusic.css", "to": ".config/limusic/matugen.css"},
    {"from": "spotifast.json", "to": ".config/spotifast/themes/Caelestia.json"},
    {"from": "gtk-3.0.css", "to": ".config/gtk-3.0/gtk.css"},
    {"from": "gtk-4.0.css", "to": ".config/gtk-4.0/gtk.css"},
]
seen = {(e.get("from"), e.get("to")) for e in entries if isinstance(e, dict)}
for item in desired:
    key = (item["from"], item["to"])
    if key not in seen:
        entries.append(item)
        seen.add(key)

path.write_text(json.dumps(entries, indent=2) + "\n", encoding="utf-8")
EOF
    fi
fi

# Systemd user environment PATH for login sessions
if [ "$NO_PATH" -eq 0 ] && [ "$PREFIX" = "$HOME/.local" ]; then
    _env_dir="$CONFIG_HOME/environment.d"
    _env_file="$_env_dir/10-vacuited-path.conf"
    if [ ! -f "$_env_file" ]; then
        if [ "$DRY_RUN" -eq 1 ]; then
            info "[dry-run] would write $_env_file (PATH=$HOME/.local/bin:\$PATH)"
        else
            mkdir -p "$_env_dir"
            printf '# Managed by vacuited-cli install.sh\nPATH=%s:$PATH\n' "$HOME/.local/bin" > "$_env_file"
            info "Configured systemd user environment PATH in $_env_file"
        fi
    fi
fi

# Login shim (C++ binary — no Python version check required)
if [ "$NO_PATH" -eq 0 ] && [ "${VACUITED_FROM_SHELL_INSTALLER:-0}" != "1" ] && [ "$PREFIX" = "$HOME/.local" ] && [ -n "$SUDO" ]; then
    shim_path="/usr/local/bin/caelestia"
    shim_marker="# vacuited-cli-shim"
    if [ ! -e "$shim_path" ] && [ ! -L "$shim_path" ] || { [ -f "$shim_path" ] && grep -qF "$shim_marker" "$shim_path" 2>/dev/null; }; then
        tmp_shim="$(mktemp)"
        CLEANUP_PATHS+=("$tmp_shim")
        cat <<'EOF' > "$tmp_shim"
#!/bin/sh
# vacuited-cli-shim — dispatches to the invoking user's vacuited-cli install
case ":${PATH:-}:" in
    *:"${HOME}/.local/bin":*) ;;
    *) export PATH="${HOME}/.local/bin${PATH:+:${PATH}}" ;;
esac
if [ -x "${HOME}/.local/bin/caelestia" ]; then
    exec "${HOME}/.local/bin/caelestia" "$@"
fi
if [ -x /usr/bin/caelestia ]; then
    exec /usr/bin/caelestia "$@"
fi
printf '%s\n' "caelestia: not installed for ${USER:-user} (${HOME}/.local/bin/caelestia missing)" >&2
exit 127
EOF
        if ! ([ -f "$shim_path" ] && cmp -s "$tmp_shim" "$shim_path" 2>/dev/null); then
            if [ "$DRY_RUN" -eq 1 ]; then
                run_priv install -Dm755 "<tmp>/caelestia" "$shim_path"
            elif (: </dev/tty) 2>/dev/null || "$SUDO" -n true 2>/dev/null; then
                if confirm "Install /usr/local/bin/caelestia so Hyprland always finds it?" y; then
                    run_priv install -Dm755 "$tmp_shim" "$shim_path"
                    log "Installed system-wide login shim at $shim_path"
                fi
            fi
        fi
    fi
fi

if [ "$DRY_RUN" -eq 0 ]; then
    [ -x "$PREFIX/bin/caelestia" ] || die "Install check failed: $PREFIX/bin/caelestia missing."
    "$PREFIX/bin/caelestia" -v >/dev/null || die "Install check failed: 'caelestia -v' returned an error."
    "$PREFIX/bin/caelestia" hardware status --json >/dev/null || die "Install check failed: 'caelestia hardware status --json' returned an error."

    cli_git_rev=""
    if [ "$CLI_GIT_REV" != "unknown" ]; then
        cli_git_rev="$CLI_GIT_REV"
    fi
    cli_ver="$(XDG_DATA_DIRS="$PREFIX/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}" "$PREFIX/bin/caelestia" -v 2>/dev/null | sed -nE 's/.*caelestia-cli[^ ]* ([0-9]+(\.[0-9]+)*).*/\1/p' | head -n1 || true)"
    [ -n "$cli_ver" ] || cli_ver="$CLI_VERSION"
    if [ -n "$cli_git_rev" ] && command -v python3 >/dev/null 2>&1; then
        python3 - "$STATE_HOME/vacuited" "$cli_git_rev" "${cli_ver:-unknown}" <<'EOF' >/dev/null 2>&1 || true
import fcntl, json, os, sys, tempfile
from datetime import datetime, timezone
from pathlib import Path

state_dir = Path(sys.argv[1])
commit, version, stamp = sys.argv[2], sys.argv[3], datetime.now(timezone.utc).astimezone().isoformat(timespec="seconds")
meta_path = state_dir / "install-meta.json"
lock_path = state_dir / ".meta.lock"
state_dir.mkdir(parents=True, exist_ok=True)
with lock_path.open("w", encoding="utf-8") as lock_fh:
    fcntl.flock(lock_fh, fcntl.LOCK_EX)
    try:
        try:
            data = json.loads(meta_path.read_text(encoding="utf-8"))
        except Exception:
            data = {}
        if not isinstance(data, dict):
            data = {}
        data.setdefault("schema", 1)
        data.setdefault("shell", {"commit": "", "pluginCommit": "", "version": "", "installedAt": ""})
        cli = data.get("cli") if isinstance(data.get("cli"), dict) else {}
        cli["commit"] = commit
        if version and version != "unknown":
            cli["version"] = version
        cli["installedAt"] = stamp
        data["cli"] = cli
        data.setdefault("lastCheckedAt", "")
        data.setdefault("justUpdated", None)
        fd, tmp = tempfile.mkstemp(prefix=".install-meta.json.", dir=str(state_dir))
        with os.fdopen(fd, "w", encoding="utf-8") as out:
            json.dump(data, out, indent=2)
            out.write("\n")
        os.replace(tmp, meta_path)
    finally:
        fcntl.flock(lock_fh, fcntl.LOCK_UN)
EOF
    fi

    log "Installed vacuited-cli ($PREFIX/bin/caelestia)."

    active_bin="$(command -v caelestia 2>/dev/null || true)"
    if [ -n "$active_bin" ]; then
        active_real="$(readlink -f "$active_bin" 2>/dev/null || printf '%s' "$active_bin")"
        prefix_real="$(readlink -f "$PREFIX/bin/caelestia" 2>/dev/null || printf '%s' "$PREFIX/bin/caelestia")"
        if [ "$active_real" != "$prefix_real" ]; then
            if ! { [ "$PREFIX" = "$HOME/.local" ] && [ -f "$active_bin" ] && grep -qF '# vacuited-cli-shim' "$active_bin" 2>/dev/null; }; then
                warn "'caelestia' in PATH currently resolves to $active_bin (shadowing $PREFIX/bin/caelestia)."
                warn "Ensure $PREFIX/bin precedes $(dirname "$active_bin") in PATH (or remove the conflicting package)."
            fi
        fi
    fi
fi

if compgen -G "/sys/devices/platform/hp-wmi/hwmon/hwmon*/pwm1_enable" >/dev/null \
    && compgen -G "/sys/devices/platform/hp-wmi/hwmon/hwmon*/fan1_input" >/dev/null \
    && compgen -G "/sys/devices/platform/hp-wmi/hwmon/hwmon*/fan2_input" >/dev/null \
    && grep -qiE 'victus|omen' /sys/class/dmi/id/product_name 2>/dev/null \
    && grep -qw 'cool' /sys/firmware/acpi/platform_profile_choices 2>/dev/null \
    && [ ! -x /usr/local/bin/caelestia-hardware-helper ]; then
    info "HP Victus/OMEN fan controller detected, but /usr/local/bin/caelestia-hardware-helper is missing."
    info "Run vacuited-shell's install.sh --hardware to install the helper and polkit rule."
fi
