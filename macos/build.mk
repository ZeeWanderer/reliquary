PRESET ?= macos
# Explicit destinations stay isolated. DESTDIR mirrors both standard locations.
APPLICATIONS := $(if $(PREFIX),$(DESTDIR)$(PREFIX)/Applications)
ifneq ($(APPLICATIONS),)
destinations := "$(APPLICATIONS)" ""
else
destinations := "$(DESTDIR)/Applications" "$(DESTDIR)$(HOME)/Applications"
endif
bundle = bash tools/bundle-macos
publish = $(bundle) publish "$$BUILD_DIR" "$(config)" $(selected_apps)

# The GNU Make shipped with macOS does not provide .SHELLSTATUS.
ifeq ($(verbs),update)
selected_apps := $(shell $(bundle) installed "$(BUILD_DIR)" $(destinations) $(selected_apps) || echo failed)
ifneq ($(filter failed,$(selected_apps)),)
$(error Cannot determine installed applications)
endif
endif

.PHONY: platform-help
platform-help:
	@echo 'Build creates Release and Debug app bundles. Install links Release bundles into /Applications when writable, otherwise ~/Applications.'
	@echo 'Update refreshes apps installed from this checkout. Use PREFIX to stage under PREFIX/Applications.'

install update: $(if $(selected_apps),release)
ifneq ($(selected_apps),)
	@$(bundle) $@ "$(BUILD_DIR)" $(destinations) $(selected_apps)
else
	@echo 'No matching applications installed from this checkout.'
endif
