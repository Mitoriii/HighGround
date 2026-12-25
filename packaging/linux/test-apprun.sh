#!/bin/sh
# Checks AppRun without Wine: a stand-in runner writes down what it was started with.
#
#   sh packaging/linux/test-apprun.sh
set -eu

source=$(dirname "$(readlink -f "$0")")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

app=$work/app
mkdir -p "$app/usr/share/highground"
cp "$source/AppRun" "$app/AppRun"
printf 'exe 1' > "$app/usr/share/highground/swrots.exe"
printf 'dll 1' > "$app/usr/share/highground/core.dll"
printf 'licence' > "$app/usr/share/highground/LICENSE"
touch "$work/disc image.iso"

cat > "$work/runner" <<'RUNNER'
#!/bin/sh
{
    printf 'cwd=%s\n' "$(pwd -P)"
    printf 'prefix=%s\n' "$WINEPREFIX"
    for arg in "$@"; do printf 'arg=%s\n' "$arg"; done
} > "$RUNNER_LOG"
RUNNER

failed=0
check()
{
    if [ "$2" = "$3" ]; then
        echo "ok: $1"
    else
        echo "FAILED: $1"
        echo "  expected: $3"
        echo "  got:      $2"
        failed=1
    fi
}

run()
{
    HIGHGROUND_HOME=$work/data HIGHGROUND_RUNNER="sh $work/runner" RUNNER_LOG=$work/log sh "$app/AppRun" "$@"
}
data=$(readlink -f "$work")/data
image=$(readlink -f "$work/disc image.iso")
windows_image=Z:$(printf '%s' "$image" | tr / '\\')

unset WINEPREFIX
run --play
check "the program files are copied" "$(cat "$work/data/game/swrots.exe")$(cat "$work/data/game/core.dll")" "exe 1dll 1"
check "the licence is copied" "$(cat "$work/data/game/LICENSE")" "licence"
check "runs in the game's folder" "$(sed -n 's/^cwd=//p' "$work/log")" "$data/game"
check "the prefix is next to it" "$(sed -n 's/^prefix=//p' "$work/log")" "$work/data/prefix"
check "the program, then the arguments" "$(sed -n 's/^arg=//p' "$work/log" | tr '\n' '|')" "$work/data/game/swrots.exe|--play|"

run --install "$work/disc image.iso"
check "--install <image> becomes a Windows path" "$(sed -n 's/^arg=//p' "$work/log" | tr '\n' '|')" \
    "$work/data/game/swrots.exe|--install|$windows_image|"
run --prepare "--install=$work/disc image.iso"
check "--install=<image> becomes a Windows path" "$(sed -n 's/^arg=//p' "$work/log" | tr '\n' '|')" \
    "$work/data/game/swrots.exe|--prepare|--install=$windows_image|"
run --install 'D:\games\disc.iso'
check "a Windows path is left alone" "$(sed -n 's/^arg=//p' "$work/log" | tr '\n' '|')" \
    "$work/data/game/swrots.exe|--install|D:\\games\\disc.iso|"

# What the player's game wrote is kept, and a new version replaces the program files.
printf 'mine' > "$work/data/game/settings.ini"
printf 'exe 2' > "$app/usr/share/highground/swrots.exe"
run
check "an update replaces swrots.exe" "$(cat "$work/data/game/swrots.exe")" "exe 2"
check "and keeps the player's files" "$(cat "$work/data/game/settings.ini")" "mine"
check "no arguments, none passed" "$(sed -n 's/^arg=//p' "$work/log" | tr '\n' '|')" "$work/data/game/swrots.exe|"

WINEPREFIX=$work/other run
check "a WINEPREFIX of the player's is kept" "$(sed -n 's/^prefix=//p' "$work/log")" "$work/other"

# The menu entry: only from an AppImage, and only once the game's icon is there.
entry=$work/xdg/applications/highground.desktop
menu()
{
    XDG_DATA_HOME=$work/xdg APPIMAGE="$work/High \$Ground 100%.AppImage" run "$@"
}
XDG_DATA_HOME=$work/xdg run
printf 'icon' > "$work/data/game/swrots.ico"
XDG_DATA_HOME=$work/xdg run
check "no menu entry without an AppImage" "$([ -e "$entry" ] && echo yes || echo no)" "no"
rm "$work/data/game/swrots.ico"
menu
check "no menu entry without the game's icon" "$([ -e "$entry" ] && echo yes || echo no)" "no"

# The program writes the icon while it runs (it installs the game): the entry follows.
cat > "$work/installer" <<'RUNNER'
#!/bin/sh
printf 'icon' > swrots.ico
exit 3
RUNNER
status=0
XDG_DATA_HOME=$work/xdg APPIMAGE=$work/first.AppImage HIGHGROUND_HOME=$work/data \
    HIGHGROUND_RUNNER="sh $work/installer" sh "$app/AppRun" || status=$?
check "the program's exit code is kept" "$status" "3"
check "the menu entry comes once the icon is written" "$(sed -n 's/^Exec=//p' "$entry")" "\"$work/first.AppImage\""

menu --play
check "the menu entry starts the AppImage" "$(sed -n 's/^Exec=//p' "$entry")" \
    "\"$work/High \\\\\$Ground 100%%.AppImage\""
check "with the game's icon" "$(sed -n 's/^Icon=//p' "$entry")" "$work/data/game/swrots.ico"
check "and the program still runs" "$(sed -n 's/^arg=//p' "$work/log" | tr '\n' '|')" "$work/data/game/swrots.exe|--play|"
rm "$entry"
HIGHGROUND_MENU=0 menu
check "HIGHGROUND_MENU=0 writes no menu entry" "$([ -e "$entry" ] && echo yes || echo no)" "no"

exit $failed
