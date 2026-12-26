# spoofiq build entry point: the targets the CI callers run (lint, build, test, coverage) and a
# few conveniences. Every preset is defined in CMakePresets.json; their names are those of the
# org's CI matrix (ai-warevo/.github, reusable__common__build_cpp23.yml).
#
#   PRESET     configure / build / test preset      (default: gcc-15-debug)
#   CMAKE_ARGS extra -D arguments for `cmake --preset`, e.g. CMAKE_ARGS=-DSPOOFIQ_BUILD_TESTS=ON
#
# CI sets PRESET in the environment; the org images name their compilers gcc-15 / clang-22.

PRESET ?= gcc-15-debug
CMAKE_ARGS ?=

# clang-format 15 or newer understands the repository's .clang-format. The first of these that is
# installed is used; the CI lint image has it as plain `clang-format`.
CLANG_FORMAT_CANDIDATES := clang-format clang-format-22 clang-format-21 clang-format-20 \
	clang-format-19 clang-format-18 clang-format-17 clang-format-16 clang-format-15
ifeq ($(origin CLANG_FORMAT), undefined)
CLANG_FORMAT := $(firstword $(foreach c,$(CLANG_FORMAT_CANDIDATES),$(if $(shell command -v $(c) 2>/dev/null),$(c),)))
endif

COVERAGE_PRESET ?= gcc-15-coverage
COVERAGE_GCOV   ?= gcov-15
COVERAGE_DIR    ?= build/coverage
GCOVR_FILTERS   ?= src include tests
GCOVR_EXCLUDES  ?= _deps
GCOVR_OPTS      ?= --gcov-ignore-errors=no_working_dir_found --exclude-unreachable-branches \
	--exclude-throw-branches --print-summary

ASAN_PRESET ?= gcc-15-asan
TSAN_PRESET ?= gcc-15-tsan
TSAN_SETARCH ?= setarch $$(uname -m) -R

# Where `make dist` collects spoofiq_app for the release workflow: build/dist/<preset>/.
DIST_DIR ?= build/dist
# The configuration a multi-config generator (Visual Studio) installs; single-config ones ignore it.
DIST_CONFIG ?= $(if $(findstring -release,$(PRESET)),Release,Debug)

# Linux development packages the GUI needs (OpenGL and X11 headers for GLFW). The org's plain
# ci-cpp23 images do not have them (only ci-cpp23-gui:gcc-15 does), so `make deps` installs them
# there; without apt-get it does nothing.
GUI_PACKAGES ?= libgl1-mesa-dev libglu1-mesa-dev mesa-common-dev libx11-dev libxrandr-dev \
	libxinerama-dev libxcursor-dev libxi-dev libxext-dev

CPP_FILES         = $(shell find src include tests -type f \( -false $(patsubst %,-o -name '*.%',cpp cxx c hpp hxx h) \) 2>/dev/null)
STAGED_CPP_FILES  = $(shell git diff --cached --name-only --diff-filter=ACMR 2>/dev/null | grep -E '\.(cpp|cxx|c|hpp|hxx|h)$$' || true)

.PHONY: help deps configure build test lint format format-staged coverage asan tsan dist debug \
	release clean clean-%

help:
	@echo "spoofiq (default PRESET=$(PRESET); presets: cmake --list-presets=all)"
	@echo ""
	@echo "Build and test:"
	@echo "  make build [PRESET=p] [CMAKE_ARGS=...]  Configure and build (CI: make deps dist)"
	@echo "  make test  [PRESET=p]                   Run ctest; says so when the preset builds no tests"
	@echo "  make configure [PRESET=p]               Configure only"
	@echo "  make deps                               Install the Linux GL/X11 dev packages (apt-get; no-op elsewhere)"
	@echo "  make debug | make release               make build PRESET=gcc-15-debug | gcc-15-release"
	@echo ""
	@echo "Checks:"
	@echo "  make lint                               clang-format --dry-run --Werror over src include tests"
	@echo "  make format | make format-staged         Apply clang-format (all files | staged files)"
	@echo "  make coverage                           Build, test and run gcovr ($(COVERAGE_PRESET)) -> $(COVERAGE_DIR)"
	@echo "  make asan | make tsan                   Build and test with ASan+UBSan | TSan"
	@echo ""
	@echo "Release and cleanup:"
	@echo "  make dist [PRESET=p]                    Build and copy spoofiq_app to $(DIST_DIR)/<preset>/"
	@echo "  make clean                              Remove build/ (all presets, coverage, dist)"
	@echo "  make clean-<preset>                     Remove build/<preset>"

configure:
	cmake --preset $(PRESET) $(CMAKE_ARGS)

build:
	cmake --preset $(PRESET) $(CMAKE_ARGS)
	cmake --build --preset $(PRESET) --parallel

# Tests are built when SPOOFIQ_BUILD_TESTS is ON (the debug, coverage and sanitizer presets).
test:
	@if [ ! -f build/$(PRESET)/CMakeCache.txt ]; then \
		echo "test: build/$(PRESET) is not configured, run 'make build PRESET=$(PRESET)' first"; exit 1; \
	fi; \
	if grep -q '^SPOOFIQ_BUILD_TESTS:BOOL=ON' build/$(PRESET)/CMakeCache.txt; then \
		ctest --preset $(PRESET) --output-on-failure; \
	else \
		echo "test: $(PRESET) builds no tests (SPOOFIQ_BUILD_TESTS=OFF), nothing to run"; \
	fi

# Linux GL/X11 development packages, where apt-get exists. The CI containers run as root.
deps:
	@if ! command -v apt-get >/dev/null 2>&1; then \
		echo "deps: no apt-get here, nothing to install"; exit 0; \
	fi; \
	if [ "$$(id -u)" = "0" ]; then SUDO=""; else SUDO="sudo"; fi; \
	$$SUDO apt-get update -qq && $$SUDO apt-get install -y -qq --no-install-recommends $(GUI_PACKAGES)

# clang-format only. clang-tidy is deliberately not part of lint: the repository's .clang-tidy
# enables every check with WarningsAsErrors '*', which the code has not been made clean under, so
# a lint job would go red for reasons no single change caused (todo/code-quality.md, CODE-26).
lint:
	@if [ -z "$(CLANG_FORMAT)" ]; then \
		echo "ERROR: clang-format not found (15 or newer; or pass CLANG_FORMAT=<path>)"; exit 1; \
	fi; \
	if [ -z "$(CPP_FILES)" ]; then echo "ERROR: no C/C++ files found under src include tests"; exit 1; fi; \
	echo "lint: $(CLANG_FORMAT) ($$($(CLANG_FORMAT) --version)), $(words $(CPP_FILES)) files"; \
	$(CLANG_FORMAT) --dry-run --Werror $(CPP_FILES)

format:
	@if [ -n "$(CPP_FILES)" ]; then $(CLANG_FORMAT) -i $(CPP_FILES); fi

format-staged:
	@if [ -n "$(STAGED_CPP_FILES)" ]; then \
		$(CLANG_FORMAT) -i $(STAGED_CPP_FILES); \
		git add $(STAGED_CPP_FILES); \
	else \
		echo "No staged C/C++ files to format"; \
	fi

# Build and test the coverage preset, then gcovr -> $(COVERAGE_DIR)/coverage.xml and htmlcov/.
# gcovr reads the project's own object directories only: the third-party code under _deps is
# built with --coverage too (it is in CMAKE_CXX_FLAGS), but gcov cannot resolve its sources and
# reports an error per file, which gcovr would only ignore again.
coverage:
	@if ! command -v gcovr >/dev/null 2>&1; then echo "ERROR: gcovr not found"; exit 1; fi
	$(MAKE) build PRESET=$(COVERAGE_PRESET)
	$(MAKE) test PRESET=$(COVERAGE_PRESET)
	@GCOV_CMD=$(COVERAGE_GCOV); \
	if ! command -v $$GCOV_CMD >/dev/null 2>&1; then echo "ERROR: $$GCOV_CMD not found"; exit 1; fi; \
	mkdir -p $(COVERAGE_DIR)/htmlcov; \
	FILTER_ARGS=""; \
	for d in $(GCOVR_FILTERS); do FILTER_ARGS="$$FILTER_ARGS --filter $$(pwd)/$$d/"; done; \
	EXCLUDE_ARGS=""; \
	for d in $(GCOVR_EXCLUDES); do EXCLUDE_ARGS="$$EXCLUDE_ARGS --exclude .*/$$d/.*"; done; \
	gcovr -r . build/$(COVERAGE_PRESET)/CMakeFiles build/$(COVERAGE_PRESET)/tests/CMakeFiles \
		--gcov-executable $$GCOV_CMD \
		$$FILTER_ARGS $$EXCLUDE_ARGS $(GCOVR_OPTS) \
		--xml $(COVERAGE_DIR)/coverage.xml --html-details $(COVERAGE_DIR)/htmlcov/index.html

asan:
	$(MAKE) build PRESET=$(ASAN_PRESET)
	$(MAKE) test PRESET=$(ASAN_PRESET)

tsan:
	$(MAKE) build PRESET=$(TSAN_PRESET)
	@if command -v setarch >/dev/null 2>&1; then \
		$(TSAN_SETARCH) $(MAKE) test PRESET=$(TSAN_PRESET); \
	else \
		$(MAKE) test PRESET=$(TSAN_PRESET); \
	fi

# The release workflow uploads $(DIST_DIR)/<preset>/ (its artifacts_base_path).
dist: build
	cmake --install build/$(PRESET) --config $(DIST_CONFIG) --prefix $(CURDIR)/$(DIST_DIR)/$(PRESET)
	@ls -l $(DIST_DIR)/$(PRESET)

debug:
	$(MAKE) build PRESET=gcc-15-debug

release:
	$(MAKE) build PRESET=gcc-15-release

clean-%:
	rm -rf build/$*

clean:
	rm -rf build
