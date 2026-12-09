#!/usr/bin/env bash
# Builds Faristol and runs its checks, the same ones .ai/sift/config/config.yaml declares.
# CI runs it in the packaging/ci/kubuntu.Dockerfile image from the checkout root, as the
# checkout's owner, since the read-only and failed-write tests cannot fail for root.
# See .github/workflows/ci.yml for the container command and UID registration.
# FARISTOL_CI_JOBS sets the build parallelism (default: the number of processors).
# ctest --preset dev leaves out the large-library benchmark (label "benchmark").
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
jobs=${FARISTOL_CI_JOBS:-$(nproc)}
qmllint=/usr/lib/qt6/bin/qmllint
source packaging/scripts/compiler-cache.sh
# A user with no home directory in the image gets a disposable one.
if [ ! -w "${HOME:-/nonexistent}" ]; then
    HOME=$(mktemp -d)
    export HOME
fi
cache_log=$(mktemp)
trap 'rm -f -- "$cache_log"' EXIT
faristol_enable_compiler_cache "$PWD" "$cache_log"

step() { printf '\n::group::%s\n' "$*"; }
end() { printf '::endgroup::\n'; }

step 'Check the workflows'
tools/test-check-workflows.sh
end

step 'Configure'
cmake --preset dev -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES="${FARISTOL_CACHE_CMAKE_INCLUDE:-}"
end

step 'Build'
cmake --build --preset dev --parallel "$jobs"
faristol_report_compiler_cache
end

step 'Lint the app QML'
cmake --build --preset dev --target all_qmllint
end

step 'Lint the test QML'
"$qmllint" tests/*.qml
"$qmllint" tests/bench/*.qml
end

# Configure writes .clang-format (KDE's style) to the source root.
step 'Check the C++ format'
clang-format --version
clang-format --dry-run --Werror src/*.cpp src/*.h tests/*.cpp tests/bench/*.cpp packaging/smoke/*.cpp
end

step 'Check the shell and Python tools'
shellcheck -x -P SCRIPTDIR docs/tools/design-capture/capture.sh packaging/ci/check.sh packaging/scripts/*.sh \
    packaging/macos/*.sh tools/test-check-workflows.sh tools/test-commitlint.sh
PYTHONPYCACHEPREFIX=$(mktemp -d) python3 -m py_compile docs/tools/design-capture/fixture.py \
    docs/tools/design-capture/references.py docs/tools/design-capture/resize.py \
    docs/tools/orca-check/atspi.py tools/check-workflows.py tools/paper-grain.py skills/faristol-api/scripts/faristol.py \
    tests/faristol_skill_client_test.py
end

step 'Test'
ctest --preset dev
end
