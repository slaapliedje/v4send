# The v4send protocol, version 1

Two programs: **v4recv** on the Vampire (it waits) and **v4send** on a PC (it sends). Port
47320, TCP for the transfer and UDP for finding the Vampire. Everything but file contents is a
line of text ending in `\n`. Sizes are whole numbers; the Amiga side never formats or reads a
floating-point number (libnix's printf cannot).

## Finding a waiting Vampire

The PC sends the datagram `V4SEND? 1` to 255.255.255.255:47320, up to four times half a second
apart. A v4recv that is waiting answers to the sender's address and port:

    V4RECV! 1 PORT NAME

Only a running v4recv answers; nothing listens once it has quit. A broadcast does not cross
routers: on another subnet, give `--to ADDRESS`.

## The transfer

    v4recv: V4RECV 1 NAME
    v4send: HELLO 1 CODE [banner]       the code v4recv shows; "banner": it can send a picture
    v4recv: OK                          or NO wrong code (three wrong codes: it quits)
            OK banner W H               it has a window that shows a picture, of at most W x H
    v4send: GAME TITLE                  shown on the Vampire
    v4send: BANNER W H                  only after "OK banner": then W*H*3 bytes, 24-bit RGB, no reply
    v4send: DEST DRAWER                 e.g. Games:WarWind
    v4recv: ASKING                      (sometimes) someone at the Vampire is picking the drawer: wait
    v4recv: DEST FREE_KB DRAWER         the drawer it will really use, and the free space there
                                        or NO REASON
    v4send: TOTAL FILES KB              too much for the room there: the first FILE is answered NO
    then for each file:
    v4send: FILE SIZE CRC32 PATH        CRC32 in 8 hex digits; PATH under the drawer, '/' between names
    v4recv: HAVE                        it is there with that size and CRC: not sent
            SEND                        send it
            NO REASON                   refused: the transfer stops
    v4send: SIZE bytes                  only after SEND
    v4recv: DONE                        written and its CRC right
            BAD REASON                  not kept (disk full, CRC wrong ...); the stream stays in step
    ...
    v4send: END
    v4recv: BYE SENT KEPT

## What v4recv will write

- The drawer comes from v4recv itself (`DEST=` in the Shell or its icon) if given; otherwise the
  PC's `DEST`, but never on a system volume (SYS:, System:, C:, S:, L:, Libs:, Devs:, Fonts:,
  Locale:, Env:, EnvArc:, T:, RAM:, ...). The volume has to exist; drawers are made as needed,
  each with a default drawer icon so it shows on Workbench.
- A PATH is names joined by `/`: none empty, `.` or `..`, none with `:` `\` `"` or control
  characters, none over 107 characters. Anything else is refused.
- A file is written to `DRAWER/v4recv.part` and takes its name only when all of it came and its
  CRC is right, so a cut-off transfer leaves no half files; sending again goes on where it stopped.

## What it is not

The code keeps someone else on the network from sending files by accident while v4recv waits; it
is not encryption or real authentication. Run v4recv only when you are sending, on a network you
trust.
