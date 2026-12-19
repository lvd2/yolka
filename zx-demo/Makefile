# make       -- yolka.tap
# make clean

FW := ../mcu/src/effects

all: yolka.tap

yolka.tap: $(wildcard src/*) $(FW)/xmas_song.pt3
	mkdir -p build
	cd src && sjasmplus --nologo --msg=war --fullpath --sym=../build/yolka.sym --lst=../build/yolka.lst main.asm

clean:
	rm -rf build yolka.tap

.DELETE_ON_ERROR:

.PHONY: all clean
