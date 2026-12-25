#!/bin/sh
# Run in a disposable Xvfb session. The clicks must pass through the pet.
set -eu
: "${DISPLAY:?Run via xvfb-run -a}"
app=${1:-./build/pointerkin}
"$app" &
pid=$!
trap 'kill "$pid" 2>/dev/null || :' EXIT
panel=$(timeout 5 xdotool search --sync --onlyvisible --name '^Pointerkin$' | head -1)
pet=$(timeout 5 xdotool search --sync --onlyvisible --name '^Pointerkin companion$' | head -1)
test -n "$panel" && test -n "$pet"
check_cat() {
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
check_cat 'Midnight (black)'
xdotool mousemove 1 1
sleep .4
xdotool getwindowgeometry "$pet" | grep 'Position: 0,0 '
xdotool mousemove 400 300
sleep .5
first=$(xdotool getwindowgeometry "$pet")
xdotool mousedown 1 mousemove 750 480
sleep .6
test "$first" != "$(xdotool getwindowgeometry "$pet")"
xdotool mouseup 1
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
xdotool key --window "$panel" 3
check_cat 'Snow (white)'
xdotool key --window "$panel" 1 space
sleep .3
check_cat 'Ginger (orange)'
xdotool search --onlyvisible --name '^Pointerkin companion$' >/dev/null
xdotool key --window "$panel" F9
sleep .1
xdotool getwindowgeometry "$pet" | grep 108x108
xdotool mousemove --window "$panel" 280 122 click 1
check_cat 'Snow (white)'
xdotool mousemove --window "$panel" 190 122 click 1
check_cat 'Midnight (black)'
xdotool mousemove 700 360 click 2 click 3 click 4
sleep .75
xdotool click 5
xdotool key --window "$panel" F1
xdotool keydown --window "$panel" q
wait "$pid"
trap - EXIT
echo 'X11 movement, pause, keyboard and click selection, resume and quit passed'
