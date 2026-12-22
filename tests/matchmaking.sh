#!/usr/bin/env bash
# Runs the tests against a real zmustr, given its binary. Needs redis-server or
# valkey-server. Arguments: zmustr binary, test binary, and optionally the runtime,
# which then plays a small game against itself first.
set -euo pipefail
zmustr=$1
tests=$2
runtime=${3:-}
work=$(mktemp -d)
trap 'kill $(jobs -p) 2> /dev/null; wait 2> /dev/null; rm -rf "$work"' EXIT
port=$((10000 + RANDOM % 20000))
mkdir "$work/games"
cp "$(dirname "$0")/matchmaking/wiesel.json" "$work/games/"
cat > "$work/service.toml" << C
listen = "127.0.0.1:$((port + 1))"
internal_listen = "127.0.0.1:$((port + 2))"
games = "$work/games"
# the tests run it themselves
[[relays]]
id = "test"
address = "127.0.0.1:$((port + 3))"
[tuning]
login_per_minute = 10000
C
"$(command -v redis-server || command -v valkey-server)" --port $port --bind 127.0.0.1 \
    --save "" --dir "$work" > "$work/redis.log" &
ZMUSTR_KEYS=$("$zmustr" keygen)
ZMUSTR_RELAY_KEYS=$("$zmustr" keygen)
export ZMUSTR_KEYS ZMUSTR_RELAY_KEYS ZMUSTR_REDIS="redis://127.0.0.1:$port"
serve() {
    "$zmustr" serve --config "$work/service.toml" >> "$work/zmustr.log" 2>&1 &
    service=$!
}
sleep .5
serve
for _ in $(seq 50); do
    curl -sf "http://127.0.0.1:$((port + 1))/readyz" > /dev/null && break
    sleep .1
done
export WIESEL_TEST_RELAY_PORT=$((port + 3))
export WIESEL_TEST_ZMUSTR="http://127.0.0.1:$((port + 1))" WIESEL_TEST_RESTART="$work/restart"
[[ -z $runtime ]] || "$(dirname "$0")/matchmaking/play.sh" "$WIESEL_TEST_ZMUSTR" "$runtime"
"$tests" &
running=$!
while kill -0 $running 2> /dev/null; do
    if [[ -e $WIESEL_TEST_RESTART ]]; then
        rm "$WIESEL_TEST_RESTART"
        kill "$service"
        wait "$service" || true
        serve
    fi
    sleep .1
done
wait $running
