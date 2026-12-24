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
DATA_DIR := $(if $(PREFIX),$(PREFIX)/share,$(or $(XDG_DATA_HOME),$(HOME)/.local/share))
APPLICATIONS := $(DESTDIR)$(DATA_DIR)/applications
export VCPKG_DISABLE_METRICS := 1

apps := library tracker multitap refspec
actions := build release debug test install run configure icons desktop help
requested := $(sort $(filter $(apps),$(MAKECMDGOALS)))
unknown := $(filter-out $(actions) $(apps),$(MAKECMDGOALS))

# Validate the entire command before an unrecognized selector can turn a
# scoped install into an install of every app.
ifneq ($(unknown),)
$(error Unknown action or app "$(unknown)". Try make help)
endif
ifneq ($(and $(filter run,$(MAKECMDGOALS)),$(word 2,$(requested))),)
$(error Run one app at a time with make run APP)
endif
ifneq ($(and $(filter icons,$(MAKECMDGOALS)),$(filter-out library,$(requested))),)
$(error Only Library has generated icons)
endif

# App names after an action select its scope. By themselves they still
# request a Release build. A bare "make run" opens Library as before.
selected_apps := $(or $(requested),$(apps))
ifeq ($(MAKECMDGOALS),run)
selected_apps := library
endif
.PHONY: $(actions) $(apps)
ifeq ($(filter $(actions),$(MAKECMDGOALS)),)
$(apps): release
else
$(apps): ; @:
endif

help:
	@echo 'make [build|release|debug|test|install] [APP ...]'
	@echo 'make run APP'
	@echo 'Available apps are $(apps).'
	@echo 'Omit app names to build, test or install all apps.'
	@echo 'Build creates Release and Debug. Install builds Release and registers desktop entries.'
	@echo 'Use make configure for the workspace or make icons library for the shelf artwork.'

# Ninja owns build parallelism. Keep its configurations and publishing
# steps sequential even under make -j, with one configure per invocation.
.NOTPARALLEL:
compile_targets := configure release debug icons
$(compile_targets): export TMPDIR := $(BUILD_DIR)/tmp
$(compile_targets): export XDG_CACHE_HOME := $(CURDIR)/build/cache
$(compile_targets): export CCACHE_DIR := $(CURDIR)/build/cache/ccache

configure:
	@mkdir -p "$(TMPDIR)" "$(XDG_CACHE_HOME)"
	@bash tools/configure-linux "$(PRESET)" "$(BUILD_DIR)"

library_products = library-cover$(1).so library-http$(1).so library-mcp$(1) library-render$(1) library$(1)
multitap_products = multitap$(1) multitap-steam$(1)
refspec_products = refspec$(1)
tracker_products = tracker-http$(1).so tracker-mcp$(1) tracker$(1)
products = $(foreach app,$(selected_apps),$(call $(app)_products,$(1)))

build: release debug
release: config := Release
release: suffix :=
debug: config := Debug
debug: suffix := d
targets := $(selected_apps)
# Directory targets include the app's nested tests and shared dependencies.
# Only a repository-wide test builds and runs the cross-app checks.
ifneq ($(filter test,$(MAKECMDGOALS)),)
release: targets := $(if $(requested),$(foreach app,$(requested),apps/$(app)/all),all)
endif
release debug: configure
	cmake --build --preset "$(PRESET)" --config $(config) --parallel "$(JOBS)" --target $(targets)
	@bash tools/publish-linux "$(BUILD_DIR)/bin" $(call products,$(suffix))

test: release
ifneq ($(requested),)
	@for app in $(requested); do \
		ctest --test-dir "$(BUILD_DIR)/apps/$$app" -C Release --no-tests=error --output-on-failure || exit $$?; \
	done
else
	ctest --preset "$(PRESET)" -C Release --no-tests=error --output-on-failure
endif

run: release
	"$(CURDIR)/bin/$(or $(requested),library)"

icons: configure
	cmake --build --preset "$(PRESET)" --config Release --parallel "$(JOBS)" --target icons

# A launcher is named after its app, with extra entry points such as
# library-reader using the same prefix. Select templates, never stale outputs.
entries := $(foreach app,$(selected_apps),$(app) $(patsubst linux/%.desktop.in,%,$(wildcard linux/$(app)-*.desktop.in)))
desktop: install
install: release
	install -DCm644 -t "$(APPLICATIONS)" $(foreach name,$(entries),"$(BUILD_DIR)/$(name).desktop")
