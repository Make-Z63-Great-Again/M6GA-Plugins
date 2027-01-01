PYTHON ?= python3
REPO_ROOT := $(abspath ../..)
PLUGIN_ID := raw_precapture
FENESTRA_SDK_DIR ?= $(REPO_ROOT)/../M6GA-Fenestra

.PHONY: all build validate test clean
all: build

build:
	FENESTRA_SDK_DIR="$(abspath $(FENESTRA_SDK_DIR))" $(PYTHON) -B "$(REPO_ROOT)/scripts/build_plugin.py" "$(PLUGIN_ID)" --channel beta --compile

validate:
	$(PYTHON) -B "$(REPO_ROOT)/scripts/build_plugin.py" "$(PLUGIN_ID)" --channel beta

test:
	$(PYTHON) -B -m unittest discover -s tests -v

clean:
	rm -rf "$(REPO_ROOT)/build/$(PLUGIN_ID)"
