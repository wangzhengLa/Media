# mybuild —— ubuild 最小可编译骨架（mr536）

从 ubuild 剥离出的**纯骨架**：保留 `platform`（配置+调度）和 `smboot`（组装+打包）两大骨架，
带两个示例包证明全链路可跑通，**不含任何三方库**。以 MR536（aarch64）为移植对象。

默认交叉编译器：`aarch64-linux-gnu-`（宿主机已装即可直接编译；可用环境变量覆盖）。

---

## 目录结构

```
mybuild/
├── platform/                  # 配置中心 + 构建调度（大脑）
│   ├── configure              # 生成 config.mk
│   ├── config.mk              # 当前配置（configure 生成；骨架自带可移植默认值）
│   ├── defconfig.mk           # 默认配置 + 工具链 + include 板级 mk
│   ├── Makefile               # 调度器：遍历 DEP_PROJS 递归 make
│   └── board/
│       └── mr536_sz2537.mk    # 板级配置：架构元数据 + DEP_PROJS 列表
├── smboot/                    # RootFS 组装 + 固件打包（出厂流水线）
│   ├── Makefile               # assembleRoot / rootfs.img / factory.bin
│   ├── .prepareDepProj        # 编译并打包每个依赖包
│   └── board/mr536_sz2537/crossInstallOverlay/root/   # 板级 RootFS overlay
├── base-rootfs/               # 示例包 A：纯文件布局型（不编译）
├── hello/                     # 示例包 B：编译型（交叉编译 aarch64 程序）
└── README.md
```
.prepareDepProj
用来自动批量处理一堆子组件：区分哪些要源码编译打包、哪些直接从 JFrog 拉现成预编译包、哪些直接跳过不处理，并且把每个组件的处理结果统一记录到一个清单文件里。

每个包目录必须实现标准 make 目标（对齐 ubuild 约定）：
`configure / build / install / PKG / crossInstall / fetchPkg / disFetchPkg / clean`。

---

## 快速编译（开箱即用）

```sh
cd /home/wz/test/mybuild

# 1) 配置（生成 platform/config.mk，指定板型）—— 骨架自带默认值，可跳过
cd platform && ./configure BOARD=mr536_sz2537 PROJECT_TYPE=sz2537 && cd ..

# 2) 生成完整固件（交叉编译所有包 → 组装 rootfs → 生成 ext4 镜像 → 校验）
make -C smboot
```

产物：
- `output/firmware/mr536_linux_sz2537_rootfs.img` —— ext4 RootFS 镜像
- `output/firmware/SHA256SUMS` —— 校验文件
- `smboot/packages_record.txt` —— 本次构建的包记录
- `smboot/mnt/root/` —— 组装后的 RootFS 目录树（可直接 inspect）

仅重新组装 RootFS 镜像（不重编）：
```sh
make -C smboot rootfs.img
```

单独调度某个阶段：
```sh
make -C platform build          # 只编译所有包
make -C platform crossInstall   # 只做 crossInstall（需传 CROSS_INSTALL_ROOT 等）
make -C smboot clean            # 清理组装/输出目录
make -C smboot distclean        # 连各包的 install/制品一起清
```

---

## 指定其它工具链

默认 `CROSS_COMPILE=aarch64-linux-gnu-`。编译真实 mr536 固件时指向全志工具链：

```sh
CROSS_COMPILE=/path/to/gcc-arm-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu- \
  make -C smboot
```

或在 `platform/defconfig.mk` 里改默认值。

---

## 如何加入三方库（核心扩展点）

1. 在 `mybuild/` 根下新建包目录，例如 `zlib/`，写好 `Makefile`（实现标准目标，参考 `hello/Makefile`）。
2. 在 `platform/board/mr536_sz2537.mk` 的 `DEP_PROJS` 里追加：
   ```makefile
   DEP_PROJS += zlib
   ```
   被依赖的基础库放前面（安装顺序即 `DEP_PROJS` 顺序）。
3. `make -C smboot` 会自动编译、打包并装进 RootFS。

包的 `crossInstall` 目标决定哪些文件进 RootFS（库进 `/usr/lib`，可执行进 `/usr/bin`）。

---

## 如何加入硬件启动链：device / kernel / uboot / mcu / arisc

骨架默认**只产 RootFS 镜像**，不含 bootloader、kernel、整机烧录镜像。要出可烧录的完整固件，
需把硬件启动链接进来。先搞清这些组件在真实 ubuild 里的角色（均已核实）：

| 组件 | 真实路径 | 角色 | 本地状态 |
|------|---------|------|---------|
| `device/` | `device/src/device/config/chips/mr536/configs/` | 芯片配置中心：BoardConfig.mk、kernel/uboot 的 defconfig+dts、分区表 `sys_partition.fex`、闭源二进制 `bin/bl31.bin`、开机 logo。被 kernel/uboot/smboot 共同 include（变量 `MR536_SHARED_CONFIG_DIR`） | 5.2M，**本地有完整配置** |
| `bsp/` | `bsp/src/bsp` | 板级支持包源码（kernel 编译依赖） | 本地仅 20K 壳，源码在别处 |
| `kernel-*_debug/` | [crossInstall L196-200](file:///home/wz/work_space/ubuild/kernel-mr536_sz2537_debug/Makefile#L196-L200) | kernel 包：产物装到 `host/tools/mr536_kernel/`，模块装到 `root/lib/modules` | **无源码**，只有预编译 `*.pkg.tar.xz`（52M） |
| `uboot-*_debug/` | [crossInstall L297-302](file:///home/wz/work_space/ubuild/uboot-mr536_sz2537_debug/Makefile#L297-L302) | uboot 包：产物装到 `host/tools/mr536_bootloader/` | **无源码**，只有预编译包（4.7M） |
| `mcu-*` / `arisc-*` | — | 协处理器固件 | 无源码，预编译包 |
| `Linux_Pack_Firmware/` | [pack/](file:///home/wz/work_space/ubuild/Linux_Pack_Firmware/install/root/pack) | 提供 `make-rootfs.sh` / `pack-image.sh`（整机镜像合成） | 19M，本地有 |

> 关键事实：kernel/uboot 本地**没有源码**，源码是构建时 `make fetchSrc` 从内网 git 拉的
> （`GIT_SRC_URL=git@10.10.130.200`）。所以有两种接入档位。

### 档位 1：用预编译包，出可烧录整机镜像（推荐先做）

不重新编译 kernel/uboot，直接复用 ubuild 现成的预编译产物。

**步骤 1：符号链接这些目录进 mybuild**（不拷贝，省空间、可同步上游修改）

```sh
cd /home/wz/test/mybuild
UBUILD=/home/wz/work_space/ubuild
for d in device bsp kernel-mr536_sz2537_debug uboot-mr536_sz2537_debug \
         mcu-mr536_sz2537 arisc-mr536_sz2537 Linux_Pack_Firmware; do
  ln -s "$UBUILD/$d" "$d"
done
```

**步骤 2：补全 `platform/board/mr536_sz2537.mk`**

把真实 ubuild [board/mr536_sz2537.mk](file:///home/wz/work_space/ubuild/platform/board/mr536_sz2537.mk) 里
的两类内容搬进来（替换骨架的简化版）：

- 路径变量（L18-29）：`MR536_BSP_SOURCE_DIR`、`MR536_DEVICE_DIR`、`MR536_SHARED_CONFIG_DIR`、
  `MR536_KERNEL_TOOLS_DIR` 等 —— kernel/uboot 的 Makefile 要读这些。
- `DEP_PROJS` 启动链部分（L121-131）：追加 `Linux_Pack_Firmware`、`kernel-$(BOARD)_debug`、
  `uboot-$(BOARD)_debug`、`mcu-$(BOARD)`、`arisc-$(BOARD)`。

**步骤 3：补全 `smboot/Makefile`**，对齐真实 smboot 的整机打包逻辑（参考 [smboot/Makefile L58-103](file:///home/wz/work_space/ubuild/smboot/Makefile#L58-L103)）：

- `assembleRoot` 的 crossInstall 循环里加上 `CROSS_INSTALL_HOST=$(MNT_HOST)`，让 kernel/uboot
  的 boot 文件汇集到 `smboot/mnt/host/tools/`。
- 新增 `startpackag` 目标，在 `rootfs.img` 之后调 `$(PACK_RUNTIME_DIR)/pack-image.sh` 合成整机镜像
  （`PACK_RUNTIME_DIR=$(MNT_HOST)/tools/pack`，由 Linux_Pack_Firmware 的 crossInstall 填充）。
- `factory.bin` 依赖 `startpackag`。

**结果**：`make -C smboot` → 出 `smboot/mnt/mkupdate/mr536_linux_sz2537_uart0.img`（可直接烧录），
kernel/uboot 用的是预编译版本。

> ⚠️ 档位 1 的步骤基于真实 ubuild 逻辑整理，**未在 mybuild 实测**；接入后请跑一次
> `make -C smboot clean && make -C smboot` 验证。若 pack-image.sh 报缺文件，对照
> `device/.../configs/default/image.cfg` 检查 host/tools 下是否齐全。

### 档位 2：从源码编译 kernel/uboot

前提：能访问内网 git 拉取 kernel/uboot/bsp 源码（`GIT_SRC_URL`）。

1. 在 mybuild 对应包目录执行 `make fetchSrc` 拉源码（真实包的 Makefile 已实现该目标）。
2. 照搬真实 ubuild 的包 Makefile（已实现 `fetchSrc → build → install → crossInstall` 全流程）。
3. 后续同档位 1 的步骤 3。

> 本地当前无源码，档位 2 需先解决源码来源。

---

## 与真实 ubuild 的对应关系

| mybuild 骨架 | 真实 ubuild | 说明 |
|---|---|---|
| `platform/` | `platform/` | 完全同构：configure / config.mk / defconfig.mk / board/*.mk / Makefile |
| `smboot/` | `smboot/` | 同构；骨架去掉了板级镜像打包（Allwinner pack 工具链），只产出 rootfs.img |
| `base-rootfs` / `hello` | 上百个业务包 | 包接口完全一致，可直接照搬 ubuild 的包 Makefile |
| — | `device/` `bsp/` `kernel` `uboot` `mcu` `arisc` | 启动链与芯片配置未纳入骨架，接入方法见上方「如何加入硬件启动链」章节 |

> 骨架的 `smboot` 默认只生成 RootFS 镜像。要出可烧录的整机镜像，按上方章节接入
> `device` + `kernel` + `uboot` + `Linux_Pack_Firmware` 并补全 `smboot` 的整机打包逻辑即可。
