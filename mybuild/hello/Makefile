# hello —— 编译型示例包
# 演示 ubuild 包的标准接口 + 交叉编译：源码在 src/，产物进 rootfs 的 /usr/bin
include ../platform/config.mk

PROJ_NAME = hello
PROJ_VER := $(shell cat VERSION)
PROJ_REL = 1
PKG_NAME = $(PROJ_NAME)-$(PROJ_VER)-$(PROJ_REL)-$(HOST_ARCH).pkg.tar.xz

default: build

configure:
	@mkdir -p build

build: configure
	$(CC) -O2 -Wall -DMYBUILD_ARCH=\"$(CPU_ARCH)\" src/hello.c -o build/hello

install: build
	rm -rf install/root
	mkdir -p install/root/usr/bin
	cp -a build/hello install/root/usr/bin/

PKG: install
	-rm -f $(PKG_NAME)
	cd install/root && tar Jcf ../../$(PKG_NAME) .

fetchSrc fetchPkg:
	@echo "[$(PROJ_NAME)] local source, no fetch needed"

crossInstall:
	mkdir -p $(CROSS_INSTALL_ROOT)/usr/bin
	cp -af install/root/usr/bin/hello $(CROSS_INSTALL_ROOT)/usr/bin/

disFetchPkg:
	rm -rf install build $(PKG_NAME)

clean:
	rm -rf build

distclean: clean

disFetchSrc disFetchAll:
	@true

.PHONY: default configure build install PKG fetchSrc fetchPkg crossInstall \
	disFetchPkg clean distclean disFetchSrc disFetchAll
