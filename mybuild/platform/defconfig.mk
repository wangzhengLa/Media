# mybuild 默认配置 —— 被 platform/config.mk include
# 板级差异在 platform/board/$(BOARD).mk 中定义

BOARD ?= mr536_sz2537
PROJECT_TYPE ?= sz2537

BUILD_ARCH ?= x86_64
HOST_ARCH ?= armv8
CPU_ARCH ?= aarch64

# 编译并行度
BUILD_CPU_NUM := $(shell cat /proc/cpuinfo 2>/dev/null | grep -c processor)

# ---- 交叉编译器 ----
# 默认使用宿主机上的 aarch64 工具链（匹配 mr536 的 aarch64）。
# 可通过环境变量覆盖，例如：
#   CROSS_COMPILE=/path/to/gcc-arm-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu- make ...
CROSS_COMPILE ?= aarch64-linux-gnu-

CC      := $(CROSS_COMPILE)gcc
CXX     := $(CROSS_COMPILE)g++
AR      := $(CROSS_COMPILE)ar
RANLIB  := $(CROSS_COMPILE)ranlib
NM      := $(CROSS_COMPILE)nm
STRIP   := $(CROSS_COMPILE)strip

COMMON_CONFIG_ENV ?= CC=$(CC) CXX=$(CXX) AR=$(AR) RANLIB=$(RANLIB) NM=$(NM) STRIP=$(STRIP)
COMMON_CONFIG_PARAM ?= --host=$(CPU_ARCH)-linux --build=$(BUILD_ARCH)-pc-linux-gnu

# 制品下载模板（骨架包不依赖网络，保留以便后续接入三方库时复用）
define fetchPkgTemplate
	@if [ ! -f $(1) ]; then \
		echo "[fetchPkg] $(1) 不存在，且未配置下载源（骨架模式），跳过"; \
	else \
		echo "[fetchPkg] $(1) 已存在，跳过下载"; \
	fi
endef

# 引入板级配置（定义 DEP_PROJS 等）
include $(PLATFORM_DIR)/board/$(BOARD).mk
