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
xdotool windowfocus "$panel"
xdotool mousemove 400 300
sleep .5
first=$(xdotool getwindowgeometry "$pet")
xdotool mousemove 750 480
sleep .6
test "$first" != "$(xdotool getwindowgeometry "$pet")"
xdotool mousemove --window "$panel" 65 294
sleep .4
xdotool click 1
sleep .2
if xdotool search --onlyvisible --name '^Pointerkin companion$'; then exit 1; fi
xdotool key --window "$panel" 1 space
sleep .3
xdotool search --onlyvisible --name '^Pointerkin companion$' >/dev/null
xdotool key --window "$panel" F9
sleep .1
xdotool getwindowgeometry "$pet" | grep 108x108
xdotool mousemove --window "$panel" 280 122 click 1
xdotool mousemove 700 360 click 4
sleep .75
xdotool click 5
xdotool key --window "$panel" F1
xdotool keydown --window "$panel" q
wait "$pid"
trap - EXIT
echo 'X11 movement, pause, switch, resume and quit passed'
