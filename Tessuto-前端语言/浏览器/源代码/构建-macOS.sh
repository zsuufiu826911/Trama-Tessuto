#!/bin/bash
# 构建 Trama 专用浏览器（macOS / Swift + WebKit）。
# 用法：./构建-macOS.sh
set -e
cd "$(dirname "$0")"
OUT="../可执行程序"
APP="$OUT/Trama浏览器.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" .build/modulecache
cp Info.plist "$APP/Contents/Info.plist"
swiftc -O -module-cache-path "$(pwd)/.build/modulecache" TramaBrowser.swift \
    -o "$APP/Contents/MacOS/TramaBrowser" -framework Cocoa -framework WebKit
chmod +x "$APP/Contents/MacOS/TramaBrowser"
echo "已生成：$(cd "$OUT" && pwd)/Trama浏览器.app"
