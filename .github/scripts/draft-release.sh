#!/usr/bin/env bash
# Makes the draft of a release from the files in this folder, and checks that GitHub then holds exactly those.
#
#   draft-release.sh <version> <release notes> <file> [<file> ...]
#
# Run again after a failure, it goes on with the draft that is there. A release that is out already is never touched.
# Needs gh with GH_TOKEN and GH_REPO. Writes the draft's id to $GITHUB_OUTPUT.
set -euo pipefail
export LC_ALL=C
version=$1 notes=$2
shift 2

# a version with a suffix (2.3.0-beta.1) is a pre-release: never offered on the stable channel
case "$version" in *-*) pre=true ;; *) pre=false ;; esac
about=(--draft --verify-tag --title "Portal Launcher $version" --notes-file "$notes" "--prerelease=$pre")

# a list, so that "there is none" and "GitHub did not answer" are not the same: the second ends this here
found=$(gh api --paginate "repos/$GH_REPO/releases?per_page=100" --jq ".[] | select(.tag_name == \"$version\") | \"\(.draft) \(.id)\"")
case "$found" in
  "") gh release create "$version" "${about[@]}" "$@" ;;
  "true "*)
    gh release upload "$version" --clobber "$@"
    gh release edit "$version" "${about[@]}"
    ;;
  *)
    echo "::error::$version is published already. Nothing was changed."
    exit 1
    ;;
esac

id=$(gh release view "$version" --json databaseId --jq .databaseId)
echo "id=$id" >> "$GITHUB_OUTPUT"

# what GitHub holds now is these files, byte for byte, and nothing else
there=$(gh api "repos/$GH_REPO/releases/$id/assets?per_page=100" --jq '.[] | "\(.digest)  \(.name)"' | sort)
here=$(sha256sum --text "$@" | sed 's/^/sha256:/' | sort)
if [ "$there" != "$here" ]; then
  echo "::error::The draft of $version does not hold the files this run made. Do not publish it."
  diff <(echo "$here") <(echo "$there") || true
  exit 1
fi
echo "The draft of $version ($id) holds the $# files this run made, and nothing else."
