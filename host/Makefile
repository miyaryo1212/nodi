# usb-status-lamp, host side
#
#   make test             run the tests (no hardware, no root)
#   sudo make install     CLI, example check, udev rule, service account, unit
#   sudo make uninstall
#
# `install` does not enable the service; see README.md.
#
# SPDX-License-Identifier: MIT

PREFIX     ?= /usr/local
SYSCONFDIR ?= /etc
DESTDIR    ?=
PYTHON     ?= python3

BINDIR     := $(DESTDIR)$(PREFIX)/bin
LIBDIR     := $(DESTDIR)$(PREFIX)/lib/usb-status-lamp
UDEVDIR    := $(DESTDIR)$(SYSCONFDIR)/udev/rules.d
SYSUSERS   := $(DESTDIR)$(SYSCONFDIR)/sysusers.d
UNITDIR    := $(DESTDIR)$(SYSCONFDIR)/systemd/system

.PHONY: test install uninstall

test:
	$(PYTHON) -m unittest discover -s tests

install:
	install -D -m 0755 usb_status_lamp.py $(BINDIR)/usb-status-lamp
	install -D -m 0755 examples/check-systemd.sh $(LIBDIR)/check-systemd.sh
	install -D -m 0644 udev/60-usb-status-lamp.rules $(UDEVDIR)/60-usb-status-lamp.rules
	install -D -m 0644 sysusers.d/usb-status-lamp.conf $(SYSUSERS)/usb-status-lamp.conf
	install -D -m 0644 systemd/usb-status-lamp.service $(UNITDIR)/usb-status-lamp.service
ifeq ($(DESTDIR),)
	systemd-sysusers $(SYSUSERS)/usb-status-lamp.conf
	udevadm control --reload
	udevadm trigger --subsystem-match=hidraw --subsystem-match=usb
	systemctl daemon-reload
	@echo "installed. next: systemctl enable --now usb-status-lamp"
endif

uninstall:
	rm -f $(BINDIR)/usb-status-lamp
	rm -rf $(LIBDIR)
	rm -f $(UDEVDIR)/60-usb-status-lamp.rules
	rm -f $(SYSUSERS)/usb-status-lamp.conf
	rm -f $(UNITDIR)/usb-status-lamp.service
