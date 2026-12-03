# mybuild smboot —— RootFS 组装与固件打包
# 用法（在 mybuild 根目录执行）：
#   make -C smboot                 # 等价于 factory.bin，生成完整固件
#   make -C smboot rootfs.img      # 仅组装 RootFS 镜像
#   make -C smboot clean
include ../platform/config.mk

PWD := $(shell pwd)
TOP_BOARD := $(PWD)/board/$(BOARD)
ROOTFS_OVERLAY_BOARD := $(TOP_BOARD)/crossInstallOverlay/root

MNT_DIR := $(PWD)/mnt
MNT_ROOT := $(MNT_DIR)/root
MNT_MKUPDATE := $(MNT_DIR)/mkupdate
ROOTFS_IMAGE := $(MNT_DIR)/rootfs.img

OUTPUT_DIR := $(TOP_DIR)/output
FIRMWARE_DIR := $(OUTPUT_DIR)/firmware
PKG_RECORD_FILE := $(PWD)/packages_record.txt
IMAGE_NAME ?= $(PLATFORM_IC)_linux_$(PROJECT_TYPE)_rootfs.img

default: factory.bin

# 1. 准备依赖：编译并打包每个 DEP_PROJS，生成 packages_record.txt
prepareDep:
	PLATFORM_DIR=$(PLATFORM_DIR) SUB_PROJS="$(DEP_PROJS)" \
		BOARD=$(BOARD) PROJECT_TYPE=$(PROJECT_TYPE) ./.prepareDepProj

prepareRoot: prepareDep
	$(MAKE) assembleRoot

# 2. 组装 RootFS：调各包 crossInstall 汇集文件，再套板级 overlay
assembleRoot:
	@echo "[assemble 1/3] reset staging dirs (BOARD=$(BOARD) PROJECT_TYPE=$(PROJECT_TYPE))"
	rm -rf $(MNT_DIR)
	mkdir -p $(MNT_ROOT) $(MNT_MKUPDATE)
	mkdir -p $(MNT_ROOT)/bin $(MNT_ROOT)/sbin $(MNT_ROOT)/etc $(MNT_ROOT)/proc \
		$(MNT_ROOT)/sys $(MNT_ROOT)/dev $(MNT_ROOT)/tmp $(MNT_ROOT)/run \
		$(MNT_ROOT)/root $(MNT_ROOT)/mnt $(MNT_ROOT)/media $(MNT_ROOT)/var \
		$(MNT_ROOT)/usr/bin $(MNT_ROOT)/usr/sbin $(MNT_ROOT)/usr/lib
	@echo "[assemble 2/3] cross-install every package"
	@set -e; for prj in $(DEP_PROJS); do \
		echo "  -> cross-install $$prj"; \
		$(MAKE) -C $(TOP_DIR)/$$prj crossInstall \
			CROSS_INSTALL_ROOT=$(MNT_ROOT) \
			CROSS_INSTALL_USR=$(MNT_ROOT)/usr \
			CROSS_INSTALL_USR_LIB=$(MNT_ROOT)/usr/lib \
			CROSS_UBUILD_DIR=$(TOP_DIR); \
	done
	@echo "[assemble 3/3] apply board overlay: $(ROOTFS_OVERLAY_BOARD)"
	if [ -d "$(ROOTFS_OVERLAY_BOARD)" ]; then cp -a $(ROOTFS_OVERLAY_BOARD)/. $(MNT_ROOT)/; fi
	@echo "[strip] strip target binaries with $(STRIP)"
	-find $(MNT_ROOT) -type f -executable -exec $(STRIP) {} \; 2>/dev/null
	-cp $(PKG_RECORD_FILE) $(MNT_ROOT)/etc/packages_record.txt 2>/dev/null
	@echo "[assemble] done. rootfs tree:"
	@find $(MNT_ROOT) -maxdepth 2 | sort

# 3. 生成 ext4 RootFS 镜像（大小按实际用量 +20% +8MB 余量）
rootfs.img: prepareRoot
	@SIZE_MB=$$(du -sm $(MNT_ROOT) | cut -f1); \
	SIZE_MB=$$(( SIZE_MB * 12 / 10 + 8 )); \
	echo "[rootfs] staging size ~$${SIZE_MB}MB"; \
	dd if=/dev/zero of=$(ROOTFS_IMAGE) bs=1M count=$$SIZE_MB status=none; \
	mkfs.ext4 -F -d $(MNT_ROOT) $(ROOTFS_IMAGE) >/dev/null; \
	echo "[rootfs] generated $(ROOTFS_IMAGE)"; \
	ls -lh $(ROOTFS_IMAGE)

# 4. 出厂固件：先落 staging(mnt/mkupdate)，再归档到 output/firmware（对齐 ubuild 两段式）
factory.bin: rootfs.img
	mkdir -p $(MNT_MKUPDATE) $(FIRMWARE_DIR)
	@echo "[factory 1/2] staging image -> $(MNT_MKUPDATE)/$(IMAGE_NAME)"
	cp -a $(ROOTFS_IMAGE) $(MNT_MKUPDATE)/$(IMAGE_NAME)
	cd $(MNT_MKUPDATE) && sha256sum $(IMAGE_NAME) > SHA256SUMS
	@echo "[factory 2/2] archive -> $(FIRMWARE_DIR)/"
	cp -a $(MNT_MKUPDATE)/$(IMAGE_NAME) $(MNT_MKUPDATE)/SHA256SUMS $(FIRMWARE_DIR)/
	@echo "============================================================"
	@echo " mybuild skeleton firmware READY"
	@echo "   staging: $(MNT_MKUPDATE)/$(IMAGE_NAME)"
	@echo "   archive: $(FIRMWARE_DIR)/$(IMAGE_NAME)"
	@echo "   verify : $(FIRMWARE_DIR)/SHA256SUMS"
	@echo "   record : $(PKG_RECORD_FILE)"
	@echo "============================================================"

clean:
	rm -rf $(MNT_DIR) $(OUTPUT_DIR)

distclean: clean
	PLATFORM_DIR=$(PLATFORM_DIR) SUB_PROJS="$(DEP_PROJS)" ./.prepareDepProj clean

.PHONY: default prepareDep prepareRoot assembleRoot rootfs.img factory.bin clean distclean
