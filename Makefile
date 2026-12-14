PREFIX ?= /usr/local
LIBEXEC ?= $(PREFIX)/libexec
CONFIG ?= /etc/xoutbox.conf
SENDMAIL ?= /usr/sbin/sendmail
CFLAGS ?= -O2 -g
SOURCES = src/main.c src/message.c src/spool.c

.PHONY: all clean install test FORCE
all: xoutbox-submit
	ln -sf xoutbox-submit courier-submit
	ln -sf xoutbox-submit dovecot-submit

xoutbox-submit: $(SOURCES) src/submit.h Makefile FORCE
	$(CC) $(CPPFLAGS) -D_GNU_SOURCE -DCONFIG='"$(CONFIG)"' -DSENDMAIL='"$(SENDMAIL)"' \
		$(CFLAGS) -std=c99 -Wall -Wextra -Wpedantic $(SOURCES) $(LDFLAGS) -o $@

install: all
	install -D -m 755 xoutbox-submit $(DESTDIR)$(LIBEXEC)/xoutbox-submit
	ln -sf xoutbox-submit $(DESTDIR)$(LIBEXEC)/courier-submit
	ln -sf xoutbox-submit $(DESTDIR)$(LIBEXEC)/dovecot-submit

test:
	python3 tests/test.py

clean:
	rm -f xoutbox-submit courier-submit dovecot-submit
