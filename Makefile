# v4send: game files from a PC's Steam or GOG install to a Vampire V4.
#   make            v4send for this computer, and v4recv built for it too (to test without a Vampire)
#   make amiga      v4recv for the Vampire (bebbo's m68k-amigaos-gcc)
#   make win        v4send.exe (mingw-w64)
#   make test       a whole transfer between the two on this computer
#   make dist       the archives: Linux, Windows, Amiga
CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -Wno-format-truncation -std=c99 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE
B        = build
VERSION  = 0.1
COMMON   = common/vsock.c common/crc32.c
HDRS     = common/vsock.h common/crc32.h common/proto.h pc/find.h

# The Amiga build: never -m68080 (gcc's 080 opcodes trap on the V4's cores); -fbbb=- always.
AMIGACC     ?= m68k-amigaos-gcc
AMIGACFLAGS ?= -O2 -m68060 -mhard-float -noixemul -fbbb=- -Wall -std=gnu99
WINCC       ?= x86_64-w64-mingw32-gcc

all: $(B)/v4send $(B)/v4recv

$(B):
	mkdir -p $(B) $(B)/amiga $(B)/win

$(B)/v4send: pc/v4send.c pc/find.c $(COMMON) $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ pc/v4send.c pc/find.c $(COMMON)

$(B)/v4recv: amiga/v4recv.c $(COMMON) $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ amiga/v4recv.c $(COMMON)

amiga: $(B)/amiga/v4recv
$(B)/amiga/v4recv: amiga/v4recv.c $(COMMON) $(HDRS) | $(B)
	$(AMIGACC) $(AMIGACFLAGS) -o $@ amiga/v4recv.c $(COMMON) -Wl,-Map,$@.map
	@if $(AMIGACC:gcc=objdump) -d $@ | grep -E 'btst #-[0-9]+,-?[0-9]+\((a5|a7|sp)\)'; then echo "miscompiled btst found"; exit 1; fi
	@if grep -q '__divsf3\|__mulsf3\|__adddf3' $@.map; then echo "soft floats linked in: -mhard-float did not take"; exit 1; fi

$(B)/mkicon: tools/mkicon.c tools/amigaicon.c tools/amigaicon.h | $(B)
	$(CC) $(CFLAGS) -o $@ tools/mkicon.c tools/amigaicon.c

win: $(B)/win/v4send.exe
$(B)/win/v4send.exe: pc/v4send.c pc/find.c $(COMMON) $(HDRS) | $(B)
	$(WINCC) -O2 -Wall -Wno-format-truncation -std=c99 -o $@ pc/v4send.c pc/find.c $(COMMON) -lws2_32 -ladvapi32 -static

test: $(B)/v4send $(B)/v4recv
	tests/loop.sh

DIST = $(B)/dist
dist: $(B)/v4send $(B)/amiga/v4recv $(B)/win/v4send.exe $(B)/mkicon
	rm -rf $(DIST) && mkdir -p $(DIST)/linux/v4send/manifests $(DIST)/win/v4send/manifests $(DIST)/amiga/v4recv
	cp $(B)/v4send README.md COPYING $(DIST)/linux/v4send/ && cp manifests/*.manifest $(DIST)/linux/v4send/manifests/
	cp $(B)/win/v4send.exe COPYING $(DIST)/win/v4send/ && cp README.md $(DIST)/win/v4send/README.txt && cp manifests/*.manifest $(DIST)/win/v4send/manifests/
	cp $(B)/amiga/v4recv COPYING $(DIST)/amiga/v4recv/ && cp README.md $(DIST)/amiga/v4recv/README.txt && $(B)/mkicon $(DIST)/amiga/v4recv/v4recv.info && $(B)/mkicon $(DIST)/amiga/v4recv.info --drawer
	cd $(DIST)/linux && tar czf ../v4send-$(VERSION)-linux.tar.gz v4send
	cd $(DIST)/win && rm -f ../v4send-$(VERSION)-windows.zip && zip -qr ../v4send-$(VERSION)-windows.zip v4send
	cd $(DIST)/amiga && rm -f ../v4recv-$(VERSION)-amiga.zip && zip -qr ../v4recv-$(VERSION)-amiga.zip v4recv v4recv.info

clean:
	rm -rf $(B)

.PHONY: all amiga win test dist clean
