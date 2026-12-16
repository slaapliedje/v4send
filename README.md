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

## Use

On the Vampire, double-click **v4recv** (or run it in a Shell). It shows a six-digit code.

On the PC:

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

Without `DEST`, v4recv takes the drawer from the manifest (e.g. `Games:WarWind`), but never on a
system volume. The volume has to exist.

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
