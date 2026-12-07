CXX ?= g++
PKG_CONFIG ?= pkg-config
CXXFLAGS ?= -O2
PACKAGES := audacious Qt6Widgets
PLUGIN_DIR ?= $(shell $(PKG_CONFIG) --variable=plugin_dir audacious)
TARGET := analog-vu.so

.PHONY: all check-deps install uninstall clean
all: $(TARGET)

check-deps:
	$(PKG_CONFIG) --exists $(PACKAGES) || { echo 'Audacious and Qt6 development files are required.' >&2; exit 1; }

$(TARGET): analog-vu.cc spectrum.h | check-deps
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -fPIC -shared \
		$(shell $(PKG_CONFIG) --cflags $(PACKAGES)) -o $@ $< \
		$(LDFLAGS) $(shell $(PKG_CONFIG) --libs $(PACKAGES)) $(LDLIBS)

install: $(TARGET)
	@test -n "$(PLUGIN_DIR)"
	install -Dm755 $(TARGET) "$(DESTDIR)$(PLUGIN_DIR)/Visualization/$(TARGET)"

uninstall:
	@test -n "$(PLUGIN_DIR)"
	rm -f "$(DESTDIR)$(PLUGIN_DIR)/Visualization/$(TARGET)"

clean:
	rm -f $(TARGET)
