PRESET ?= macos
APPLICATIONS := $(DESTDIR)$(if $(PREFIX),$(PREFIX),$(HOME))/Applications
bundle = bash tools/bundle-macos
publish = $(bundle) publish "$(BUILD_DIR)" "$(config)" $(selected_apps)

# The GNU Make shipped with macOS does not provide .SHELLSTATUS.
ifeq ($(verbs),update)
selected_apps := $(shell $(bundle) installed "$(BUILD_DIR)" "$(APPLICATIONS)" $(selected_apps) || echo failed)
ifneq ($(filter failed,$(selected_apps)),)
$(error Cannot determine installed applications)
endif
endif

.PHONY: platform-help
platform-help:
	@echo 'Build creates Release and Debug app bundles. Install links deployed Release bundles into ~/Applications.'
	@echo 'Update refreshes apps installed from this checkout. Use PREFIX to stage under PREFIX/Applications.'

install update: $(if $(selected_apps),release)
ifneq ($(selected_apps),)
	@$(bundle) install "$(BUILD_DIR)" "$(APPLICATIONS)" $(selected_apps)
else
	@echo 'No matching applications installed from this checkout.'
endif
