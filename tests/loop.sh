#!/bin/sh
# A whole transfer on this computer: v4recv (the POSIX build) into a scratch folder, v4send from a
# made-up game folder; then the checks that matter: same bytes, nothing sent twice, a changed file
# sent again, a wrong code refused, a path out of the drawer refused, a system drawer refused.
set -u
B=$(cd "$(dirname "$0")/.." && pwd)/build
T=$(mktemp -d "${TMPDIR:-/tmp}/v4send-test.XXXXXX")
PORT=$((47400 + $$ % 500))
fails=0
ok() { echo "ok   $1"; }
no() { echo "FAIL $1"; fails=$((fails + 1)); }
recv() { "$B/v4recv" --dest "$T/out" --code 424242 --port $PORT "$@" > "$T/recv.log" 2>&1 & RPID=$!; i=0; while ! grep -q 'The code' "$T/recv.log" 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done; }
stop() { kill $RPID 2>/dev/null; wait $RPID 2>/dev/null; }

mkdir -p "$T/game/DATA/SUB" "$T/game/DATA/VIDS" "$T/out" "$T/man"
head -c 300000 /dev/urandom > "$T/game/GAME.EXE"
head -c 1500000 /dev/urandom > "$T/game/DATA/RES.000"
head -c 70000 /dev/urandom > "$T/game/DATA/SUB/MAP.LVL"
: > "$T/game/DATA/EMPTY.DAT"
head -c 99999 /dev/urandom > "$T/game/DATA/VIDS/FILM.SMK"
cat > "$T/man/testgame.manifest" <<M
title   Test Game
need    game.exe
need    data/res.000
dest    Games:TestGame
copy    GAME.EXE
copy    data
option  films  data/vids  the films
M

recv
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send1.log" 2>&1
r=$?; stop
G="$T/out/Games/TestGame"
[ $r = 0 ] && ok "a transfer ends well" || { no "a transfer ends well (exit $r)"; cat "$T/send1.log" "$T/recv.log"; }
same=1; for f in GAME.EXE DATA/RES.000 DATA/SUB/MAP.LVL DATA/EMPTY.DAT; do cmp -s "$T/game/$f" "$G/$f" || same=0; done
[ $same = 1 ] && ok "the files arrive byte for byte, in Games:TestGame" || no "the files arrive byte for byte"
[ ! -e "$G/DATA/VIDS" ] && ok "an option not asked for stays behind" || no "an option not asked for stays behind"
[ ! -e "$G/v4recv.part" ] && ok "no temporary file is left" || no "no temporary file is left"

recv
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send2.log" 2>&1; stop
grep -q 'Done: 0 sent, 4 already there' "$T/send2.log" && ok "a second run sends nothing" || { no "a second run sends nothing"; tail -2 "$T/send2.log"; }

head -c 70000 /dev/urandom > "$G/DATA/SUB/MAP.LVL"
recv
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 --with films testgame > "$T/send3.log" 2>&1; stop
grep -q 'Done: 2 sent, 3 already there' "$T/send3.log" && cmp -s "$T/game/DATA/SUB/MAP.LVL" "$G/DATA/SUB/MAP.LVL" && cmp -s "$T/game/DATA/VIDS/FILM.SMK" "$G/DATA/VIDS/FILM.SMK" \
	&& ok "a damaged file goes again, and --with takes the option" || { no "a damaged file goes again, and --with takes the option"; tail -2 "$T/send3.log"; }

recv
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 111111 testgame > "$T/send4.log" 2>&1; r=$?; stop
[ $r != 0 ] && grep -q 'wrong code' "$T/send4.log" && ok "a wrong code is refused" || no "a wrong code is refused"

recv --keep
python3 -I - "$PORT" > "$T/raw.log" 2>&1 <<'PY'
import socket, sys, zlib
def talk(lines):
    s = socket.create_connection(("127.0.0.1", int(sys.argv[1])), 5); f = s.makefile("rwb")
    out = [f.readline().decode().strip()]
    for l in lines:
        f.write((l + "\n").encode()); f.flush()
        if not l.startswith(("GAME", "TOTAL")): out.append(f.readline().decode().strip())
    s.close(); return out
print("escape", talk(["HELLO 1 424242", "DEST Games:TestGame", "TOTAL 1 4", "FILE 4 %08x ../../outside.txt" % zlib.crc32(b"evil")]))
print("system", talk(["HELLO 1 424242", "DEST SYS:Prefs"]))
print("colon", talk(["HELLO 1 424242", "DEST Games:TestGame", "TOTAL 1 4", "FILE 4 %08x Work:x" % zlib.crc32(b"evil")]))
PY
stop
grep -q "escape.*NO not a path" "$T/raw.log" && [ ! -e "$T/out/outside.txt" ] && [ ! -e "$T/outside.txt" ] && ok "a path out of the drawer is refused" || { no "a path out of the drawer is refused"; cat "$T/raw.log"; }
grep -q "system.*NO it will not write to SYS:" "$T/raw.log" && ok "a system drawer is refused" || { no "a system drawer is refused"; cat "$T/raw.log"; }
grep -q "colon.*NO not a path" "$T/raw.log" && ok "a path with a volume in it is refused" || { no "a path with a volume in it is refused"; cat "$T/raw.log"; }

# Asked at the Vampire: the answer is the drawer the game's own drawer (TestGame) is made in.
recvAsk() { printf '%s\n' "$1" | "$B/v4recv" --dest "$T/out" --code 424242 --port $PORT --ask > "$T/recv.log" 2>&1 & RPID=$!; i=0; while ! grep -q 'The code' "$T/recv.log" 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done; }
recvAsk "Work:Stuff"
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send5.log" 2>&1; r=$?; stop
[ $r = 0 ] && grep -q 'choose where Test Game goes' "$T/send5.log" && cmp -s "$T/game/GAME.EXE" "$T/out/Work/Stuff/TestGame/GAME.EXE" \
	&& ok "asked, it goes into the drawer picked, in its own drawer" || { no "asked, it goes into the drawer picked"; cat "$T/send5.log" "$T/recv.log"; }
recvAsk "Work:Stuff/TestGame"
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send6.log" 2>&1; r=$?; stop
[ $r = 0 ] && grep -q 'Done: 0 sent, 4 already there' "$T/send6.log" && [ ! -e "$T/out/Work/Stuff/TestGame/TestGame" ] \
	&& ok "picking the game's own drawer does not make another in it" || { no "picking the game's own drawer"; cat "$T/send6.log"; }
recvAsk ""
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send7.log" 2>&1; r=$?; stop
[ $r = 0 ] && grep -q 'Done: 0 sent, 4 already there' "$T/send7.log" && ok "no answer keeps the PC's drawer" || { no "no answer keeps the PC's drawer"; cat "$T/send7.log"; }

[ $fails = 0 ] && rm -rf "$T" || echo "(left in $T)"
echo "loop: $fails failed"
exit $fails
