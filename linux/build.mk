ifeq ($(origin CC),default)
CC := clang
endif
ifeq ($(origin CXX),default)
CXX := clang++
endif
export CC CXX

PRESET ?= $(if $(QT_ROOT_DIR),linux,$(if $(shell grep -l '"local"' CMakeUserPresets.json 2>/dev/null),local,linux))
DATA_DIR := $(if $(PREFIX),$(PREFIX)/share,$(or $(XDG_DATA_HOME),$(HOME)/.local/share))
DATA_ROOT := $(DESTDIR)$(DATA_DIR)
APPLICATIONS := $(DATA_ROOT)/applications
stage := $(if $(strip $(PREFIX)$(DESTDIR)),stage)
export VCPKG_DISABLE_METRICS := 1


platform_actions := desktop icons uninstall
extras := kwin
install_usage := [kwin]

ifneq ($(filter uninstall,$(verbs)),)
ifneq ($(MAKECMDGOALS),uninstall kwin)
$(error Only make uninstall kwin is supported)
endif
endif
ifneq ($(filter kwin,$(selectors)),)
ifeq ($(filter install update uninstall desktop,$(verbs)),)
$(error Use kwin with install, update or uninstall)
endif
ifneq ($(words $(verbs)),1)
$(error Use one action at a time with kwin)
endif
endif
ifneq ($(and $(filter icons,$(MAKECMDGOALS)),$(filter-out library,$(requested))),)
$(error Only Library has generated icons)
endif

# Entry points share their app's build (e.g. library and library-reader).
# During update, preserve the exact set of registered launchers, even if
# only one of those two entry points was kept.
entries := $(foreach app,$(selected_apps),$(app) $(patsubst linux/%.desktop.in,%,$(wildcard linux/$(app)-*.desktop.in)))
ifeq ($(verbs),update)
ifneq ($(selected_apps),)
entries := $(shell bash tools/installed-linux "$(APPLICATIONS)" $(entries))
ifneq ($(.SHELLSTATUS),0)
$(error Cannot determine installed applications)
endif
selected_apps := $(strip $(foreach app,$(selected_apps),$(if $(filter $(app) $(app)-%,$(entries)),$(app))))
endif
endif

library_products = library-cover$(1).so library-http$(1).so library-mcp$(1) library-render$(1) library-position$(1) library$(1)
multitap_products = multitap-pad/lsteamclient$(1).so multitap-pad/launch$(1) multitap$(1) multitap-steam$(1)
refspec_products = refspec$(1)
crosspoint_products = crosspoint-lua$(1) crosspoint-gsi$(1).so crosspoint-led$(1).so crosspoint-voice$(1).so crosspoint-editor$(1) crosspoint-mcp$(1) crosspoint$(1)
tracker_products = tracker-http$(1).so tracker-mcp$(1) tracker$(1)
products = $(foreach app,$(selected_apps),$(call $(app)_products,$(1)))

publish = bash tools/publish-linux "$$BUILD_DIR/bin" $(call products,$(if $(filter Debug,$(config)),d))
.PHONY: platform-help kwin
kwin: ; @:
platform-help:
	@echo 'Build creates Release and Debug. Install builds Release and registers desktop entries.'
	@echo 'With no names, install includes KWin on Plasma Wayland. Update refreshes installed apps and the installed script.'
	@echo 'With names, only those items are selected, e.g. make install tracker multitap kwin.'
	@echo 'Use make uninstall kwin to remove the script.'
	@echo 'Use make configure for the workspace or make icons library for the shelf artwork.'
icons: configs := Release
icons: targets := icons
icons: publish := :

desktop: install
install update: $(if $(selected_apps),release)
ifneq ($(selected_apps),)
	install -DCm644 -t "$(APPLICATIONS)" $(foreach name,$(entries),"$(BUILD_DIR)/$(name).desktop")
else ifneq ($(selectors),kwin)
	@echo 'No matching applications installed from this checkout.'
endif
ifneq ($(filter kwin,$(selectors)),)
	@bash tools/kwin-linux "$@" "$(DATA_ROOT)" $(stage)
else ifeq ($(selectors),)
	@bash tools/kwin-linux $(if $(filter install,$@),auto,update) "$(DATA_ROOT)" $(stage)
endif

uninstall:
	@bash tools/kwin-linux uninstall "$(DATA_ROOT)" $(stage)
