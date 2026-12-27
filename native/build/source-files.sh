#!/bin/bash
# The repository's files that match the given patterns, new ones too, without the deleted. For the linters and
# formatters.
#   bash native/build/source-files.sh <git pattern>...

cd "$(dirname "$0")/../.." || exit
git ls-files -co --exclude-standard --deduplicate -- "$@" | while read -r file; do
  if [ -f "$file" ]; then
    echo "$file"
  fi
done
