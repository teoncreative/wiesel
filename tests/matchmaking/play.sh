#!/usr/bin/env bash
# Two copies of a test game find each other and play a round, to try a server:
#   play.sh https://mm.irrl.dev build/release/runtime/wiesel-runtime [relay]
# With relay they only connect through the server's relay. The server has to know
# the game: copy wiesel.json into its games folder.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
runtime=$(realpath "$2")
server="$1 ${3:-}"
work=$(mktemp -d)
trap 'kill $(jobs -p) 2> /dev/null; wait 2> /dev/null; rm -rf "$work"' EXIT
play() {
    mkdir -p "$work/$1/data"
    echo "$3" > "$work/$1/data/endpoint.txt"
    cd "$work/$1"
    [[ -z $2 ]] || cp "$work/$2"/*.dll .
    exec stdbuf -oL "$runtime" --headless --fixed-delta 0.016 --engine-assets "$here/../../wiesel/assets" \
        --app-assets "$here/assets" --game-info "$here/gameinfo.wgame" \
        --game-data "$work/$1/data" > "$work/$1/log" 2>&1
}
play a "" "$server" &
# the second one takes the compiled scripts from the first
for _ in $(seq 600); do
    grep -q "Scripts loaded" "$work/a/log" 2> /dev/null && break
    sleep .1
done
play b a "$server" &
result=1
for _ in $(seq 400); do
    if [[ -e $work/a/data/result.txt && -e $work/b/data/result.txt ]]; then
        result=0
        break
    fi
    sleep .1
done
for player in a b; do
    answer=$(cat "$work/$player/data/result.txt" 2> /dev/null || echo "no result")
    echo "$player: $answer"
    if [[ $answer != ok ]]; then
        result=1
        tail -40 "$work/$player/log"
    fi
done
exit $result
