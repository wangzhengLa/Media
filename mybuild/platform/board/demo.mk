# MR536/SZ2537 complete ubuild firmware integration.
# ====================================================================
# 1. 架构定义
# ====================================================================
FP_FLAG = hardfp
HOST_ARCH  = armv8
BUILD_ARCH = x86_64

# Component-specific target architectures
CPU_ARCH = aarch64
MR536_BOOTLOADER_ARCH = arm
MR536_BOOTLOADER_FP_FLAG = softfp
MR536_KERNEL_ARCH = arm64

# --------------------------------------------------------------------
# 2. Board & Platform Configurations
# --------------------------------------------------------------------
MR536_PLATFORM_IC = $(firstword $(subst _, ,$(BOARD)))
MR536_PLATFORM_BOARD = $(PROJECT_TYPE)
MR536_BSP_SOURCE_DIR = $(TOP_DIR)/bsp/src/bsp
MR536_DEVICE_DIR= $(TOP_DIR)/device
MR536_DEVICE_SOURCE_DIR = $(TOP_DIR)/device/src/device
MR536_CHIP_CONFIG_DIR = $(MR536_DEVICE_SOURCE_DIR)/config/chips/$(MR536_PLATFORM_IC)
MR536_SHARED_CONFIG_DIR = $(MR536_CHIP_CONFIG_DIR)/configs
MR536_KERNEL_TOOLS_DIR = $(TOP_DIR)/$(MR536_KERNEL_PROJ)/tools
MR536_UBOOT_TOOLS_DIR = $(TOP_DIR)/$(MR536_BOOTLOADER_PROJ)/tools
MR536_KERNEL_BUILD_SCRIPT = $(MR536_KERNEL_TOOLS_DIR)/build-kernel.sh
MR536_KERNEL_UBUILD_SCRIPT = $(MR536_KERNEL_TOOLS_DIR)/build-kernel-package.sh
MR536_UBOOT_UBUILD_SCRIPT = $(MR536_UBOOT_TOOLS_DIR)/build-uboot-package.sh

# --------------------------------------------------------------------
# 3. Components & Toolchain Configurations
# --------------------------------------------------------------------
# --- A. Bootloader (32-bit ARM / ARMv7) ---
MR536_BOOTLOADER_PROJ           = uboot-$(BOARD)_debug
MR536_BOOTLOADER_TOOLCHAIN_PROJ = gcc-linaro-arm-linux-gnueabi
MR536_BOOTLOADER_TOOLCHAIN_DIR  = $(TOP_DIR)/$(MR536_BOOTLOADER_TOOLCHAIN_PROJ)/install/gcc-linaro-arm-linux-gnueabi
MR536_BOOTLOADER_CROSS_COMPILE  = $(MR536_BOOTLOADER_TOOLCHAIN_DIR)/bin/arm-linux-gnueabi-

# --- B. Kernel (64-bit arm64 Linux) ---
MR536_KERNEL_PROJ               = kernel-$(BOARD)_debug
MR536_KERNEL_TOOLCHAIN_PROJ     = gcc-arm-aarch64-none-linux-gnu
MR536_KERNEL_TOOLCHAIN_DIR      = $(TOP_DIR)/$(MR536_KERNEL_TOOLCHAIN_PROJ)/install/gcc-arm-aarch64-none-linux-gnu
MR536_KERNEL_CROSS_COMPILE      = $(MR536_KERNEL_TOOLCHAIN_DIR)/bin/aarch64-none-linux-gnu-

# --- C. RootFS User-space (64-bit AArch64 OpenWrt) ---
MR536_ROOTFS_TOOLCHAIN_PROJ     = gcc-aarch64-openwrt-linux-gnu
MR536_ROOTFS_TOOLCHAIN_DIR      = $(TOP_DIR)/$(MR536_ROOTFS_TOOLCHAIN_PROJ)/install/gcc-aarch64-openwrt-linux-gnu
MR536_ROOTFS_CROSS_COMPILE      = $(MR536_ROOTFS_TOOLCHAIN_DIR)/bin/aarch64-openwrt-linux-gnu-
export STAGING_DIR := $(MR536_ROOTFS_TOOLCHAIN_DIR)

MR536_MCU_PROJ = mcu-$(BOARD)
MR536_ARISC_PROJ = arisc-$(BOARD)
KERNEL_PROJ =  $(MR536_KERNEL_PROJ)
UBOOT_PROJ =  $(MR536_BOOTLOADER_PROJ)

# --------------------------------------------------------------------
# 4. Cross-Compilation Environment & Toolchain Configurations
# --------------------------------------------------------------------
CONFIG_BUILD = $(BUILD_ARCH)-pc-linux-gnu

# --- A. Bootloader Build Environment (ARMv7 32-bit GCC 7.2) ---
BOOTLOADER_HOST                = arm-linux-gnueabi
BOOTLOADER_ENV                 = CC=$(MR536_BOOTLOADER_CROSS_COMPILE)gcc \
                                  CXX=$(MR536_BOOTLOADER_CROSS_COMPILE)g++ \
                                  AR=$(MR536_BOOTLOADER_CROSS_COMPILE)ar \
                                  RANLIB=$(MR536_BOOTLOADER_CROSS_COMPILE)ranlib \
                                  NM=$(MR536_BOOTLOADER_CROSS_COMPILE)nm \
                                  STRIP=$(MR536_BOOTLOADER_CROSS_COMPILE)strip \
                                  CROSS_COMPILE=$(MR536_BOOTLOADER_CROSS_COMPILE)
BOOTLOADER_PARAM               = --host=$(BOOTLOADER_HOST) --build=$(CONFIG_BUILD)

# --- B. Kernel Build Environment (AArch64 64-bit GCC 10.3) ---
KERNEL_HOST                    = aarch64-none-linux-gnu
KERNEL_ENV                     = CC=$(MR536_KERNEL_CROSS_COMPILE)gcc \
                                  CXX=$(MR536_KERNEL_CROSS_COMPILE)g++ \
                                  AR=$(MR536_KERNEL_CROSS_COMPILE)ar \
                                  RANLIB=$(MR536_KERNEL_CROSS_COMPILE)ranlib \
                                  NM=$(MR536_KERNEL_CROSS_COMPILE)nm \
                                  STRIP=$(MR536_KERNEL_CROSS_COMPILE)strip
KERNEL_PARAM                   = --host=$(KERNEL_HOST) --build=$(CONFIG_BUILD)

# --- C. RootFS User-space Build Environment (OpenWrt AArch64 GCC 13.2) ---
ROOTFS_HOST                    = aarch64-openwrt-linux-gnu

TARGET_CFLAGS                  := -O2 -pipe
TARGET_CXXFLAGS                := $(TARGET_CFLAGS)
TARGET_LDFLAGS                 := -Wl,--hash-style=both \
                                  -Wl,--enable-new-dtags \
                                  -Wl,-O1 \
                                  -Wl,-z,relro \
                                  -Wl,-z,now

export TARGET_PIE_CFLAGS       := -fPIE
export TARGET_PIE_LDFLAGS      := -pie

ROOTFS_ENV                     = CC=$(MR536_ROOTFS_CROSS_COMPILE)gcc \
                                  CXX=$(MR536_ROOTFS_CROSS_COMPILE)g++ \
                                  CFLAGS="$(TARGET_CFLAGS)" \
                                  CXXFLAGS="$(TARGET_CXXFLAGS)" \
                                  LDFLAGS="$(TARGET_LDFLAGS)" \
                                  AR=$(MR536_ROOTFS_CROSS_COMPILE)ar \
                                  RANLIB=$(MR536_ROOTFS_CROSS_COMPILE)ranlib \
                                  NM=$(MR536_ROOTFS_CROSS_COMPILE)nm \
                                  STRIP=$(MR536_ROOTFS_CROSS_COMPILE)strip
ROOTFS_PARAM                   = --host=$(ROOTFS_HOST) --build=$(CONFIG_BUILD)

# --- D. Common Configurations (Defaults to RootFS User-space) ---
CROSS_TOOL_DIR = $(MR536_ROOTFS_TOOLCHAIN_DIR)
CROSS_COMPILE                  = $(MR536_ROOTFS_CROSS_COMPILE)
CROSS_SYS_DIR  = $(CROSS_TOOL_DIR)

CONFIG_HOST                    = $(ROOTFS_HOST)
COMMON_CONFIG_ENV              = $(ROOTFS_ENV)
COMMON_CONFIG_PARAM            = $(ROOTFS_PARAM)

COMMON_CFLAGS := $(TARGET_CFLAGS) -Os -fPIC -ffunction-sections -fdata-sections
COMMON_LDFLAGS := $(TARGET_LDFLAGS)  -Wl,--as-needed -Wl,--gc-sections


DEP_PROJS += $(MR536_KERNEL_TOOLCHAIN_PROJ)
DEP_PROJS += $(MR536_ROOTFS_TOOLCHAIN_PROJ)
DEP_PROJS += $(MR536_BOOTLOADER_TOOLCHAIN_PROJ)

DEP_PROJS += skeleton_rootfs
DEP_PROJS += Linux_Pack_Firmware
DEP_PROJS += $(MR536_KERNEL_PROJ)
DEP_PROJS += wifi_driver
DEP_PROJS += $(MR536_BOOTLOADER_PROJ)
DEP_PROJS += $(MR536_MCU_PROJ)
DEP_PROJS += $(MR536_ARISC_PROJ)

DEP_PROJS += zlib
DEP_PROJS += openssl
DEP_PROJS += busybox
DEP_PROJS += adbd

# bluez
DEP_PROJS += readline
DEP_PROJS += ncurses
DEP_PROJS += libffi
DEP_PROJS += glib
DEP_PROJS += expat
DEP_PROJS += dbus
DEP_PROJS += bluez

DEP_PROJS += libnl
DEP_PROJS += iw
DEP_PROJS += wpa_supplicant
DEP_PROJS += openssh
DEP_PROJS += libmad
DEP_PROJS += libid3tag
DEP_PROJS += madplay
DEP_PROJS += tinyxml2
DEP_PROJS += Fast-CDR
DEP_PROJS += foonathan_memory_vendor
DEP_PROJS += asio
DEP_PROJS += boost
DEP_PROJS += Fast-DDS
DEP_PROJS += libpng
DEP_PROJS += opencv
DEP_PROJS += curl
DEP_PROJS += hostapd
DEP_PROJS += iperf
DEP_PROJS += util-linux
DEP_PROJS += e2fsprogs
DEP_PROJS += wireless_tools
DEP_PROJS += yaml-cpp
DEP_PROJS += jansson
DEP_PROJS += jshon
DEP_PROJS += json
DEP_PROJS += libuv

DEP_PROJS += zlog
DEP_PROJS += json-c
DEP_PROJS += libubox
DEP_PROJS += ubus
DEP_PROJS += cJSON
DEP_PROJS += mongoose
DEP_PROJS += alsa-lib
DEP_PROJS += aactd-lib
DEP_PROJS += alsa-plugins-aw
DEP_PROJS += alsa-utils
DEP_PROJS += libbacktrace
DEP_PROJS += SDL
DEP_PROJS += ffmpeg
# live555 与 rtspserver(xop) 是两套独立依赖，各有自己的 CMake 开关，默认都关闭：
#   DEP_PROJS += live555      <- -DENABLE_LIVE555=ON
#   DEP_PROJS += rtspserver   <- -DENABLE_RTSP_SERVER=ON
# 启用哪套就取消对应一行注释并传对应的 -D（两者互斥，不可同时开启）。
# DEP_PROJS += live555

DEP_PROJS += libjpeg-turbo
DEP_PROJS += ai-sdk
DEP_PROJS += libyuv
DEP_PROJS += libcedarc
DEP_PROJS += libAWIspApi
DEP_PROJS += libwebsockets
# DEP_PROJS += rtspserver
DEP_PROJS += speexdsp
DEP_PROJS += webrtc-audio-processing
DEP_PROJS += ump
DEP_PROJS += audio
DEP_PROJS += libpeer
DEP_PROJS += sys_monitor
DEP_PROJS += webrtc
DEP_PROJS += video
DEP_PROJS += camerademo
DEP_PROJS += libawion
DEP_PROJS += g2d-sample
DEP_PROJS += rpmsg
DEP_PROJS += ota
DEP_PROJS += track
DEP_PROJS += wireless


DEP_PROJS += heaptrack