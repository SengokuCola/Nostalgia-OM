#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
app=src-tauri/target/universal-apple-darwin/release/bundle/macos/Spectra.app
exe=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$app/Contents/Info.plist")
lipo "$app/Contents/MacOS/$exe" -verify_arch arm64 x86_64
codesign --verify --deep --strict "$app"
ditto -c -k --keepParent "$app" "${1:?output zip path required}"
