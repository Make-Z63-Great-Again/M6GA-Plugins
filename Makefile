PYTHON ?= python3
FENESTRA_SDK_DIR ?= ../M6GA-Fenestra
# Maintainer-controlled plugin list for full/release builds. Leave empty to build all plugins/*/.
# Individual plugin PRs must never edit this file; use plugins/<id>/Makefile for local builds.
PLUGINS ?=
PACK_DIR ?= build/FENESTRA

.PHONY: all plugins pack validate release-json test check clean
all: plugins

validate:
	$(PYTHON) -B scripts/build_plugin.py

release-json:
	$(PYTHON) -B scripts/build_plugin.py --gen-release

test:
	$(PYTHON) -B -m unittest discover -s tests -v
	@for d in plugins/*/tests; do \
		if [ -d "$$d" ]; then \
			echo "==> Running tests in $$d"; \
			$(PYTHON) -B -m unittest discover -s "$$d" -v || exit 1; \
		fi; \
	done

check:
	$(PYTHON) -B tools/check_public_export.py

plugins:
	@FENESTRA_SDK_DIR="$(abspath $(FENESTRA_SDK_DIR))" $(PYTHON) -B -c '\
import os, shutil, subprocess, sys; \
from pathlib import Path; \
plugins = sys.argv[1:] or sorted(p.name for p in Path("plugins").iterdir() if p.is_dir() and not p.name.startswith(".")); \
sys.exit(print("build: no plugins registered yet under plugins/") or 0) if not plugins else None; \
env = dict(os.environ); \
dirs = [Path("/opt/homebrew/opt/llvm/bin"), Path("/opt/homebrew/bin"), Path("/usr/local/opt/llvm/bin"), Path("/usr/local/bin")]; \
tools = ("clang", "ld.lld", "llvm-nm", "llvm-objcopy"); \
found = {}; \
[found.__setitem__(t, Path(next((str(d / t) for d in dirs if (d / t).is_file()), "") or shutil.which(t) or "").resolve()) for t in tools]; \
missing = [t for t, p in found.items() if not str(p) or not p.is_file()]; \
sys.exit("Missing LLVM tools: " + ", ".join(missing)) if missing else None; \
parents = {p.parent for p in found.values()}; \
lbin = next(iter(parents)) if len(parents) == 1 else (Path("build") / ".llvm-bin").resolve(); \
lbin.mkdir(parents=True, exist_ok=True) if len(parents) > 1 else None; \
[(lbin / t).unlink() if (lbin / t).is_symlink() or (lbin / t).exists() else None for t in found] if len(parents) > 1 else None; \
[(lbin / t).symlink_to(p) for t, p in found.items()] if len(parents) > 1 else None; \
env["FENESTRA_LLVM_BIN"] = str(lbin); \
env["PATH"] = str(lbin) + os.pathsep + env.get("PATH", ""); \
[shutil.rmtree(Path("build") / pid, ignore_errors=True) or subprocess.run([sys.executable, "-B", "scripts/build_plugin.py", pid, "--compile"], env=env, check=True) for pid in plugins]' $(PLUGINS)

pack: plugins
	@rm -rf "$(PACK_DIR)"
	@mkdir -p "$(PACK_DIR)/PLUGINS" "$(PACK_DIR)/SHUTTER_SOUND"
	@for w in build/*/*.wlm; do \
		if [ -f "$$w" ]; then cp "$$w" "$(PACK_DIR)/PLUGINS/"; fi; \
	done
	@if [ -f "plugins/shutter/assets/HAJIMI.WAV" ]; then \
		cp "plugins/shutter/assets/HAJIMI.WAV" "$(PACK_DIR)/SHUTTER_SOUND/HAJIMI.WAV"; \
	fi
	@echo "pack: staged $(PACK_DIR) (PLUGINS + SHUTTER_SOUND)"

clean:
	rm -rf build
