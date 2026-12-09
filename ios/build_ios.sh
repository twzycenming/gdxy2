#!/usr/bin/env bash
# =============================================================================
#  build_ios.sh —— 在 macOS 上把 gdxy2 编成「未签名 ipa」
#
#  用法：
#     chmod +x ios/build_ios.sh
#     ./ios/build_ios.sh              # Release、arm64
#     CONFIG=Debug ./ios/build_ios.sh # 调试版
#
#  产物：ios/gdxy2_unsigned.ipa
#        签名请自己用爱思助手 / AltStore / Sideloadly 处理，本脚本不做签名。
#
#  首次运行会从 GitHub 拉 SDL2 / SDL2_ttf / SDL2_mixer / freetype / zlib 源码，
#  国内网络慢可以先把仓库 clone 到本地，再用环境变量指过去：
#     export FETCHCONTENT_SOURCE_DIR_SDL2=/path/to/SDL
#     export FETCHCONTENT_SOURCE_DIR_FREETYPE=/path/to/freetype
#     ... 对应 zlib / sdl2ttf / sdl2mixer
# =============================================================================
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
BUILD="$HERE/build-ios"
CONFIG="${CONFIG:-Release}"
ARCH="${ARCH:-arm64}"
OUT_IPA="$HERE/gdxy2_unsigned.ipa"

echo "==> 环境检查"
command -v cmake >/dev/null 2>&1 || { echo "缺 cmake：brew install cmake"; exit 1; }
xcodebuild -version >/dev/null 2>&1 || { echo "缺 Xcode 命令行工具：xcode-select --install"; exit 1; }
echo "    cmake : $(cmake --version | head -1)"
echo "    xcode : $(xcodebuild -version | head -1)"

echo "==> CMake 配置（iOS / $ARCH / $CONFIG）"
cmake -S "$HERE" -B "$BUILD" -G Xcode \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_ARCHITECTURES="$ARCH" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
    -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO

echo "==> 编译"
cmake --build "$BUILD" --config "$CONFIG" -- -sdk iphoneos -quiet

APP="$BUILD/$CONFIG-iphoneos/gdxy2.app"
if [ ! -d "$APP" ]; then
    echo "!! 没找到 $APP"
    ls -la "$BUILD" || true
    exit 1
fi
echo "    app : $APP"

echo "==> 检查资源路径里的非 ASCII 文件名"
# 抄 GGELUA build/ios/build.lua:写资源 的做法：它遇到中文路径直接 error('路径中包含了中文')。
# iOS 侧走的是 NSFileManager / zip，非 ASCII 名容易变成 %E4%B8%AD 之类，
# 侧载后读不到。这里只警告不中断，因为工程里有 path_alias 的 _uXXXX 别名兜底。
BAD_CN=$(find "$ROOT/assets" -print 2>/dev/null | perl -ne 'print if /[^\x00-\x7F]/' | head -40 || true)
if [ -n "$BAD_CN" ]; then
    CN_COUNT=$(find "$ROOT/assets" -print 2>/dev/null | perl -ne 'print if /[^\x00-\x7F]/' | wc -l | tr -d ' ')
    echo "    警告：$CN_COUNT 个路径含非 ASCII 字符（只列前 40 个）："
    echo "$BAD_CN" | sed 's/^/      /'
    echo "    这些文件在 iOS 上可能读不到，建议改成 hash / 拼音名"
else
    echo "    OK：全部是 ASCII 路径"
fi

echo "==> 塞资源（assets 约 2GB，慢慢等）"
rm -rf "$APP/assets"
mkdir -p "$APP/assets"
# 用 ditto 而不是 cp -R：几十万个文件时快得多，且保留中文文件名的 UTF-8 规范化
ditto "$ROOT/assets" "$APP/assets"

echo "==> 打未签名 ipa"
STAGE="$HERE/ipa"
rm -rf "$STAGE"
mkdir -p "$STAGE/Payload"
ditto "$APP" "$STAGE/Payload/gdxy2.app"
# 清掉任何残留签名痕迹（否则侧载工具可能判签名损坏）
rm -rf "$STAGE/Payload/gdxy2.app/_CodeSignature" \
       "$STAGE/Payload/gdxy2.app/embedded.mobileprovision"

rm -f "$OUT_IPA"
if command -v ditto >/dev/null 2>&1; then
    # ditto 打 zip 对中文文件名 / 资源分叉更安全
    ditto -c -k --sequesterRsrc --keepParent "$STAGE/Payload" "$OUT_IPA"
else
    (cd "$STAGE" && zip -qry "$OUT_IPA" Payload)
fi

echo
echo "==> 完成"
ls -lh "$OUT_IPA"
echo "    下一步：把 ipa 拷到 Windows，用爱思助手「导入 ipa → 自签安装」"
echo "    注意：免费证书 7 天过期，重签时不要重新打包，直接对同一个 ipa 重签即可。"