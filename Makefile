SHELL := /bin/bash
.DEFAULT_GOAL := build
.NOTPARALLEL:

host := $(shell uname -s)
ifeq ($(host),Linux)
platform := linux
else ifeq ($(host),Darwin)
platform := macos
else
$(error Unsupported host $(host))
endif

# CMake reads the same support list. The first app is the default for run.
apps := $(shell awk '{print $$1}' $(platform)/apps.list)
actions = build release debug test install update run configure help $(platform_actions)
verbs = $(filter $(actions),$(MAKECMDGOALS))
selectors = $(filter $(apps) $(extras),$(MAKECMDGOALS))
requested = $(sort $(filter $(apps),$(selectors)))
selected_apps = $(if $(selectors),$(requested),$(apps))
ifeq ($(MAKECMDGOALS),run)
selected_apps := $(firstword $(apps))
endif
BUILD_DIR = $(CURDIR)/build/$(PRESET)
JOBS ?= $(or $(CMAKE_BUILD_PARALLEL_LEVEL),6)
include $(platform)/build.mk

unknown := $(filter-out $(actions) $(apps) $(extras),$(MAKECMDGOALS))
ifneq ($(unknown),)
$(error Unknown action or app "$(unknown)" on $(platform). Try make help)
endif
ifneq ($(filter update,$(verbs)),)
ifneq ($(verbs),update)
$(error Run make update separately from other actions)
endif
endif
ifneq ($(and $(filter run,$(MAKECMDGOALS)),$(word 2,$(requested))),)
$(error Run one app at a time with make run APP)
endif
.PHONY: $(actions) $(apps)
ifeq ($(verbs),)
$(apps): release
else
$(apps): ; @:
endif

help: platform-help
	@echo 'make [build|release|debug|test] [APP ...]'
	@echo 'make [install|update] [APP ...] $(install_usage)'
	@echo 'make run APP'
	@echo 'Available apps are $(apps).'
	@echo 'Omit app names to build, test or install all apps.'

# Ninja owns build parallelism. Keep its configurations and publishing
# steps sequential even under make -j, with one configure per invocation.
compile_targets := configure release debug $(filter icons,$(platform_actions))
$(compile_targets): export TMPDIR := $(BUILD_DIR)/tmp
$(compile_targets): export XDG_CACHE_HOME := $(CURDIR)/build/cache
$(compile_targets): export CCACHE_DIR := $(CURDIR)/build/cache/ccache

configure:
	@mkdir -p "$(TMPDIR)" "$(XDG_CACHE_HOME)"
	@bash tools/configure-$(platform) "$(PRESET)" "$(BUILD_DIR)"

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
	@$(publish)

test: release
ifneq ($(requested),)
	@for app in $(requested); do \
		ctest --test-dir "$(BUILD_DIR)/apps/$$app" -C Release --no-tests=error --output-on-failure || exit $$?; \
	done
else
	ctest --preset "$(PRESET)" -C Release --no-tests=error --output-on-failure
endif

run: release
	"$(CURDIR)/bin/$(firstword $(selected_apps))"
