# Needs the OpenXR headers (openxr-devel, libopenxr-dev or openxr).
# For headers elsewhere: make OPENXR_CFLAGS=-I/path/to/include
OPENXR_CFLAGS ?= $(shell pkg-config --cflags openxr 2>/dev/null)
CFLAGS ?= -O2 -Wall -Wextra
DATA_HOME ?= $(or $(XDG_DATA_HOME),$(HOME)/.local/share)

LIB := libXrApiLayer_wine_wgl.so
LIB_DIR := $(DATA_HOME)/soma-vr
MANIFEST := $(DATA_HOME)/openxr/1/api_layers/implicit.d/XrApiLayer_wine_wgl.json

$(LIB): layer.c
	$(CC) -std=c11 $(CFLAGS) $(OPENXR_CFLAGS) -fPIC -shared -fvisibility=hidden $< -o $@ -ldl

install: $(LIB)
	install -Dm755 $(LIB) "$(LIB_DIR)/$(LIB)"
	mkdir -p "$(dir $(MANIFEST))"
	sed 's|@LIB@|$(LIB_DIR)/$(LIB)|' manifest.json.in > "$(MANIFEST)"

uninstall:
	rm -f "$(LIB_DIR)/$(LIB)" "$(MANIFEST)"

clean:
	rm -f $(LIB)

.PHONY: install uninstall clean
