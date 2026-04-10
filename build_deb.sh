#!/bin/bash

# 开启严格模式
set -e

# --- 配置区 ---
PKG_NAME="extree"
VERSION="1.0"
REVISION="1"
ARCH="amd64" # 跨架构打包时可修改
MAINTAINER="Your Name <your.email@example.com>"
DIR_NAME="${PKG_NAME}_${VERSION}-${REVISION}_${ARCH}"

echo "🚀 [1/6] 开始编译项目..."
make clean
make

echo "📁 [2/6] 创建打包目录结构..."
mkdir -p ${DIR_NAME}/usr/bin
mkdir -p ${DIR_NAME}/usr/share/man/man1
mkdir -p ${DIR_NAME}/DEBIAN

echo "📦 [3/6] 拷贝可执行文件..."
cp ex-tree ${DIR_NAME}/usr/bin/${PKG_NAME}

echo "📖 [4/6] 编写并生成 Man Page 手册页..."
# 使用 groff 标记语言编写标准 Linux 手册
cat <<'EOF' > extree.1
.TH EXTREE 1 "April 2024" "Version 1.0" "User Commands"
.SH NAME
extree \- High-performance threaded directory tree viewer
.SH SYNOPSIS
.B extree
[\-a] [\-d] [\-L \fIlevel\fR] [\fIdirectory\fR]
.SH DESCRIPTION
.B extree
is a modern, fast, and thread-safe alternative to the standard tree command. 
It features multi-threaded I/O operations for massive directories and uses a 
custom, lock-free 16-byte magic number parser for extreme performance. 
It automatically formats output into aligned columns including permissions, 
human-readable sizes, last modification times, and exact file architecture types.
.SH OPTIONS
.TP
.B \-a
Show hidden files and directories (those starting with a dot).
.TP
.B \-d
List directories only. This heavily optimizes I/O by utilizing d_type.
.TP
.B \-L \fIlevel\fR
Max display depth of the directory tree.
.SH AUTHOR
Written by Your Name.
.SH SEE ALSO
.BR tree (1),
.BR ls (1),
.BR file (1)
EOF

echo "🗜️ [5/6] 压缩并安装 Man Page..."
# Linux 规范要求 man page 必须是以 .gz 结尾的压缩包，并最高级别压缩 (-9)
gzip -9c extree.1 > ${DIR_NAME}/usr/share/man/man1/${PKG_NAME}.1.gz
rm extree.1 # 清理临时文本文件

echo "📝 [6/6] 生成 DEBIAN/control 文件并打包..."
cat <<EOF > ${DIR_NAME}/DEBIAN/control
Package: ${PKG_NAME}
Version: ${VERSION}-${REVISION}
Section: utils
Priority: optional
Architecture: ${ARCH}
Maintainer: ${MAINTAINER}
Description: High-performance threaded directory tree viewer
 extree is a modern, fast, and thread-safe alternative to the standard 
 tree command. It features multi-threaded I/O operations for massive 
 directories and custom magic byte parsing.
EOF

dpkg-deb --build ${DIR_NAME}

echo "🧹 正在清理临时构建目录..."
rm -rf ${DIR_NAME}

echo "✅ 打包完成！成功生成: ${DIR_NAME}.deb"
echo "👉 安装命令: sudo apt install ./${DIR_NAME}.deb"