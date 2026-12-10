#!/usr/bin/env bash
# Package the browser extensions and, on tagged builds, publish them through
# channels that browsers update automatically:
#   - Firefox: signed by Mozilla as an unlisted add-on, updated from
#     updates.json on the Linkamp GitHub Pages site (AMO_JWT_ISSUER/SECRET).
#   - Chrome: uploaded to the Chrome Web Store (CWS_* secrets).
# Without the secrets the unsigned packages are still built as before.
set -euo pipefail

pages="https://figarocool.github.io/linkamp"
releases="https://github.com/figarocool/linkamp/releases/download"
is_tag=0
[[ "${GITHUB_REF:-}" == refs/tags/* ]] && is_tag=1

mkdir -p release ext-site/extensions/firefox
(cd chrome-extension && zip -qr ../release/linkamp-chrome-extension.zip . -x README.md)

firefox_version=$(jq -r .version firefox-extension/manifest.json)
published_json=$(curl -fsSL "$pages/extensions/firefox/updates.json" 2>/dev/null || true)
published_version=""
published_link=""
if [ -n "$published_json" ]; then
  published_version=$(jq -r '.addons[].updates[-1].version // empty' <<<"$published_json")
  published_link=$(jq -r '.addons[].updates[-1].update_link // empty' <<<"$published_json")
fi

if [ -n "$published_link" ] && [ "$published_version" = "$firefox_version" ]; then
  # This version is already signed: ship the signed file again.
  echo "Firefox extension $firefox_version already signed, reusing it"
  curl -fsSL "$published_link" -o release/linkamp-firefox-extension.xpi
  printf '%s\n' "$published_json" > ext-site/extensions/firefox/updates.json
elif [ "$is_tag" = 1 ] && [ -n "${AMO_JWT_ISSUER:-}" ] && [ -n "${AMO_JWT_SECRET:-}" ]; then
  echo "Signing Firefox extension $firefox_version (unlisted)"
  npx --yes web-ext@8 sign --channel=unlisted \
    --source-dir firefox-extension --artifacts-dir signed-firefox \
    --ignore-files README.md linkamp-firefox-extension.xpi \
    --api-key "$AMO_JWT_ISSUER" --api-secret "$AMO_JWT_SECRET"
  signed=$(find signed-firefox -name '*.xpi' | head -n 1)
  [ -n "$signed" ] || { echo "web-ext sign produced no .xpi"; exit 1; }
  cp "$signed" release/linkamp-firefox-extension.xpi
  cp "$signed" "release/linkamp-firefox-extension-$firefox_version.xpi"
  addon_id=$(jq -r .browser_specific_settings.gecko.id firefox-extension/manifest.json)
  jq -n --arg id "$addon_id" --arg version "$firefox_version" \
    --arg link "$releases/$GITHUB_REF_NAME/linkamp-firefox-extension-$firefox_version.xpi" \
    '{addons: {($id): {updates: [{version: $version, update_link: $link}]}}}' \
    > ext-site/extensions/firefox/updates.json
else
  echo "::warning::Firefox extension not signed (no AMO secrets or not a tag); it will not auto-update"
  (cd firefox-extension && zip -qr ../release/linkamp-firefox-extension.xpi . \
    -x README.md -x linkamp-firefox-extension.xpi)
  # Keep serving whatever update manifest is already published.
  [ -z "$published_json" ] || printf '%s\n' "$published_json" > ext-site/extensions/firefox/updates.json
fi

if [ "$is_tag" = 1 ] && [ -n "${CWS_CLIENT_ID:-}" ] && [ -n "${CWS_CLIENT_SECRET:-}" ] \
   && [ -n "${CWS_REFRESH_TOKEN:-}" ] && [ -n "${CWS_EXTENSION_ID:-}" ]; then
  chrome_version=$(jq -r .version chrome-extension/manifest.json)
  previous_tag=$(git describe --tags --abbrev=0 "${GITHUB_SHA}^" 2>/dev/null || true)
  previous_version=""
  [ -z "$previous_tag" ] || previous_version=$(git show "$previous_tag:chrome-extension/manifest.json" | jq -r .version)
  if [ "$chrome_version" != "$previous_version" ]; then
    echo "Uploading Chrome extension $chrome_version to the Chrome Web Store"
    npx --yes chrome-webstore-upload-cli@3 upload --auto-publish \
      --source release/linkamp-chrome-extension.zip \
      --extension-id "$CWS_EXTENSION_ID" --client-id "$CWS_CLIENT_ID" \
      --client-secret "$CWS_CLIENT_SECRET" --refresh-token "$CWS_REFRESH_TOKEN"
  else
    echo "Chrome extension version $chrome_version unchanged since $previous_tag, not uploading"
  fi
fi
