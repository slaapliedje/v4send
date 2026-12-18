# v4send: game files from a PC's Steam or GOG install to a Vampire V4.
#   make            v4send for this computer, and v4recv built for it too (to test without a Vampire)
#   make amiga      v4recv for the Vampire (bebbo's m68k-amigaos-gcc)
#   make win        v4send.exe (mingw-w64)
#   make test       a whole transfer between the two on this computer
#   make dist       the archives: Linux, Windows, Amiga (dist-mac on a Mac)
CC      ?= cc
CFLAGS  ?= -O2 -D_FORTIFY_SOURCE=2 -Wall -Wextra -Wno-format-truncation -std=c99 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE
B        = build
VERSION  = 0.3
COMMON   = common/vsock.c common/crc32.c
HDRS     = common/vsock.h common/crc32.h common/proto.h pc/find.h pc/art.h pc/image.h

# The Amiga build: never -m68080 (gcc's 080 opcodes trap on the V4's cores); -fbbb=- always.
AMIGACC     ?= m68k-amigaos-gcc
AMIGACFLAGS ?= -O2 -m68060 -mhard-float -noixemul -fbbb=- -Wall -std=gnu99
WINCC       ?= x86_64-w64-mingw32-gcc

all: $(B)/v4send $(B)/v4recv

$(B):
	mkdir -p $(B) $(B)/amiga $(B)/win

$(B)/v4send: pc/v4send.c pc/find.c pc/art.c pc/image.c $(COMMON) $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ pc/v4send.c pc/find.c pc/art.c pc/image.c $(COMMON) -lm

$(B)/v4recv: amiga/v4recv.c $(COMMON) $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ amiga/v4recv.c $(COMMON)

amiga: $(B)/amiga/v4recv $(B)/amiga/v4recv-68020
$(B)/amiga/v4recv: amiga/v4recv.c amiga/gui.c amiga/gui.h $(COMMON) $(HDRS) | $(B)
	$(AMIGACC) $(AMIGACFLAGS) -o $@ amiga/v4recv.c amiga/gui.c $(COMMON) -Wl,-Map,$@.map
	@if $(AMIGACC:gcc=objdump) -d $@ | grep -E 'btst #-[0-9]+,-?[0-9]+\((a5|a7|sp)\)'; then echo "miscompiled btst found"; exit 1; fi
	@if grep -q '__divsf3\|__mulsf3\|__adddf3' $@.map; then echo "soft floats linked in: -mhard-float did not take"; exit 1; fi

# For Amigas without an FPU (a plain 68020/68030, a PiStorm set up as one): no FPU instructions at all.
$(B)/amiga/v4recv-68020: amiga/v4recv.c amiga/gui.c amiga/gui.h $(COMMON) $(HDRS) | $(B)
	$(AMIGACC) $(filter-out -m68060 -mhard-float,$(AMIGACFLAGS)) -m68020 -msoft-float -o $@ amiga/v4recv.c amiga/gui.c $(COMMON) -lm
	@if $(AMIGACC:gcc=objdump) -d $@ | grep -E 'btst #-[0-9]+,-?[0-9]+\((a5|a7|sp)\)'; then echo "miscompiled btst found"; exit 1; fi
	@if $(AMIGACC:gcc=objdump) -d $@ | grep -P '\tf(move|add|sub|mul|div|cmp|tst|int|sgl)[a-z]*(\.[a-z])?\s'; then echo "FPU instructions in the 68020 build"; exit 1; fi

$(B)/mkicon: tools/mkicon.c tools/amigaicon.c tools/amigaicon.h | $(B)
	$(CC) $(CFLAGS) -o $@ tools/mkicon.c tools/amigaicon.c

win: $(B)/win/v4send.exe
$(B)/win/v4send.exe: pc/v4send.c pc/find.c pc/art.c pc/image.c $(COMMON) $(HDRS) | $(B)
	$(WINCC) -O2 -Wall -Wno-format-truncation -std=c99 -o $@ pc/v4send.c pc/find.c pc/art.c pc/image.c $(COMMON) -lws2_32 -ladvapi32 -static

test: $(B)/v4send $(B)/v4recv
	tests/loop.sh

DIST = $(B)/dist
# One archive per system; "make dist" builds them all here (the Mac's needs a Mac: GitHub builds it).
dist-linux: $(B)/v4send
	rm -rf $(DIST)/linux && mkdir -p $(DIST)/linux/v4send
	cp $(B)/v4send README.md COPYING $(DIST)/linux/v4send/
	cd $(DIST)/linux && tar czf ../v4send-$(VERSION)-linux-x86_64.tar.gz v4send

dist-win: $(B)/win/v4send.exe
	rm -rf $(DIST)/win && mkdir -p $(DIST)/win/v4send
	cp $(B)/win/v4send.exe COPYING $(DIST)/win/v4send/ && cp README.md $(DIST)/win/v4send/README.txt
	cd $(DIST)/win && rm -f ../v4send-$(VERSION)-windows-x86_64.zip && zip -qr ../v4send-$(VERSION)-windows-x86_64.zip v4send

# The Mac's: one program for Apple silicon and Intel.
dist-mac: | $(B)
	$(CC) $(CFLAGS) -arch arm64 -arch x86_64 -mmacosx-version-min=11.0 -o $(B)/v4send-mac pc/v4send.c pc/find.c pc/art.c pc/image.c $(COMMON)
	rm -rf $(DIST)/mac && mkdir -p $(DIST)/mac/v4send
	cp $(B)/v4send-mac $(DIST)/mac/v4send/v4send && cp README.md COPYING $(DIST)/mac/v4send/
	cd $(DIST)/mac && rm -f ../v4send-$(VERSION)-macos.zip && zip -qr ../v4send-$(VERSION)-macos.zip v4send

dist-amiga: $(B)/amiga/v4recv $(B)/amiga/v4recv-68020 $(B)/mkicon
	rm -rf $(DIST)/amiga && mkdir -p $(DIST)/amiga/v4recv
	cp $(B)/amiga/v4recv $(B)/amiga/v4recv-68020 COPYING $(DIST)/amiga/v4recv/ && cp README.md $(DIST)/amiga/v4recv/README.txt
	$(B)/mkicon $(DIST)/amiga/v4recv/v4recv.info && $(B)/mkicon $(DIST)/amiga/v4recv/v4recv-68020.info && $(B)/mkicon $(DIST)/amiga/v4recv.info --drawer
	cd $(DIST)/amiga && rm -f ../v4recv-$(VERSION)-amiga.zip && zip -qr ../v4recv-$(VERSION)-amiga.zip v4recv v4recv.info

dist: dist-linux dist-win dist-amiga

clean:
	rm -rf $(B)

.PHONY: all amiga win test dist dist-linux dist-win dist-mac dist-amiga clean
