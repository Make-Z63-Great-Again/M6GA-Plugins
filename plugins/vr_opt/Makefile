PYTHON ?= python3
ROOT := $(abspath ../..)
FENESTRA_SDK_DIR ?= $(ROOT)/../M6GA-Fenestra
export FENESTRA_SDK_DIR

.PHONY: all build validate test clean
all: build

build:
	cd "$(ROOT)" && "$(PYTHON)" -B scripts/build_plugin.py vr_opt --channel beta --compile

validate:
	cd "$(ROOT)" && "$(PYTHON)" -B scripts/build_plugin.py vr_opt --channel beta

test:
	"$(PYTHON)" -B -m unittest discover -s tests -v

clean:
	rm -rf "$(ROOT)/build/vr_opt"

.PHONY: test-wlm
test-wlm: build
	"$(PYTHON)" -B tests/run_wlm.py
