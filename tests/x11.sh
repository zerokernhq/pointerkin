#!/bin/sh
# Run in a disposable Xvfb session. The clicks must pass through the pet.
set -eu
: "${DISPLAY:?Run via xvfb-run -a}"
app=${1:-./build/pointerkin}
"$app" &
pid=$!
# A separate client grabs the pointer while a drag is in progress.
xev -name 'Drag target' -geometry 160x120+320+240 -event button >/dev/null &
target=$!
trap 'kill "$pid" "$target" 2>/dev/null || :' EXIT
drag=$(timeout 5 xdotool search --sync --onlyvisible --name '^Drag target$' | head -1)
panel=$(timeout 5 xdotool search --sync --onlyvisible --name '^Pointerkin$' | head -1)
pet=$(timeout 5 xdotool search --sync --onlyvisible --name '^Pointerkin companion$' | head -1)
test -n "$panel" && test -n "$pet"
# The window manager receives an ARGB icon with a transparent top corner.
xprop -id "$panel" -notype -f _NET_WM_ICON 32c _NET_WM_ICON |
    grep -q '^_NET_WM_ICON = 48, 48, 0,'
check_pet() {
    tries=0
    until xprop -id "$panel" WM_ICON_NAME | grep -Fq "$1"; do
        tries=$((tries + 1))
        if [ "$tries" -ge 20 ]; then
            xprop -id "$panel" WM_ICON_NAME >&2
            exit 1
        fi
        sleep .05
    done
}
xdotool windowfocus "$panel"
check_pet 'Ink (black)'
xdotool mousemove 1 1
sleep .4
xdotool getwindowgeometry "$pet" | grep 'Position: 0,0 '
xdotool windowraise "$drag"
xdotool mousemove 400 300
sleep .5
first=$(xdotool getwindowgeometry "$pet")
xdotool mousedown 1 mousemove 750 480
sleep .6
test "$first" != "$(xdotool getwindowgeometry "$pet")"
# A wheel tick should move the rolling pet even with the pointer held still.
first=$(xdotool getwindowgeometry "$pet")
xdotool click 4
sleep .3
test "$first" != "$(xdotool getwindowgeometry "$pet")"
xdotool mouseup 1
# Move and click Load in one go. Its spinner reaches the top of the 72 px overlay.
sleep .5
xdotool mousemove --window "$panel" 164 236 click 1
sleep .4
xwininfo -shape -id "$pet" | grep -E 'Window shape extents:.*\+[0-4]$'
# A newly raised window must remain clickable without hiding the companion.
xdotool windowraise "$panel"
xdotool mousemove --window "$panel" 65 294
sleep .4
xwininfo -root -children | grep 'Pointerkin' | head -1 | grep 'Pointerkin companion'
xdotool click 1
sleep .2
if xdotool search --onlyvisible --name '^Pointerkin companion$'; then exit 1; fi
xdotool key --window "$panel" XF86AudioRaiseVolume
xdotool mousemove 650 450 click 2 click 3 click 4
if xdotool search --onlyvisible --name '^Pointerkin companion$'; then exit 1; fi
set -- 'Maple (orange tabby)' 'Ink (black)' 'Pearl (white)' 'Mist (blue grey)' 'Chai (seal point)' 'Fern (red fox)'
key=1
for name in "$@"; do
    xdotool key --window "$panel" "$key"
    check_pet "$name"
    key=$((key + 1))
done
xdotool key --window "$panel" space
sleep .3
xdotool search --onlyvisible --name '^Pointerkin companion$' >/dev/null
xdotool key --window "$panel" F9
sleep .1
xdotool getwindowgeometry "$pet" | grep 108x108
# Click the center of each preview tile, including the last one at the right edge.
x=44
for name in "$@"; do
    xdotool mousemove --window "$panel" "$x" 122 click 1
    check_pet "$name"
    x=$((x + 60))
done
xdotool mousemove 700 360 click 2 click 3 click 4
sleep .75
xdotool click 5
xdotool key --window "$panel" F1
xdotool keydown --window "$panel" q
wait "$pid"
kill "$target"
trap - EXIT
echo 'X11 movement, pause, keyboard and click selection, resume and quit passed'
