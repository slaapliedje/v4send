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
r=$?; wait $RPID; rr=$?
G="$T/out/Games/TestGame"
[ $rr = 0 ] && ok "v4recv ends with 0 after a transfer" || no "v4recv ends with 0 after a transfer (exit $rr)"
grep -q '\[####.*100%' "$T/recv.log" && ok "a progress bar is shown, to 100%" || { no "a progress bar is shown"; cat "$T/recv.log"; }
! grep -q 'RES.000' "$T/recv.log" && ok "the files are not listed unless asked" || no "the files are not listed unless asked"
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

# A port's converter run on the PC first: its output is what goes. A folder name with a space and a quote.
mkdir -p "$T/port" "$T/Bob's game/data"
printf 'hello amiga\n' > "$T/Bob's game/data/notes.txt"; cp "$T/game/GAME.EXE" "$T/Bob's game/"
cat > "$T/port/conv.sh" <<'C'
#!/bin/sh
# conv.sh GAME OUT [--extra]: GAME.EXE as is, the notes in capitals, and with --extra one file more
set -e
mkdir -p "$2/data"
cp "$1/GAME.EXE" "$2/"
tr a-z A-Z < "$1/data/notes.txt" > "$2/data/NOTES.TXT"
[ "${3:-}" = --extra ] && echo extra > "$2/data/EXTRA.TXT"
exit 0
C
cat > "$T/port/conv.manifest" <<M
title   Converted Game
need    game.exe
dest    Games:Conv
prepare     sh {here}/conv.sh {game} {out}
prepare-if  extra  --extra
copy    GAME.EXE
copy    data
option  extra  data/EXTRA.TXT  one file more
M
recv
XDG_CACHE_HOME="$T/cache" "$B/v4send" --from "$T/Bob's game" --to 127.0.0.1:$PORT --code 424242 --with extra "$T/port/conv.manifest" > "$T/send8.log" 2>&1; r=$?; stop
C2="$T/out/Games/Conv"
[ $r = 0 ] && grep -q 'HELLO AMIGA' "$C2/data/NOTES.TXT" 2>/dev/null && [ -f "$C2/data/EXTRA.TXT" ] && cmp -s "$T/game/GAME.EXE" "$C2/GAME.EXE" && [ -f "$T/cache/v4send/conv/data/NOTES.TXT" ] \
	&& ok "prepare runs the port's converter here and sends what it made" || { no "prepare runs the port's converter"; cat "$T/send8.log"; }
XDG_CACHE_HOME="$T/cache2" "$B/v4send" --from "$T/Bob's game" --dry-run "$T/port/conv.manifest" > "$T/send9.log" 2>&1
grep -q 'not run: --dry-run' "$T/send9.log" && [ ! -e "$T/cache2/v4send/conv" ] && ok "--dry-run shows the converter and does not run it" || { no "--dry-run shows the converter"; cat "$T/send9.log"; }
printf 'exit 3\n' > "$T/port/conv.sh"; recv
XDG_CACHE_HOME="$T/cache3" "$B/v4send" --from "$T/Bob's game" --to 127.0.0.1:$PORT --code 424242 "$T/port/conv.manifest" > "$T/send10.log" 2>&1; r=$?; stop
[ $r != 0 ] && grep -q 'nothing sent' "$T/send10.log" && [ ! -e "$T/out/Games/Conv/data/EXTRA.TXT.part" ] && ok "a converter that fails stops it before anything is sent" || { no "a converter that fails stops it"; cat "$T/send10.log"; }

# a picture for v4recv's window: the manifest's own, sent as it is when it fits, made smaller when not
printf 'P6\n40 20\n255\n' > "$T/man/logo.ppm"; head -c 2400 /dev/urandom >> "$T/man/logo.ppm"
printf 'banner  logo.ppm\n' >> "$T/man/testgame.manifest"
V4RECV_TEST_BANNER="$T/got.ppm" "$B/v4recv" --dest "$T/out" --code 424242 --port $PORT > "$T/recv.log" 2>&1 & RPID=$!
i=0; while ! grep -q 'The code' "$T/recv.log" 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send13.log" 2>&1; r=$?; wait $RPID
[ $r = 0 ] && cmp -s "$T/man/logo.ppm" "$T/got.ppm" && ok "a manifest's picture is shown on the other side" || { no "a manifest's picture is shown (exit $r)"; cat "$T/send13.log"; }
printf 'P6\n920 430\n255\n' > "$T/man/logo.ppm"; head -c 1186800 /dev/zero | tr '\0' 'x' >> "$T/man/logo.ppm"; rm -f "$T/got.ppm"
V4RECV_TEST_BANNER="$T/got.ppm" "$B/v4recv" --dest "$T/out" --code 424242 --port $PORT > "$T/recv.log" 2>&1 & RPID=$!
i=0; while ! grep -q 'The code' "$T/recv.log" 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send14.log" 2>&1; r=$?; wait $RPID
[ $r = 0 ] && [ "$(head -c 15 "$T/got.ppm" | tr '\n' ' ')" = "P6 460 215 255 " ] && [ "$(tail -c 3 "$T/got.ppm")" = "xxx" ] && ok "a large picture is made to fit" || { no "a large picture is made to fit (exit $r)"; cat "$T/send14.log"; }
recv
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send15.log" 2>&1; r=$?; stop
[ $r = 0 ] && ! grep -q 'Showing' "$T/send15.log" && ok "no picture is sent to a v4recv without a window" || { no "no picture without a window (exit $r)"; cat "$T/send15.log"; }

# no room: refused before a byte of a file is sent, both sides say so, v4recv ends with 20
mkdir -p "$T/small"
V4RECV_TEST_FREE_KB=100 "$B/v4recv" --dest "$T/small" --code 424242 --port $PORT > "$T/recv.log" 2>&1 & RPID=$!
i=0; while ! grep -q 'The code' "$T/recv.log" 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send11.log" 2>&1; r=$?; wait $RPID; rr=$?
[ $r != 0 ] && [ $rr = 20 ] && grep -q 'not enough room' "$T/send11.log" && grep -q 'not enough room' "$T/recv.log" && [ -z "$(find "$T/small" -type f)" ] \
	&& ok "too little room: refused before any file, v4recv ends with 20" || { no "too little room is refused (v4send $r, v4recv $rr)"; cat "$T/send11.log" "$T/recv.log"; }
# ... but what is there already counts: the same game sent again into a full disk is fine
V4RECV_TEST_FREE_KB=100 "$B/v4recv" --dest "$T/out" --code 424242 --port $PORT --list > "$T/recv.log" 2>&1 & RPID=$!
i=0; while ! grep -q 'The code' "$T/recv.log" 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
"$B/v4send" --manifests "$T/man" --from "$T/game" --to 127.0.0.1:$PORT --code 424242 testgame > "$T/send12.log" 2>&1; r=$?; wait $RPID; rr=$?
[ $r = 0 ] && [ $rr = 0 ] && ok "files already there count as room" || { no "files already there count as room (v4send $r, v4recv $rr)"; cat "$T/send12.log" "$T/recv.log"; }

[ $fails = 0 ] && rm -rf "$T" || echo "(left in $T)"
echo "loop: $fails failed"
exit $fails
