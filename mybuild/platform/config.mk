SHELL := /bin/bash

ifneq ($(PLATFORM_CONFIG_INCLUDED), yes)
PLATFORM_CONFIG_INCLUDED=yes

PLATFORM_DIR=/home/wz/test/Mine/media/mybuild/platform
TOP_DIR=/home/wz/test/Mine/media/mybuild

BOARD=mr536_sz2537
PROJECT_TYPE=sz2537
include /home/wz/test/Mine/media/mybuild/platform/defconfig.mk

endif
