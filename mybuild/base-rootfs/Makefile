# base-rootfs —— 纯文件布局型包（不编译）
# 演示 ubuild 包的标准接口：files/ 下的内容原样进入 rootfs
include ../platform/config.mk

PROJ_NAME = base-rootfs
PROJ_VER := $(shell cat VERSION)
PROJ_REL = 1
PKG_NAME = $(PROJ_NAME)-$(PROJ_VER)-$(PROJ_REL)-$(HOST_ARCH).pkg.tar.xz

default: build

configure:
	@true

build:
	@true

install:
	rm -rf install/root
	mkdir -p install/root
	cp -a files/. install/root/
	# 补齐 rootfs 标准目录骨架
	mkdir -p install/root/bin install/root/sbin install/root/etc \
		install/root/proc install/root/sys install/root/dev \
		install/root/tmp install/root/run install/root/root \
		install/root/mnt install/root/media install/root/var \
		install/root/usr/bin install/root/usr/sbin install/root/usr/lib

PKG: install
	-rm -f $(PKG_NAME)
	cd install/root && tar Jcf ../../$(PKG_NAME) .

fetchSrc fetchPkg:
	@echo "[$(PROJ_NAME)] local files, no fetch needed"

crossInstall:
	mkdir -p $(CROSS_INSTALL_ROOT)
	cp -a install/root/. $(CROSS_INSTALL_ROOT)/

disFetchPkg:
	rm -rf install $(PKG_NAME)

clean:
	@true

distclean: clean

disFetchSrc disFetchAll:
	@true

.PHONY: default configure build install PKG fetchSrc fetchPkg crossInstall \
	disFetchPkg clean distclean disFetchSrc disFetchAll
