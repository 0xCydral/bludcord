#!/bin/sh
# publish.sh TAG PAGE FOLDER : the files of FOLDER into the release TAG. PAGE is its text, for when nobody made it yet; without one it has to be there.
# A file that is there already stays as it is, and SHA256SUMS.txt names them all.
set -eu
tag=$1 page=$2 folder=$3
gh() { command gh "$@" -R "$GITHUB_REPOSITORY"; }
if ! gh release view "$tag" >/dev/null 2>&1; then
	[ -n "$page" ] || { echo "::error::there is no release $tag to add to"; exit 1; }
	(cd "$folder" && sha256sum -- *) > SHA256SUMS.txt
	gh release create "$tag" --title "Krew ${tag#v}" --notes-file "$page" "$folder"/* SHA256SUMS.txt
	exit
fi
there=$(gh release view "$tag" --json assets --jq '.assets[].name')
: > SHA256SUMS.txt
if echo "$there" | grep -qx SHA256SUMS.txt; then gh release download "$tag" -p SHA256SUMS.txt --clobber; fi
for file in "$folder"/*; do
	name=$(basename "$file")
	if echo "$there" | grep -qxF "$name"; then echo "$name is there already and stays"; continue; fi
	(cd "$folder" && sha256sum -- "$name") >> SHA256SUMS.txt
	gh release upload "$tag" "$file"
done
gh release upload "$tag" SHA256SUMS.txt --clobber
