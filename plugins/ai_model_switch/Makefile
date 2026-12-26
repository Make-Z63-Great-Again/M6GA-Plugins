PYTHON ?= python3
REPO_ROOT := $(abspath ../..)
PLUGIN_ID := ai_model_switch
FENESTRA_SDK_DIR ?= $(REPO_ROOT)/../M6GA-Fenestra

.PHONY: all build validate test clean
all: build

ifneq ($(strip $(FENESTRA_AI_MODELS_DIR)),)
build: export FENESTRA_SDK_DIR := $(abspath $(FENESTRA_SDK_DIR))
build: export CPATH := $(REPO_ROOT)/build/ai-local
build:
	$(PYTHON) -B "$(FENESTRA_SDK_DIR)/host/z63_ai_layout.py" "$(REPO_ROOT)/build/ai-local/ai_models_layout.h"
	$(PYTHON) -B "$(REPO_ROOT)/scripts/build_plugin.py" "$(PLUGIN_ID)" --compile
else
build:
	$(MAKE) -C "$(REPO_ROOT)" plugins PLUGINS="$(PLUGIN_ID)" PYTHON="$(PYTHON)" FENESTRA_SDK_DIR="$(abspath $(FENESTRA_SDK_DIR))"
endif

validate:
	$(PYTHON) -B "$(REPO_ROOT)/scripts/build_plugin.py" "$(PLUGIN_ID)"

test:
	$(PYTHON) -B -m unittest discover -s tests -v

clean:
	rm -rf "$(REPO_ROOT)/build/$(PLUGIN_ID)"
