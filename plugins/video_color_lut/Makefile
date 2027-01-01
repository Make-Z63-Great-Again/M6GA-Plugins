PYTHON ?= python3
REPO_ROOT := $(abspath ../..)
PLUGIN_ID := video_color_lut
FENESTRA_SDK_DIR ?= $(REPO_ROOT)/../M6GA-Fenestra

.PHONY: all build validate test clean
all: build

build:
	$(MAKE) -C "$(REPO_ROOT)" plugins PLUGINS="$(PLUGIN_ID)" PYTHON="$(PYTHON)" FENESTRA_SDK_DIR="$(abspath $(FENESTRA_SDK_DIR))"

validate:
	$(PYTHON) -B "$(REPO_ROOT)/scripts/build_plugin.py" "$(PLUGIN_ID)"

test:
	$(PYTHON) -B -m unittest discover -s tests -v

clean:
	rm -rf "$(REPO_ROOT)/build/$(PLUGIN_ID)"
