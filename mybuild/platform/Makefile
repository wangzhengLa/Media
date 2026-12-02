# mybuild platform 调度器
# 用法（在 mybuild 根目录执行）：
#   make -C platform build        # 编译所有 DEP_PROJS
#   make -C platform crossInstall # 把所有包装到当前 rootfs（需 CROSS_INSTALL_ROOT 等变量）
#   make -C platform clean
include config.mk

default:
	@echo "mybuild platform: BOARD=$(BOARD) PROJECT_TYPE=$(PROJECT_TYPE)"
	@echo "DEP_PROJS = $(DEP_PROJS)"

# 对 DEP_PROJS 中的每个包递归执行同名目标
configure build install crossInstall clean distclean disFetchPkg disFetchSrc fetchPkg PKG:
	@for prj in $(DEP_PROJS); do \
		echo "==> [platform] $(MAKE) $@ -C $$prj"; \
		$(MAKE) $@ -C ../$$prj || exit 1; \
	done

.PHONY: default configure build install crossInstall clean distclean disFetchPkg disFetchSrc fetchPkg PKG
