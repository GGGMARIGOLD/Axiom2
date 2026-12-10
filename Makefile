# Axiom shortcuts. Run `make` to see them all.
PORT  ?= 8080
DATA  ?= data
BUILD ?= build
BIN   := $(BUILD)/axiom-server
JOBS  := $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)

.DEFAULT_GOAL := help
.PHONY: help deps build run test seed admin clean docker

help: ## Show this list
	@echo "Axiom commands:"
	@grep -E '^[a-z]+:.*## ' $(MAKEFILE_LIST) | awk 'BEGIN {FS = ":.*## "}; {printf "  make %-8s %s\n", $$1, $$2}'
	@echo ""
	@echo "First time? Run: make deps && make run"

deps: ## Install the compiler and libraries (Ubuntu/Debian/Codespaces or macOS)
	@if command -v apt-get >/dev/null; then \
		sudo apt-get update && sudo apt-get install -y g++ cmake make libssl-dev libsqlite3-dev libcurl4-openssl-dev ffmpeg; \
	elif command -v brew >/dev/null; then \
		brew install cmake openssl sqlite ffmpeg; \
	else \
		echo "Install a C++17 compiler, CMake, OpenSSL and SQLite dev packages for your system."; exit 1; \
	fi

build: ## Compile the server
	@command -v cmake >/dev/null || { echo "CMake is missing. Run: make deps"; exit 1; }
	@cmake -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release >/dev/null || { echo "Configure failed. Missing libraries? Run: make deps"; exit 1; }
	@cmake --build $(BUILD) -j$(JOBS)

run: build ## Build and start the site at http://localhost:8080
	@mkdir -p $(DATA)
	./$(BIN) --port $(PORT) --data $(DATA) --web web

test: build ## Run all API, security and feature tests against throwaway servers
	@python3 -c "import requests" 2>/dev/null || pip install --quiet requests
	@-pkill -f '[a]xiom-server --port 8099 ' 2>/dev/null; pkill -f '[a]xiom-server --port 8098 ' 2>/dev/null; true
	@rm -rf /tmp/axiom-test && mkdir -p /tmp/axiom-test
	@./$(BIN) --port 8099 --data /tmp/axiom-test --web web > /tmp/axiom-test.log 2>&1 & echo $$! > /tmp/axiom-test.pid
	@sleep 1
	@python3 tests/test_api.py --base http://127.0.0.1:8099 --bin $(BIN) --data /tmp/axiom-test --log /tmp/axiom-test.log; \
		status=$$?; kill `cat /tmp/axiom-test.pid` 2>/dev/null; pkill -f '[a]xiom-server --port 8099 ' 2>/dev/null; [ $$status -eq 0 ] || exit $$status
	@rm -rf /tmp/axiom-test2 && mkdir -p /tmp/axiom-test2
	@./$(BIN) --port 8098 --data /tmp/axiom-test2 --web web > /tmp/axiom-test2.log 2>&1 & echo $$! > /tmp/axiom-test2.pid
	@sleep 1
	@python3 tests/test_features.py --base http://127.0.0.1:8098 --log /tmp/axiom-test2.log; \
		status=$$?; kill `cat /tmp/axiom-test2.pid` 2>/dev/null; pkill -f '[a]xiom-server --port 8098 ' 2>/dev/null; exit $$status

seed: ## Add demo accounts and videos to the running site (needs ffmpeg)
	python3 scripts/seed_demo.py --base http://127.0.0.1:$(PORT)

admin: build ## Make an account an admin: make admin NAME=yourusername
	@test -n "$(NAME)" || { echo "Usage: make admin NAME=yourusername"; exit 1; }
	./$(BIN) --make-admin $(NAME) --data $(DATA)

clean: ## Delete the build folder (keeps your data)
	rm -rf $(BUILD)

docker: ## Build the Docker image
	docker build -t axiom .
