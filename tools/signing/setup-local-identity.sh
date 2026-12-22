#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Run ONCE per Mac: creates the self-signed code signing identity
# "TMT Utilities Local Signing" in the login keychain. CMake signs every build with it
# (instead of ad-hoc), so macOS keeps Screen Recording / Accessibility grants across
# rebuilds and updates: TCC then identifies the app by bundle id + this certificate,
# not by the per-build code hash.
#
# Local/internal use only. A public release needs Developer ID + notarization.
# Uses only the system /usr/bin/openssl (LibreSSL) and `security`; nothing is downloaded.
set -euo pipefail

NAME="TMT Utilities Local Signing"
KEYCHAIN="$HOME/Library/Keychains/login.keychain-db"

if security find-identity -v -p codesigning "$KEYCHAIN" | grep -q "\"$NAME\""; then
    echo "Identity \"$NAME\" already present — nothing to do."
    exit 0
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

cat >"$TMP/cert.cfg" <<EOF
[req]
distinguished_name = dn
prompt = no
x509_extensions = ext
[dn]
CN = $NAME
O = TMT Electronic
[ext]
basicConstraints = critical, CA:false
keyUsage = critical, digitalSignature
extendedKeyUsage = critical, codeSigning
EOF

# /usr/bin/openssl (LibreSSL): a .p12 from OpenSSL 3 (Homebrew) uses algorithms `security` cannot read.
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 3650 -config "$TMP/cert.cfg" \
    -keyout "$TMP/key.pem" -out "$TMP/cert.pem" 2>/dev/null
/usr/bin/openssl pkcs12 -export -name "$NAME" -inkey "$TMP/key.pem" -in "$TMP/cert.pem" \
    -out "$TMP/id.p12" -passout pass:tmt-local

security import "$TMP/id.p12" -k "$KEYCHAIN" -P tmt-local -T /usr/bin/codesign >/dev/null
echo "Added \"$NAME\" to the login keychain."

# Trust it for code signing: macOS asks for the login password once.
echo "macOS will ask for your password once to trust the certificate for code signing…"
security add-trusted-cert -r trustRoot -p codeSign -k "$KEYCHAIN" "$TMP/cert.pem"

echo "Done. Re-run cmake (so it picks the identity up), rebuild, then grant permissions one last time."
