#!/bin/bash
# The linters of what is not TypeScript: ShellCheck, Ruff (ruff.toml) and clang-tidy (.clang-tidy). `npm run lint` runs it.
# Of the native code, clang-tidy reads the C: the C++ and Objective-C need Adobe's or LLVM's headers.
#   bash reflashed/build/lint.sh

set -eo pipefail
cd "$(dirname "$0")/../.."

git ls-files '*.sh' | xargs shellcheck
ruff check --quiet
git ls-files 'reflashed/plat/*.c' 'reflashed/rt/*.c' | xargs -P"$(nproc)" -n4 sh -c '
  report=$(clang-tidy-18 --quiet "$@" -- --target=wasm32 -msimd128 -mbulk-memory -mexception-handling -ffreestanding 2>&1) ||
    { echo "$report"; exit 1; }' lint
