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

apps := library tracker multitap
app_tests := $(addprefix test-,$(apps))
build_targets := build release debug test $(apps) $(app_tests)
compile_targets := $(build_targets) configure install icons

# Keep compiler scratch settings out of the launched desktop processes.
$(compile_targets): export TMPDIR := $(BUILD_DIR)/tmp
$(compile_targets): export XDG_CACHE_HOME := $(CURDIR)/build/cache
$(compile_targets): export CCACHE_DIR := $(CURDIR)/build/cache/ccache

.PHONY: $(compile_targets) run $(addprefix run-,$(apps)) desktop
configure:
	@mkdir -p "$(TMPDIR)" "$(XDG_CACHE_HOME)"
	@bash tools/configure-linux "$(PRESET)" "$(BUILD_DIR)"

# Keep producers and consumers in the same Ninja invocation. Multi-config
# module maps must be generated separately for each configuration.
library_products = library-cover$(1).so library-http$(1).so library-mcp$(1) library-render$(1) library$(1)
multitap_products = multitap$(1) multitap-steam$(1)
tracker_products = tracker$(1)-http.so tracker$(1)-ui tracker$(1)
selected_apps := $(apps)
products = $(foreach app,$(selected_apps),$(call $(app)_products,$(1)))
build: configs := Release Debug
release $(apps) test $(app_tests): configs := Release
debug: configs := Debug
$(apps) $(app_tests): selected_apps = $(patsubst test-%,%,$@)

# Ninja and CTest both mirror the CMake directory tree. An app's subtree
# includes its nested tests and pulls in shared build dependencies as needed.
test: targets := all
test: test_scope := --preset "$(PRESET)"
$(app_tests): targets = apps/$(selected_apps)/all
$(app_tests): test_scope = --test-dir "$(BUILD_DIR)/apps/$(selected_apps)"
$(build_targets): configure
	@for config in $(configs); do \
		cmake --build --preset "$(PRESET)" --config "$$config" --parallel "$(JOBS)" --target $(or $(targets),$(selected_apps)) || exit $$?; \
	done
	@bash tools/publish-linux "$(BUILD_DIR)/bin" $(if $(filter Release,$(configs)),$(call products,)) $(if $(filter Debug,$(configs)),$(call products,d))
	$(if $(filter test $(app_tests),$@),TMPDIR="$(TEST_TMPDIR)" ctest $(test_scope) -C Release --no-tests=error --output-on-failure)

run: run-library
$(addprefix run-,$(apps)): run-%: %
	"$(CURDIR)/bin/$*"

icons: configure
	cmake --build --preset "$(PRESET)" --config Release --parallel "$(JOBS)" --target icons

desktop: install
install: release
	install -DCm644 -t "$(APPLICATIONS)" "$(BUILD_DIR)"/{library,library-reader,tracker,multitap}.desktop
