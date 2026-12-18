# v4send

Copies a game's files from the Steam or GOG install on your PC to an Apollo **Vampire V4** over
the network, for Amiga ports that use the original game's data (such as [RTSigh](https://github.com/slaapliedje/rtsigh), the War Wind
engine).

Two small programs:

- **v4recv** runs on the Vampire. You start it when you want to receive; it shows a code and
  waits. Nothing listens on the network before or after.
- **v4send** runs on the PC (Linux, Windows, macOS). It finds the game in your Steam or GOG
  library, finds the waiting Vampire, asks for the code and sends.

Each game is described by a small text file, a **manifest**: where the stores install it, which
files the Amiga port needs, which parts are optional (the films, say) and the default drawer on
the Amiga. v4send and v4recv know nothing about any game; a port ships its own manifests.

## Install

From the [releases](https://github.com/slaapliedje/v4send/releases):

- **Vampire:** unpack `v4recv-VERSION-amiga.zip` (UnZip comes with ApolloOS) anywhere, for
  example SYS:Tools. It needs a TCP/IP stack (bsdsocket.library). On an Amiga without an FPU
  (a plain 68020 or 68030) use `v4recv-68020` from the same drawer; it works the same.
- **Linux:** unpack `v4send-VERSION-linux-x86_64.tar.gz` and run `v4send/v4send`.
- **Windows:** unpack `v4send-VERSION-windows-x86_64.zip` and run `v4send\v4send.exe` from a
  command prompt. Windows Firewall may ask the first time: allow it on private networks, so it can
  find the Vampire.
- **macOS:** unpack `v4send-VERSION-macos.zip` (Apple silicon and Intel). It is not signed: the
  first time, run `xattr -d com.apple.quarantine v4send/v4send` or allow it in System Settings,
  Privacy & Security.

The games' manifests come with the ports: run v4send in the folder of the port's PC download
that holds them, or give `--manifests DIR`, or a `.manifest` file's path.

## Use

On the Vampire, double-click **v4recv** (or run it in a Shell). It shows a six-digit code. When the
PC starts sending, v4recv asks where the game goes: a drawer requester opens at the drawer the
game's manifest proposes (`Games:` for War Wind), and the game's own drawer (`WarWind`) is made
in the drawer you pick. Pick that drawer itself to update a copy already there.

On the PC, in the folder of the port's PC download that holds its manifests (RTSigh's
`manifests`, for example):

    v4send --list                 the games it has manifests for, and where it found them
    v4send warwind                send War Wind (asks for the code)
    v4send --with films warwind   with the films too
    v4send --dry-run warwind2     just list what it would send

It finds the Vampire by itself on the same network; otherwise `--to 192.168.x.y`. Sending again
only sends what is missing or changed: every file is checked by its CRC on both sides.

v4recv's options (Shell arguments or tooltypes in its icon):

| | |
|---|---|
| `DEST=drawer` | put the files here, whatever the PC proposes |
| `CODE=n` | use this code instead of a new random one |
| `NAME=text` | the name the PC sees |
| `PORT=n` | another port than 47320 |
| `KEEP` | keep waiting after a transfer |
| `WINDOW` | (Shell) open its own window, as from Workbench: for an installer that runs it |
| `ASK` | (Shell) ask where the game goes; from Workbench and with `WINDOW` it always asks |
| `NOASK` | don't ask: take the manifest's drawer |
| `LIST` | (Shell, without `WINDOW`) name every file as it comes, as well as the progress bar |
| `AUTOCLOSE` | close its window by itself when it is done (after an error it waits for Return) |

From Workbench and with `WINDOW` it opens a window of its own: the code to type on the PC, then a
picture of the game, a progress bar and a Stop button (the close gadget stops it too). In a plain
Shell it stays text. The picture is the cover the store keeps on the PC (Steam's library cache,
Heroic's image cache) or one the manifest names with `banner`; nothing is downloaded, and
`v4send --no-banner` sends none. It needs a Workbench with more than 256 colours.

With `DEST` it never asks. Without `DEST` and without asking, it takes the manifest's drawer
(e.g. `Games:WarWind`), but never on a system volume; the volume has to exist.

Before anything is sent v4recv checks the room on the volume, counting what is already in the
drawer (that is not sent again), and refuses with a message on both sides if it cannot fit.

It ends with a return code an installer can test: **0** the files are there, **5** stopped or
cancelled by the person (Ctrl-C, Cancel in the requester), **20** it could not be done (no room,
files that would not write, three wrong codes, no network).

## Speed

On a V4 Standalone over its own Ethernet: about 3.7 MB/s to a hard disk, 6.8 MB/s to RAM:. War
Wind (210 MB without its films) takes about a minute. Checking a copy that is already there runs
at 7 MB/s.

## Manifests

    title   War Wind
    steam   1741140                    Steam app id(s)
    gog     1455545518                 GOG product id(s)
    folder  War Wind                   the folder's name in GOG and Wine installs
    need    WW.EXE                     files that must be there (any letter case)
    dest    Games:WarWind              the Amiga drawer it goes to
    copy    WW.EXE                     a file or a folder (all of it)
    copy    Data
    option  films  Data/VIDS  the films (218 MB)

`option NAME PATH WORDS` leaves PATH out unless `--with NAME` is given.
`banner FILE` names a picture for v4recv's window (PNG, baseline JPEG or PPM; `{here}/...` beside
the manifest or `{out}/...` made by the converter); without it the store's cover on the PC is used.

Started with no arguments (double-clicked), v4send shows the games it found and asks the rest.
Port authors: see [docs/porting.md](docs/porting.md).

**Converting on the PC first.** A port whose Amiga data has to be made from the game's (music to
another format, videos re-encoded, a CD image unpacked) can have its own converter run on the PC,
where it takes seconds instead of the Amiga's minutes:

    prepare     python3 {here}/prepare-data.py {game} {out}
    prepare-if  videos  --videos               added to the command with --with videos
    copy        Data                           from {out} now: what the converter made
    option      videos  Video  the videos, re-encoded (slow)

`{game}` is the game's folder, `{here}` the manifest's folder (ship the converter next to it) and
`{out}` a working folder kept between runs (in the user's cache folder: `~/.cache/v4send/NAME`,
`~/Library/Caches/v4send/NAME`, `%LOCALAPPDATA%\v4send\NAME`). v4send prints the command before
running it; `--dry-run` only prints it. If the command fails, nothing is sent. `need` still names
the files that identify the installed game.

**A manifest is like a program**: with `prepare` it runs a command on your computer. Use the
manifests that come with the ports you trust.

Each port ships its own manifest (and converter) with its PC download; v4send finds manifests next
to itself, in `manifests` beside it or the current folder, or where `--manifests` says, and also
takes a `.manifest` file's path as the game.

v4send looks in Steam's libraries (all of them), GOG Galaxy (Windows registry and default
folders), Heroic and Lutris on Linux, CrossOver bottles on the Mac and Wine prefixes; `--from DIR`
gives the folder by hand.

## Building

    make            v4send and a v4recv for this computer (for testing)
    make test       a whole transfer between the two, with the checks
    make amiga      v4recv for the Vampire (bebbo's m68k-amigaos-gcc 6.5)
    make win        v4send.exe (mingw-w64)
    make dist       the archives

The protocol is in [docs/protocol.md](docs/protocol.md).

## Licence

GPL version 3 or later; see COPYING.
