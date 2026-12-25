PYTHON ?= python3
FENESTRA_SDK_DIR ?= ../M6GA-Fenestra
PLUGINS ?= safe_format shutter vorient lang_switch grid_unlock debug_bridge

.PHONY: all plugins check clean
all: plugins

plugins:
	@FENESTRA_SDK_DIR="$(abspath $(FENESTRA_SDK_DIR))" $(PYTHON) -B -c '\
import os, shutil, subprocess, sys; \
from pathlib import Path; \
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
[shutil.rmtree(Path("build") / pid, ignore_errors=True) or subprocess.run([sys.executable, "-B", "scripts/build_plugin.py", pid, "--compile"], env=env, check=True) for pid in sys.argv[1:]]' $(PLUGINS)

check:
	$(PYTHON) -B tools/check_public_export.py

clean:
	rm -rf build
