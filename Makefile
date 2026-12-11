# BirdieNet developer entry points
PY ?= python3
PORT ?= 12000
PIO ?= pio

.PHONY: help demo demo-bg test lint format firmware clean

help:
	@echo "BirdieNet"
	@echo "  make demo       Run the live simulator on http://localhost:$(PORT)"
	@echo "  make test       Run Python unit tests"
	@echo "  make lint       Check formatting (clang-format + ruff if present)"
	@echo "  make format     Auto-format firmware sources"
	@echo "  make firmware   Build all ESP32 targets with PlatformIO"

demo:
	$(PY) simulator/server.py --port $(PORT)

demo-bg:
	$(PY) simulator/server.py --port $(PORT) > simulator.log 2>&1 & echo "PID $$!"

test:
	$(PY) -m unittest discover -s tests -v

lint:
	@command -v clang-format >/dev/null && clang-format --dry-run --Werror \
		$$(find firmware -name '*.cpp' -o -name '*.h') || echo "clang-format not installed, skipping"
	@command -v ruff >/dev/null && ruff check simulator tools tests || echo "ruff not installed, skipping"

format:
	@command -v clang-format >/dev/null && clang-format -i \
		$$(find firmware -name '*.cpp' -o -name '*.h') || echo "clang-format not installed"

firmware:
	cd firmware && $(PIO) run

clean:
	rm -rf firmware/.pio simulator.log
	find . -name __pycache__ -type d -prune -exec rm -rf {} +
