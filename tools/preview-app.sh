#!/usr/bin/env bash
# Opens a development build on a disposable merge conflict on the current sway
# session and captures its window in the Breeze light and dark colour schemes.
#
#   tools/preview-app.sh [APP]
#
# APP defaults to build/desktop/src/app/branch-truce in this checkout. Each
# capture starts APP on a fresh repository stopped on a merge of side into main
# with three conflicting files: tracked.txt (text), notes.md (Markdown) and
# image.bin (binary). The app gets a private HOME and XDG directories, no D-Bus
# session and a kdeglobals for the scheme, and KDE_COLOR_SCHEME_PATH names the
# scheme file. Its window goes fullscreen, so other windows on the workspace do
# not change its size. The capture waits for the session's recovery journal,
# which the app writes once the files have loaded, then PREVIEW_SETTLE seconds
# more. The script prints one PNG path per scheme on stdout. Without
# PREVIEW_FILE the app selects its first file, image.bin.
#
# Captures repeat from run to run: two runs on one build, size and scheme gave
# byte-identical decoded pixels. Each run makes a new /tmp/bt-fixture.*
# directory, but the window heading shows only the repository name, and the
# fixture's commits carry fixed dates, so the footer's commit ids are the same.
# A plain pixel comparison of two runs, such as before and after a UI change,
# needs no masking.
#
# Environment:
#   PREVIEW_FILE    fixture file to select at launch: tracked.txt, notes.md or
#                   image.bin, passed hex-encoded through the app's
#                   --mergetool-path option
#   PREVIEW_OUTPUT  directory for the PNGs; default a new
#                   ${TMPDIR:-/tmp}/bt-preview-shots.* directory, which is kept
#   PREVIEW_SETTLE  seconds between the journal appearing and the capture;
#                   default 1
#   PREVIEW_TIMEOUT seconds each launch may take to show its window and load
#                   its files; default 180. An idle host needs under 15, but
#                   the app renders in software here and a busy host slows it
#                   several times over.
#   PREVIEW_SIZE    logical screen size as WIDTHxHEIGHT, such as 1280x800.
#                   The window opens on a temporary headless output of that
#                   size, and the PNG names end in the size. Without it the
#                   window fills the focused output and the names carry no
#                   size.
#   PREVIEW_MERGETOOL
#                   1 starts the app through a real `git mergetool
#                   --tool=truce -- FILE` instead, where FILE is PREVIEW_FILE
#                   (default tracked.txt), and checks Git's waiting notice.
#                   The launcher Git runs starts the window. After the
#                   journal the capture also waits for the launcher's intake.
#                   The PNG names carry -mergetool. See "Waiting notice check".
#   PREVIEW_ACCENT  R,G,B written as ForegroundActive into every colour set
#                   of the app's kdeglobals, as a user's accent colour does.
#                   The check still expects the stock scheme's colours, so
#                   PREVIEW_ACCENT=227,0,22 PREVIEW_MERGETOOL=1 must fail.
#
# Waiting notice check: Kirigami paints an Information notice with a 1 px
# border in the colour set's ForegroundActive and a fill of 20 % of that
# colour over its BackgroundNormal. For each scheme the script computes both
# colours from /usr/share/color-schemes/SCHEME.colors for the Window and the
# View colour sets. In the PPM copy of the capture it counts the bands of at
# least 200 fill pixels per row that have border rows directly above and
# below, within 3 per channel. The check passes only when there is exactly
# one such band. A notice drawn in another colour, such as a red accent, or
# two information notices fail it, and the PNG stays in PREVIEW_OUTPUT. The
# check needs a capture at scale 1, so pass PREVIEW_SIZE.
#
# With PREVIEW_SIZE the script finds the output that `swaymsg create_output`
# adds by comparing the output names before and after, because sway numbers
# new outputs with a counter. It never changes another output's mode. On every
# exit it unplugs that output and gives focus back to the output that had it.
#
# Needs WAYLAND_DISPLAY and XDG_RUNTIME_DIR from a sway session (SWAYSOCK, or
# the first $XDG_RUNTIME_DIR/sway-ipc.*.sock that answers), plus git, swaymsg,
# jq, grim and comm, and awk and head for PREVIEW_MERGETOOL. The fixture, home
# and logs live in an invocation-owned /tmp/bt-fixture.* directory, removed on
# exit. The checkout and $HOME are not written. Only the app and the git
# mergetool this script started are stopped. Serialise desktop captures with
# flock.
set -euo pipefail

schemes=(BreezeLight BreezeDark)
fixture_files=(tracked.txt notes.md image.bin)

usage() { echo "Usage: $0 [APP]"; }
die() { echo "preview-app: $*" >&2; exit 1; }

case "${1:-}" in -h|--help) usage; exit 0 ;; esac
(($# <= 1)) || { usage >&2; exit 2; }
[[ "${1:-}" != -* ]] || { usage >&2; exit 2; }
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
source "$root/tools/lib/fixture.sh"
app=${1:-$root/build/desktop/src/app/branch-truce}
[[ -x "$app" && -f "$app" ]] || die "no executable app at $app; build it or pass its path"
app=$(cd -- "$(dirname -- "$app")" && pwd -P)/$(basename -- "$app")
settle=${PREVIEW_SETTLE:-1}
[[ "$settle" =~ ^[0-9]+(\.[0-9]+)?$ ]] || die "PREVIEW_SETTLE must be a number of seconds"
timeout=${PREVIEW_TIMEOUT:-180}
[[ "$timeout" =~ ^[1-9][0-9]*$ ]] || die "PREVIEW_TIMEOUT must be a whole number of seconds"
size=${PREVIEW_SIZE:-}
[[ -z "$size" || "$size" =~ ^[1-9][0-9]{0,4}x[1-9][0-9]{0,4}$ ]] \
    || die "PREVIEW_SIZE must be WIDTHxHEIGHT, such as 1280x800"
mergetool=${PREVIEW_MERGETOOL:-}
[[ -z "$mergetool" || "$mergetool" == 1 ]] || die "PREVIEW_MERGETOOL must be 1 or unset"
accent=${PREVIEW_ACCENT:-}
if [[ -n "$accent" ]]; then
    [[ "$accent" =~ ^([0-9]{1,3}),([0-9]{1,3}),([0-9]{1,3})$ ]] \
        && ((BASH_REMATCH[1] <= 255 && BASH_REMATCH[2] <= 255 && BASH_REMATCH[3] <= 255)) \
        || die "PREVIEW_ACCENT must be R,G,B with each value from 0 to 255"
fi

required=(git swaymsg jq grim od comm)
[[ -z "$mergetool" ]] || required+=(awk head)
for tool in "${required[@]}"; do
    command -v "$tool" >/dev/null || die "needs $tool"
done
[[ -n "${WAYLAND_DISPLAY:-}" && -n "${XDG_RUNTIME_DIR:-}" ]] || die "needs WAYLAND_DISPLAY and XDG_RUNTIME_DIR"
socket=$WAYLAND_DISPLAY
[[ "$socket" == /* ]] || socket=$XDG_RUNTIME_DIR/$socket
socket=$(readlink -f -- "$socket")
[[ -S "$socket" ]] || die "no Wayland socket at $socket"
if [[ -z "${SWAYSOCK:-}" ]]; then
    # A sway that exited leaves its socket behind, so take one that answers.
    for found in "$XDG_RUNTIME_DIR"/sway-ipc.*.sock; do
        if [[ -S "$found" ]] && swaymsg -s "$found" -t get_version >/dev/null 2>&1; then
            export SWAYSOCK=$found
            break
        fi
    done
    [[ -n "${SWAYSOCK:-}" ]] || die "needs SWAYSOCK; no $XDG_RUNTIME_DIR/sway-ipc.*.sock answers"
fi
for scheme in "${schemes[@]}"; do
    [[ -f "/usr/share/color-schemes/$scheme.colors" ]] || die "no /usr/share/color-schemes/$scheme.colors"
done
select_args=()
if [[ -n "${PREVIEW_FILE:-}" ]]; then
    # The app falls back to its first file when the path is not in the session,
    # which would label a capture of the wrong file.
    [[ " ${fixture_files[*]} " == *" $PREVIEW_FILE "* ]] \
        || die "PREVIEW_FILE must be one of: ${fixture_files[*]}"
    select_args=(--mergetool-path "$(printf '%s' "$PREVIEW_FILE" | od -An -v -tx1 | tr -d ' \n')")
fi
# The path Git hands to the launcher; the window it starts opens on it.
waiting_file=${PREVIEW_FILE:-tracked.txt}

made_output=0
if [[ -n "${PREVIEW_OUTPUT:-}" ]]; then
    mkdir -p -- "$PREVIEW_OUTPUT"
    output=$(cd -- "$PREVIEW_OUTPUT" && pwd -P)
else
    output=$(mktemp -d "${TMPDIR:-/tmp}/bt-preview-shots.XXXXXXXX")
    made_output=1
fi
work=
home=
repo=
app_pid=
# The git mergetool of PREVIEW_MERGETOOL; app_pid is then the window its
# launcher starts, found by its arguments.
parent_pid=
scheme=
log=
# The temporary output for PREVIEW_SIZE, the output names before it was
# created, and the output that had focus then.
screen=
screens_before=
focus_before=

stop_app() {
    [[ -n "$app_pid" ]] || return 0
    local tries=0
    kill -TERM "$app_pid" 2>/dev/null || true
    while kill -0 "$app_pid" 2>/dev/null && ((tries++ < 50)); do sleep 0.1; done
    kill -KILL "$app_pid" 2>/dev/null || true
    wait "$app_pid" 2>/dev/null || true
    app_pid=
}

# stop_parent: once the window is gone the launcher returns a failure and Git
# restores the file and exits; stop it when it does not.
stop_parent() {
    [[ -n "$parent_pid" ]] || return 0
    local tries=0
    while kill -0 "$parent_pid" 2>/dev/null && ((tries++ < 100)); do sleep 0.1; done
    kill -TERM "$parent_pid" 2>/dev/null || true
    wait "$parent_pid" 2>/dev/null || true
    parent_pid=
}

output_names() { swaymsg -t get_outputs | jq -r '.[].name' | sort; }

# The outputs present now that were not in $screens_before.
new_outputs() { comm -13 <(printf '%s\n' "$screens_before") <(output_names); }

# open_screen: create, size and focus the temporary output for PREVIEW_SIZE.
open_screen() {
    local added
    focus_before=$(swaymsg -t get_outputs | jq -r '.[] | select(.focused) | .name')
    screens_before=$(output_names)
    [[ -n "$screens_before" ]] || die "sway lists no outputs"
    swaymsg create_output >/dev/null || die "swaymsg create_output failed"
    added=$(new_outputs)
    [[ -n "$added" && "$added" != *$'\n'* ]] \
        || die "expected one new output, found: ${added:-none}"
    screen=$added
    swaymsg -- output "$screen" mode --custom "$size" scale 1 >/dev/null \
        || die "could not set $screen to $size"
}

close_screen() {
    # An interrupt between create_output and reading its name leaves only the
    # before list; recover the name from it when exactly one output is new.
    if [[ -z "$screen" && -n "$screens_before" ]]; then
        local added
        added=$(new_outputs 2>/dev/null) || added=
        [[ -z "$added" || "$added" == *$'\n'* ]] || screen=$added
    fi
    if [[ -n "$screen" ]]; then
        swaymsg output "$screen" unplug >/dev/null 2>&1 \
            || echo "preview-app: could not unplug $screen; run: swaymsg output $screen unplug" >&2
        screen=
    fi
    if [[ -n "$focus_before" ]]; then
        swaymsg focus output "$focus_before" >/dev/null 2>&1 || true
    fi
}

cleanup() {
    local status=$?
    trap - EXIT INT TERM
    stop_app
    stop_parent
    close_screen
    [[ -z "$work" ]] || rm -rf -- "$work"
    # A run that captured nothing leaves no empty directory behind.
    ((made_output == 0)) || rmdir -- "$output" 2>/dev/null || true
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
cd /

work=$(fixture_root) || die "could not create fixture root"
home=$work/home
repo=$work/repo

# The isolated environment of the app. fixture_merge_repo gives the fixture's
# Git commands the same one, plus fixed commit dates; with the fixed identity
# in the gitconfig, the commit ids are the same on every run.
mapfile -d '' base_env < <(fixture_env "$home")

has_window() {
    swaymsg -t get_tree | jq -e --argjson pid "$app_pid" 'any(.. | objects; .pid? == $pid)' >/dev/null
}

has_journal() { compgen -G "$home/data/Branch Truce/recovery/v1/*/journal" >/dev/null; }

# The launcher's handoff of Git's path to the window.
has_intake() { compgen -G "$home/runtime/branch-truce/intake/*/*" >/dev/null; }

# find_window_process: sets app_pid to the window the launcher started, which
# runs APP with --mergetool-path and the fixture repository.
find_window_process() {
    local proc
    local -a args
    for proc in /proc/[0-9]*; do
        [[ "$(readlink -- "$proc/exe" 2>/dev/null)" == "$app" ]] || continue
        mapfile -d '' args 2>/dev/null < "$proc/cmdline" || continue
        ((${#args[@]} > 0)) || continue
        if [[ " ${args[*]} " == *" --mergetool-path "* && "${args[-1]}" == "$repo" ]]; then
            app_pid=${proc#/proc/}
            return 0
        fi
    done
    return 1
}

# running: the app and, with PREVIEW_MERGETOOL, git mergetool still run.
running() {
    { [[ -z "$app_pid" ]] || kill -0 "$app_pid" 2>/dev/null; } \
        && { [[ -z "$parent_pid" ]] || kill -0 "$parent_pid" 2>/dev/null; }
}

# wait_for WHAT CHECK DEADLINE: true once CHECK succeeds while the app runs.
wait_for() {
    until "$2"; do
        if ! running; then
            tail -n 20 -- "$log" >&2
            die "$scheme: the app or git mergetool exited while waiting for $1"
        fi
        if ((SECONDS >= $3)); then
            tail -n 20 -- "$log" >&2
            die "$scheme: waited $timeout s for $1; raise PREVIEW_TIMEOUT on a busy host"
        fi
        sleep 0.2
    done
}

window_rect() {
    swaymsg -t get_tree | jq -r --argjson pid "$app_pid" \
        '[.. | objects | select(.pid? == $pid and .visible? == true) | .rect | "\(.x),\(.y) \(.width)x\(.height)"] | .[0] // empty'
}

# scheme_colour FILE SET KEY: the R,G,B value of KEY in [Colors:SET] of FILE.
scheme_colour() {
    awk -F= -v section="[Colors:$2]" -v key="$3" '
        /^\[/ { current = $0; next }
        current == section && $1 == key { print $2; found = 1; exit }
        END { exit !found }' "$1"
}

# notice_colours FILE SET: "FILL BORDER" as R,G,B pairs for an Information
# notice drawn in the colour set SET of FILE. The fill is the border colour at
# opacity 0.2 over BackgroundNormal, as Qt Quick blends it.
notice_colours() {
    local border background
    local -a b g
    border=$(scheme_colour "$1" "$2" ForegroundActive) && background=$(scheme_colour "$1" "$2" BackgroundNormal) \
        || { echo "preview-app: $1 has no ForegroundActive or BackgroundNormal in [Colors:$2]" >&2; return 1; }
    IFS=, read -r -a b <<<"$border"
    IFS=, read -r -a g <<<"$background"
    printf '%d,%d,%d %s\n' $(((51 * b[0] + 204 * g[0] + 127) / 255)) \
        $(((51 * b[1] + 204 * g[1] + 127) / 255)) $(((51 * b[2] + 204 * g[2] + 127) / 255)) "$border"
}

# notice_bands PPM SETS...: one "SET TOP BOTTOM" line per band of PPM painted
# like an Information notice of one of SETS ("NAME FILL BORDER" strings).
notice_bands() {
    local ppm=$1 header width height
    shift
    header=$(head -n 3 -- "$ppm" | tr '\n' ' ')
    read -r _ width height _ <<<"$header"
    [[ "$header" == "P6 "* && "$width" =~ ^[1-9][0-9]*$ && "$height" =~ ^[1-9][0-9]*$ ]] \
        || { echo "preview-app: $scheme: $ppm is not a binary PPM" >&2; return 1; }
    od -An -v -tu1 -w3 -j "$(head -n 3 -- "$ppm" | wc -c)" -- "$ppm" | LC_ALL=C awk \
        -v width="$width" -v sets="$*" -v minimum=200 -v tolerance=3 '
        function near(r, g, b, s, at) {
            return (r - colour[s, at] <= tolerance && colour[s, at] - r <= tolerance \
                && g - colour[s, at + 1] <= tolerance && colour[s, at + 1] - g <= tolerance \
                && b - colour[s, at + 2] <= tolerance && colour[s, at + 2] - b <= tolerance)
        }
        BEGIN {
            count = split(sets, words, " ") / 3
            for (s = 1; s <= count; s++) {
                name[s] = words[3 * s - 2]
                split(words[3 * s - 1] "," words[3 * s], value, ",")
                for (i = 1; i <= 6; i++) colour[s, i] = value[i]
            }
        }
        {
            y = int(pixel / width)
            pixel++
            for (s = 1; s <= count; s++) {
                if (near($1, $2, $3, s, 1)) fill[s, y]++
                else if (near($1, $2, $3, s, 4)) edge[s, y]++
            }
        }
        END {
            rows = y + 1
            for (s = 1; s <= count; s++) {
                for (y = 0; y < rows; y++) {
                    if (fill[s, y] < minimum) continue
                    top = y
                    while (y + 1 < rows && fill[s, y + 1] >= minimum) y++
                    if ((edge[s, top - 1] >= minimum || edge[s, top - 2] >= minimum) \
                        && (edge[s, y + 1] >= minimum || edge[s, y + 2] >= minimum))
                        print name[s], top, y
                }
            }
        }'
}

# check_waiting_notice PPM PNG: exactly one band of PPM is painted as an
# Information notice of the stock scheme's Window or View colour set.
check_waiting_notice() {
    local stock=/usr/share/color-schemes/$scheme.colors set colours bands count
    local -a sets=()
    for set in Window View; do
        colours=$(notice_colours "$stock" "$set") || exit 1
        sets+=("$set $colours")
    done
    bands=$(notice_bands "$1" "${sets[@]}") || die "$scheme: could not read $1"
    count=$(grep -c . <<<"$bands" || true)
    ((count == 1)) || die "$scheme: expected one notice painted as Information (fill and border per set: ${sets[*]}), found $count; see $2"
    read -r set top bottom <<<"$bands"
    echo "preview-app: $scheme: one Information notice, $set colours, rows $top-$bottom" >&2
}

# write_kdeglobals COLORS: the app's kdeglobals for the scheme, with
# PREVIEW_ACCENT as ForegroundActive when it is set.
write_kdeglobals() {
    {
        if [[ -n "$accent" ]]; then
            sed "s/^ForegroundActive=.*/ForegroundActive=$accent/" -- "$1"
        else
            cat -- "$1"
        fi
        printf '\n[General]\nColorScheme=%s\n' "$scheme"
    } > "$home/config/kdeglobals"
}

# launch COLORS: start the app, or git mergetool with PREVIEW_MERGETOOL, in the
# app's environment. The tool command waits as long as this script does.
launch() {
    local -a session=("${base_env[@]}" "WAYLAND_DISPLAY=$socket" "QT_QPA_PLATFORM=wayland"
        "XDG_SESSION_TYPE=wayland" "XDG_CURRENT_DESKTOP=KDE" "KDE_SESSION_VERSION=6"
        "KDE_FULL_SESSION=true" "KDE_COLOR_SCHEME_PATH=$1")
    if [[ -z "$mergetool" ]]; then
        env -i "${session[@]}" "$app" "${select_args[@]}" "$repo" > "$log" 2>&1 < /dev/null &
        app_pid=$!
        return
    fi
    # The launcher accepts at most 3600 seconds.
    fixture_run "$home" "$repo" git config --global mergetool.truce.cmd \
        "MERGED=\"\$MERGED\" BASE=\"\$BASE\" LOCAL=\"\$LOCAL\" REMOTE=\"\$REMOTE\" '$app' --mergetool --session-wait $((timeout < 3600 ? timeout : 3600))" \
        || die "could not configure the truce mergetool"
    (cd -- "$repo" && exec env -i "${session[@]}" git --no-pager mergetool --no-prompt --tool=truce -- "$waiting_file") \
        > "$log" 2>&1 < /dev/null &
    parent_pid=$!
}

# capture SCHEME: one launch on a fresh fixture, one PNG.
capture() {
    scheme=$1
    local colors=/usr/share/color-schemes/$scheme.colors
    local file=$output/branch-truce-$scheme${mergetool:+-mergetool}${size:+-$size}.png
    log=$work/$scheme.log
    local deadline rect=
    fixture_home "$work" "$home" && fixture_gitconfig "$work" "$home" "$app" \
        && fixture_merge_repo "$work" "$home" "$repo" "${fixture_files[@]}" || die "the fixture merge did not stop on a conflict"
    write_kdeglobals "$colors"
    # A new window opens on the focused workspace.
    if [[ -n "$screen" ]]; then
        swaymsg focus output "$screen" >/dev/null || die "could not focus $screen"
    fi
    launch "$colors"
    deadline=$((SECONDS + timeout))
    [[ -z "$mergetool" ]] || wait_for "the window of Git's launcher" find_window_process "$deadline"
    wait_for "its window" has_window "$deadline"
    swaymsg "[pid=$app_pid] fullscreen enable, focus" >/dev/null
    wait_for "the loaded session" has_journal "$deadline"
    [[ -z "$mergetool" ]] || wait_for "the launcher's handoff of $waiting_file" has_intake "$deadline"
    sleep "$settle"
    rect=$(window_rect)
    [[ -n "$rect" ]] || die "$scheme: the window is not visible"
    [[ -z "$size" || "${rect#* }" == "$size" ]] || die "$scheme: the window is ${rect#* }, not $size"
    grim -g "$rect" "$file" || die "$scheme: grim failed"
    [[ -s "$file" ]] || die "$scheme: empty capture $file"
    if [[ -n "$mergetool" ]]; then
        grim -t ppm -g "$rect" "$work/$scheme.ppm" || die "$scheme: grim failed"
        check_waiting_notice "$work/$scheme.ppm" "$file"
    fi
    stop_app
    stop_parent
    printf '%s\n' "$file"
}

[[ -z "$size" ]] || open_screen
for scheme in "${schemes[@]}"; do
    capture "$scheme"
done
echo "Captures are in $output; remove it when done." >&2
