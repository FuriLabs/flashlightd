CC = gcc
CFLAGS = $(shell pkg-config --cflags gio-2.0 gstreamer-1.0) -Iinclude
LDFLAGS = $(shell pkg-config --libs gio-2.0 gstreamer-1.0)

SOURCES = src/flashlightd.c \
          src/sysfs.c \
          src/gstreamer.c
TARGET = flashlightd

PREFIX ?= /usr

$(TARGET):
	$(CC) $(CFLAGS) $(SOURCES) -o $(TARGET) $(LDFLAGS)

install: $(TARGET)
	install -D -m 755 $(TARGET) $(DESTDIR)$(PREFIX)/libexec/$(TARGET)
	install -D -m 644 flashlightd.service $(DESTDIR)$(PREFIX)/lib/systemd/user/flashlightd.service

clean:
	rm -f $(TARGET)
