# ex-tree 🌳

A modern, high-performance, and thread-safe alternative to the standard `tree` command, written in pure C.

`ex-tree` not only visualizes your directory structure but also integrates deeply with the filesystem to provide real-time architecture detection, human-readable file sizes, and precise modification times—all powered by a lock-free, multi-threaded engine.

## ✨ Features
* **Multi-threaded I/O:** Utilizes a POSIX thread pool (`pthread`) for massive concurrent file scanning.
* **Zero-dependency Magic Parser:** Custom, lock-free 16-byte magic number parser for lightning-fast file type and architecture detection (e.g., `ELF64 x86-64`, `PE32+ (EFI)`).
* **Smart Filtering:** Utilizes `d_type` for zero-overhead directory-only (`-d`) traversal.
* **Modern UI:** Borderless, aligned columns with ANSI color support, perfectly degrading in piped outputs.
* **Cross-platform:** Supports Linux and macOS.

## 🚀 Installation

### Option 1: Build from source (all platforms)

```bash
git clone https://github.com/TATAROSE2119/ex-tree.git
cd ex-tree
make
sudo make install   # installs to /usr/local/bin
```

To uninstall:
```bash
sudo make uninstall
```

### Option 2: Debian/Ubuntu (.deb)

Clone the repository and build the Debian package using the provided script:
```bash
git clone https://github.com/TATAROSE2119/ex-tree.git
cd ex-tree
./build_deb.sh
sudo apt install ./extree_1.0-1_amd64.deb
```

### Option 3: macOS

```bash
git clone https://github.com/TATAROSE2119/ex-tree.git
cd ex-tree
make
sudo make install   # installs to /usr/local/bin
```

Or with Homebrew's GCC if preferred:
```bash
make CC=gcc-14
sudo make install
```
