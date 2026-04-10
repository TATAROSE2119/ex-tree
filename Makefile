# 指定编译器和选项
CC = gcc
CFLAGS = -Wall -Wextra -O2 -g -pthread
LDFLAGS = -pthread

# 源文件和目标
TARGET = ex-tree
SRC = ex-tree.c
OBJ = $(SRC:.c=.o)

# 安装路径前缀，标准约定是 /usr/local
PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin

.PHONY: all clean install uninstall

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJ) $(TARGET)

# 安装规则：将可执行文件复制到 /usr/local/bin 并重命名为 extree
install: $(TARGET)
	@echo "Installing extree to $(BINDIR)..."
	mkdir -p $(BINDIR)
	install -m 755 $(TARGET) $(BINDIR)/extree
	@echo "Installation complete! You can now use the 'extree' command."

# 卸载规则：从系统中移除 extree
uninstall:
	@echo "Removing extree from $(BINDIR)..."
	rm -f $(BINDIR)/extree
	@echo "Uninstallation complete."