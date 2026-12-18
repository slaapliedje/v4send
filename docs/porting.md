# Using v4send in your port

Your Amiga port needs the files of a game people own on a PC (Steam, GOG). With v4send they do
not copy anything by hand: your installer starts **v4recv** on the Amiga, they start **v4send**
on the PC, type a six-digit code, and the files arrive in the right drawer. You ship one small
text file, a *manifest*, and, if the data has to be converted, your converter.

Nothing of the game is in your download, and v4send itself knows no game: each port ships its own
manifest.

## 1. The manifest

`mygame.manifest`, in the `manifests` folder of your port's PC download (or beside v4send):

    title   My Game
    steam   123456                  Steam's app number (store page address); several lines allowed
    gog     1234567890              GOG's product number (gogdb.org); several lines allowed
    folder  My Game                 the install folder's name, for GOG and Wine installs
    need    GAME.EXE                files that must be there, any letter case: they identify the game
    dest    Games:MyGame            where it goes on the Amiga unless the person or installer says otherwise
    copy    GAME.EXE                a file, or a folder with everything in it
    copy    DATA
    option  films  DATA/VIDEO  the films (300 MB)       left out unless --with films, or "y" in the menu
    banner  logo.png                optional: a picture for v4recv's window

Check it without a Vampire: `v4send --list` shows whether the game is found, and
`v4send --dry-run mygame` the files that would go.

**The picture.** v4recv's window shows a picture of the game, at most 460 x 215. Without a
`banner` line v4send uses the cover the store already keeps on the PC (Steam, Heroic), which most
players have. `banner` names your own instead: a file beside the manifest, `{here}/art/logo.png`,
or `{out}/banner.ppm` for one your converter makes from the player's game files. PNG (not
interlaced), baseline JPEG or PPM; larger pictures are made smaller. Do not ship the game's own art.

## 2. Converting on the PC

If the Amiga needs the data in another form (music as AIFF, a CD image unpacked, videos
re-encoded), do it on the PC, where it takes seconds:

    prepare     python3 {here}/prepare-data.py {game} {out}
    prepare-if  videos  --videos            added to the command when the option is taken
    copy        Data                        now relative to {out}: what your converter made
    option      videos  Video  the videos, re-encoded (slow)

- `{game}` is the game's folder, `{here}` the manifest's folder, `{out}` a working folder v4send
  keeps between runs. Write only into `{out}`, in the layout the Amiga drawer should have.
- Skip work that is already done: people send again after an interruption, and v4send only sends
  files that are missing or changed.
- Exit non-zero on failure: then nothing is sent.
- Say in your README what the converter needs (Python 3, ffmpeg ...). On Windows `python3` may
  not exist; `py -3` is what the python.org installer gives.
- The command runs on the player's computer. Keep the converter short and readable.

## 3. The installer on the Amiga

Ship v4recv in your archive, or use the one ApolloUpdate installs. Run it with a drawer and a
window, and test its return code: **0** everything is there, **5** the person stopped it, **20**
it could not be done (no room, no network). Installer 44 carries on after a non-zero `run` and
gives you the code.

    (set #v4recv "")
    (if (= (exists "SYS:Tools/v4recv/v4recv" (noreq)) 1) (set #v4recv "SYS:Tools/v4recv/v4recv"))
    (if (= (exists "v4recv" (noreq)) 1) (set #v4recv (expandpath "v4recv")))    ; the one in the archive

    (message (cat "v4recv now opens a window with a code.\n\n"
                  "On your PC, start v4send from this port's PC download, pick the game "
                  "and type the code. The window closes by itself when everything has arrived."))
    (set #got (run (cat "\"" #v4recv "\" DEST=\"" #drawer "\" WINDOW AUTOCLOSE")))
    (if (<> #got 0)
      (message (if (= #got 5) "The transfer was stopped."
                              "v4recv could not receive the files (its window said why).")))

Then go on as if the files had been copied by hand, or fall back to asking for a drawer.

Things that cost us time:

- **`askchoice` choices on one line each.** A choice long enough to wrap makes Installer drop the
  next one and show nothing selected.
- **Start the Installer from its icon** (or `WBRun`). `Installer SCRIPT=name` with a relative name
  after a `CD` in an Execute script said "Unable to open script".
- `DEST` fixes the drawer: v4recv then asks nothing and the manifest's `dest` is ignored. Without
  `DEST`, with a window, it asks the person with a drawer requester.
- `AUTOCLOSE` closes the window two seconds after "Done"; after an error it stays until Close is
  clicked, so the reason can be read. Without it the window always waits for Close.
- v4recv checks the room on the volume before a byte is sent, counting files already there.

## 4. What the player does

On the Amiga: your installer (or v4recv's icon). On the PC: double-click v4send in your PC
download; it lists the games it finds, asks about the options, looks for the Vampire and asks for
the code. From a command line: `v4send mygame`, `v4send --with films mygame`,
`v4send --to 192.168.x.y mygame` when the Vampire is on another subnet.

## 5. Which Amigas

v4recv is a plain AmigaOS program (2.04 and up) that needs a TCP/IP stack providing
`bsdsocket.library` (Roadshow, AmiTCP, Miami, the stacks of ApolloOS and AROS). The window is
Intuition and GadTools; the picture needs `cybergraphics.library` and a screen with more than 256
colours, and is left out otherwise. Nothing in it is specific to the Vampire. The download holds two
programs: `v4recv` for the 68060/68080 with an FPU, and `v4recv-68020` for any 68020 or better
without one (it needs `mathieeedoubbas.library` in LIBS:, which AmigaOS installs). They behave the
same; on a V4 both took 66 s for 210 MB.

Tested (0.3, V4SA, core 12846): CoffinOS r65 (AmigaOS 3.x, 800x600) and ApolloOS R9.5 (AROS,
1280x720, AROSTCP): window, picture, drawer requester, Stop, close gadget and return codes behave
the same on both. On ApolloOS the drawer requester also shows a File field (ignore it), and 210 MB
took 128 s against 66 s on CoffinOS.
