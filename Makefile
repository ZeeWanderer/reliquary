SHELL := /bin/bash
.DEFAULT_GOAL := build
ifeq ($(origin CC),default)
CC := clang
endif
ifeq ($(origin CXX),default)
CXX := clang++
endif
export CC CXX

PRESET ?= $(if $(QT_ROOT_DIR),linux,$(if $(shell grep -l '"local"' CMakeUserPresets.json 2>/dev/null),local,linux))
BUILD_DIR := $(CURDIR)/build/$(PRESET)
JOBS ?= $(or $(CMAKE_BUILD_PARALLEL_LEVEL),6)
TEST_TMPDIR := $(or $(TMPDIR),/tmp)
DATA_DIR := $(if $(PREFIX),$(PREFIX)/share,$(or $(XDG_DATA_HOME),$(HOME)/.local/share))
APPLICATIONS := $(DESTDIR)$(DATA_DIR)/applications
export VCPKG_DISABLE_METRICS := 1

# Keep compiler scratch settings out of the launched desktop processes.
build release debug configure test install icons library tracker: export TMPDIR := $(BUILD_DIR)/tmp
build release debug configure test install icons library tracker: export XDG_CACHE_HOME := $(CURDIR)/build/cache
build release debug configure test install icons library tracker: export CCACHE_DIR := $(CURDIR)/build/cache/ccache

.PHONY: build release debug configure test run run-library run-tracker library tracker desktop install icons
configure:
	@mkdir -p "$(TMPDIR)" "$(XDG_CACHE_HOME)"
	@bash tools/configure-linux "$(PRESET)" "$(BUILD_DIR)"

# Keep producers and consumers in the same Ninja invocation. Multi-config
# module maps must be generated separately for each configuration.
apps := library tracker
library_products = library-cover$(1).so library-http$(1).so library-mcp$(1) library-render$(1) library$(1)
tracker_products = tracker$(1)-http.so tracker$(1)-ui tracker$(1)
products = $(foreach app,$(apps),$(call $(app)_products,$(1)))
build: configs := Release Debug
release library tracker test: configs := Release
debug: configs := Debug
library tracker: apps = $@
test: targets := all
build release debug library tracker test: configure
	@for config in $(configs); do \
		cmake --build --preset "$(PRESET)" --config "$$config" --parallel "$(JOBS)" --target $(or $(targets),$(apps)) || exit $$?; \
	done
	@bash tools/publish-linux "$(BUILD_DIR)/bin" $(if $(filter Release,$(configs)),$(call products,)) $(if $(filter Debug,$(configs)),$(call products,d))
	$(if $(filter test,$@),TMPDIR="$(TEST_TMPDIR)" ctest --preset "$(PRESET)" -C Release --output-on-failure)

run: run-library
run-library: library
	"$(CURDIR)/bin/library"
run-tracker: tracker
	"$(CURDIR)/bin/tracker"

icons: configure
	cmake --build --preset "$(PRESET)" --config Release --parallel "$(JOBS)" --target icons

desktop: install
install: release
	install -DCm644 -t "$(APPLICATIONS)" "$(BUILD_DIR)"/{library,library-reader,tracker}.desktop
