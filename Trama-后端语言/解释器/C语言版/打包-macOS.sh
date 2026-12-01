#!/bin/sh
# 构建 macOS 双击包「Trama.app」：双击后打开终端并进入交互式控制台。
# 包内只有编译好的二进制、示例与文档，不需要 Python，也没有启动脚本。
set -eu

QUI=$(cd "$(dirname "$0")" && pwd)
DESTINAZIONE="$(dirname "$QUI")/可执行程序/Trama.app"
CONTENUTI="$DESTINAZIONE/Contents"

echo "编译解释器…"
make -C "$QUI" >/dev/null

echo "准备 Trama.app…"
rm -rf "$DESTINAZIONE"
mkdir -p "$CONTENUTI/MacOS" "$CONTENUTI/Resources"
cp "$QUI/trama" "$CONTENUTI/MacOS/trama"
chmod +x "$CONTENUTI/MacOS/trama"

cp -R "$QUI/../../示例" "$CONTENUTI/Resources/esempi"
cp -R "$QUI/../../文档" "$CONTENUTI/Resources/documentazione"
cp "$QUI/README.md" "$CONTENUTI/Resources/" 2>/dev/null || true

cat > "$CONTENUTI/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>
    <string>Trama</string>
    <key>CFBundleDisplayName</key>
    <string>Trama</string>
    <key>CFBundleIdentifier</key>
    <string>org.trama.interprete</string>
    <key>CFBundleVersion</key>
    <string>0.1.0</string>
    <key>CFBundleShortVersionString</key>
    <string>0.1.0</string>
    <key>CFBundleExecutable</key>
    <string>trama</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>LSMinimumSystemVersion</key>
    <string>11.0</string>
    <key>NSHighResolutionCapable</key>
    <true/>
    <key>CFBundleDocumentTypes</key>
    <array>
        <dict>
            <key>CFBundleTypeName</key>
            <string>Programma Trama</string>
            <key>CFBundleTypeExtensions</key>
            <array>
                <string>trama</string>
            </array>
            <key>CFBundleTypeRole</key>
            <string>Viewer</string>
        </dict>
    </array>
</dict>
</plist>
PLIST

# ad-hoc 签名：本机可用，不代表可分发
codesign --force --deep --sign - "$DESTINAZIONE" >/dev/null 2>&1 || true

echo "已生成：$DESTINAZIONE"
echo "打开：open \"$DESTINAZIONE\""
echo "命令行：\"$CONTENUTI/MacOS/trama\" aiuto"
