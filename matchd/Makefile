# gm168-matchd: runs the sensor vendor's matching engine for the GM168SEC driver.
#
#   make                         build the relay and the engine host (needs gcc + mingw-w64)
#   sudo make install            install binaries and systemd units
#   sudo make install-dll DLL=/path/to/GoodixEngineAdapter.dll
#   sudo make enable             start the socket; first start creates the Wine prefix
#   sudo make uninstall
#
# The vendor DLL is NOT part of this repository and must not be redistributed: copy it
# from your own Windows installation of the sensor driver (see README.md).

PREFIX   ?= /usr/local
LIBEXEC  := $(PREFIX)/lib/gm168-matchd
SHARE    := $(PREFIX)/share/gm168-matchd
UNITDIR  ?= /etc/systemd/system
MINGW_CC ?= x86_64-w64-mingw32-gcc
CFLAGS   ?= -O2 -Wall -Wextra

all: gm168-matchd gm168-matchd-engine.exe

gm168-matchd: gm168-matchd.c
	$(CC) $(CFLAGS) -o $@ $<

gm168-matchd-engine.exe: gm168-matchd-engine.c
	$(MINGW_CC) -O2 -Wall -o $@ $<

install: all
	install -Dm755 gm168-matchd $(DESTDIR)$(LIBEXEC)/gm168-matchd
	install -Dm644 gm168-matchd-engine.exe $(DESTDIR)$(LIBEXEC)/gm168-matchd-engine.exe
	install -d $(DESTDIR)$(SHARE)
	sed -e 's|@LIBEXEC@|$(LIBEXEC)|g' -e 's|@SHARE@|$(SHARE)|g' gm168-matchd.service.in \
	  > $(DESTDIR)$(UNITDIR)/gm168-matchd.service
	install -Dm644 gm168-matchd.socket $(DESTDIR)$(UNITDIR)/gm168-matchd.socket
	@echo "Now: sudo make install-dll DLL=<your GoodixEngineAdapter.dll>  &&  sudo make enable"

install-dll:
	@test -n "$(DLL)" || { echo "usage: sudo make install-dll DLL=/path/to/GoodixEngineAdapter.dll"; exit 1; }
	install -Dm644 "$(DLL)" $(DESTDIR)$(SHARE)/GoodixEngineAdapter.dll

enable:
	systemctl daemon-reload
	systemctl enable --now gm168-matchd.socket
	systemctl restart gm168-matchd.service
	systemctl --no-pager --lines=5 status gm168-matchd.service || true

uninstall:
	-systemctl disable --now gm168-matchd.socket gm168-matchd.service
	rm -f $(DESTDIR)$(UNITDIR)/gm168-matchd.service $(DESTDIR)$(UNITDIR)/gm168-matchd.socket
	rm -rf $(DESTDIR)$(LIBEXEC) $(DESTDIR)$(SHARE)
	-systemctl daemon-reload
	@echo "The Wine prefix in /var/lib/gm168-matchd and learned templates in /var/lib/fprint are left in place."

clean:
	rm -f gm168-matchd gm168-matchd-engine.exe

.PHONY: all install install-dll enable uninstall clean
