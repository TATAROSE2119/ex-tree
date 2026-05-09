CC ?= gcc
CFLAGS = -Wall -Wextra -O2 -g -pthread
LDFLAGS = -pthread

TARGET = ex-tree
SRC = ex-tree.c
OBJ = $(SRC:.c=.o)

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

install: $(TARGET)
	@echo "Installing $(TARGET) to $(BINDIR)..."
	mkdir -p "$(BINDIR)"
	install -m 755 $(TARGET) "$(BINDIR)/$(TARGET)"
	@echo "Installation complete! Run '$(TARGET)' to use."

uninstall:
	@echo "Removing $(TARGET) from $(BINDIR)..."
	rm -f "$(BINDIR)/$(TARGET)"
	@echo "Uninstallation complete."
