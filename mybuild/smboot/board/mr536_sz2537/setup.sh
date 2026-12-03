#!/bin/bash

# Source this file from the ubuild shell:
#   source smboot/board/mr536_sz2537/setup.sh

MR_BOARD_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
TOP_DIR=$(cd "${MR_BOARD_DIR}/../../.." && pwd)
PLATFORM_CONFIG_FILE=${TOP_DIR}/platform/config.mk

function _mr536_read_platform_value()
{
    local key="$1"
    sed -n "s/^[[:space:]]*${key}[[:space:]]*=[[:space:]]*//p" "${PLATFORM_CONFIG_FILE}" | tail -n 1
}

MR_BOARD_NAME=$(_mr536_read_platform_value BOARD)
MR_PROJECT_TYPE=${MR_PROJECT_TYPE:-$(_mr536_read_platform_value PROJECT_TYPE)}
MR_BOARD_NAME=${MR_BOARD_NAME:-$(basename "${MR_BOARD_DIR}")}
MR_PROJECT_TYPE=${MR_PROJECT_TYPE:-${MR_BOARD_NAME#*_}}
MR_DEFAULT_PROJECT_TYPE=${MR_BOARD_NAME#*_}
MR_CHIP_NAME=${MR_BOARD_NAME%%_*}
MR_BRANCH_SUFFIX=${MR_BRANCH_SUFFIX:-_debug}

ROOT_DIR=${TOP_DIR}
BOARD_DIR=${MR_BOARD_DIR}
PLATFORM_CONFIG_DIR=${TOP_DIR}/platform/board
DEVICE_DIR=${TOP_DIR}/device/src/device
DEVICE_CHIP_CONFIG_DIR=${DEVICE_DIR}/config/chips/${MR_CHIP_NAME}

# The current MR536 port uses debug component directories. Variant paths are
# selected dynamically when the corresponding component directory exists.
DEFAULT_UBOOT_PROJECT=uboot-${MR_BOARD_NAME}_debug
DEFAULT_KERNEL_PROJECT=kernel-${MR_BOARD_NAME}_debug
MCU_PROJECT=mcu-${MR_BOARD_NAME}

MCU_DIR=${TOP_DIR}/${MCU_PROJECT}/install/root
ROOTFS_DIR=${TOP_DIR}/smboot/mnt/root
OUTPUT_DIR=${TOP_DIR}/smboot/mnt/mkupdate
FIRMWARE_DIR=${TOP_DIR}/output/firmware
PACK_DIR=${TOP_DIR}/Linux_Pack_Firmware/install/root/pack

function _mr536_update_component_paths()
{
    local uboot_candidate="uboot-${MR_BOARD_NAME}${MR_BRANCH_SUFFIX}"
    local kernel_candidate="kernel-${MR_BOARD_NAME}${MR_BRANCH_SUFFIX}"

    if [ -d "${TOP_DIR}/${uboot_candidate}" ]; then
        UBOOT_PROJECT=${uboot_candidate}
    else
        UBOOT_PROJECT=${DEFAULT_UBOOT_PROJECT}
    fi

    if [ -d "${TOP_DIR}/${kernel_candidate}" ]; then
        KERNEL_PROJECT=${kernel_candidate}
    else
        KERNEL_PROJECT=${DEFAULT_KERNEL_PROJECT}
    fi

    UBOOT_DIR=${TOP_DIR}/${UBOOT_PROJECT}/install/root/boot
    KERNEL_DIR=${TOP_DIR}/${KERNEL_PROJECT}/install/root/boot
}

function _mr536_read_board_config_value()
{
    local key="$1"
    local default_config="${DEVICE_CHIP_CONFIG_DIR}/configs/default/BoardConfig.mk"
    local project_config="${DEVICE_CHIP_CONFIG_DIR}/configs/${MR_PROJECT_TYPE}/BoardConfig.mk"

    sed -n "s/^[[:space:]]*${key}[[:space:]]*[:?+]*=[[:space:]]*//p" \
        "${default_config}" "${project_config}" 2>/dev/null | tail -n 1
}

function _mr536_update_config_paths()
{
    local uboot_version
    local kernel_version

    DEVICE_CONFIG_DIR=${DEVICE_CHIP_CONFIG_DIR}/configs
    DEVICE_BOARD_CONFIG_DIR=${DEVICE_CONFIG_DIR}/${MR_PROJECT_TYPE}
    uboot_version=$(_mr536_read_board_config_value LICHEE_BRANDY_UBOOT_VER)
    kernel_version=$(_mr536_read_board_config_value LICHEE_KERN_VER)
    UBOOT_CONFIG_DIR=${DEVICE_BOARD_CONFIG_DIR}/uboot-${uboot_version:-2023}
    KERNEL_CONFIG_DIR=${DEVICE_BOARD_CONFIG_DIR}/linux-${kernel_version:-5.15-origin}
}

_mr536_update_component_paths
_mr536_update_config_paths

function _mr536_update_prompt()
{
    PS1="\[\e[37;40m\][\[\e[35;40m\]${MR_CHIP_NAME}:${MR_PROJECT_TYPE} \[\e[36;40m\]\w\[\e[37;40m\]]\[\e[0m\]\$ "
}

function _mr536_cd()
{
    local target_dir="$1"
    if [ -d "${target_dir}" ]; then
        cd "${target_dir}" || return 1
    else
        echo "目录不存在: ${target_dir}"
        return 1
    fi
}

unset -f croot cout cfirmware cboard cplat cdevice cconfig cubootcfg \
    ckernelcfg cuboot ckernel cmcu \
    crootfs cswupdate cpack cfg pack packroot 2>/dev/null || true

# ubuild root directory
function croot()
{
    _mr536_cd "${ROOT_DIR}"
}

# Temporary firmware output: smboot/mnt/mkupdate
function cout()
{
    _mr536_cd "${OUTPUT_DIR}"
}

# Archived firmware output: output/firmware
function cfirmware()
{
    _mr536_cd "${FIRMWARE_DIR}"
}

# MR536 board directory
function cboard()
{
    _mr536_cd "${BOARD_DIR}"
}

# Platform board configuration directory
function cplat()
{
    _mr536_cd "${PLATFORM_CONFIG_DIR}"
}

# Shared device source directory
function cdevice()
{
    _mr536_cd "${DEVICE_DIR}"
}

# Device configuration directory for the selected board/project
function cconfig()
{
    _mr536_cd "${DEVICE_BOARD_CONFIG_DIR}"
}

# U-Boot device configuration for the selected board/project
function cubootcfg()
{
    _mr536_cd "${UBOOT_CONFIG_DIR}"
}

# Kernel device configuration for the selected board/project
function ckernelcfg()
{
    _mr536_cd "${KERNEL_CONFIG_DIR}"
}

# Installed U-Boot products
function cuboot()
{
    _mr536_cd "${UBOOT_DIR}"
}

# Installed kernel products
function ckernel()
{
    _mr536_cd "${KERNEL_DIR}"
}

# Installed MCU products
function cmcu()
{
    _mr536_cd "${MCU_DIR}"
}

# Assembled RootFS directory
function crootfs()
{
    _mr536_cd "${ROOTFS_DIR}"
}

# Allwinner pack template directory
function cpack()
{
    _mr536_cd "${PACK_DIR}"
}

# Configure the board selected by platform/config.mk.  An explicit project
# type is still accepted so a branch-specific profile can be selected later.
function cfg()
{
    local project_type="${1:-${MR_PROJECT_TYPE}}"
    local requested_suffix

    if [ "$#" -gt 1 ]; then
        echo "Usage: cfg [PROJECT_TYPE]"
        echo "Example: cfg ${MR_DEFAULT_PROJECT_TYPE}"
        return 1
    fi

    echo "Configure: BOARD=${MR_BOARD_NAME} PROJECT_TYPE=${project_type}"
    if ! (
        cd "${TOP_DIR}/platform" || exit 1
        ./configure BOARD="${MR_BOARD_NAME}" PROJECT_TYPE="${project_type}"
    ); then
        echo "${MR_CHIP_NAME} platform configure failed"
        return 1
    fi

    export MR_PROJECT_TYPE="${project_type}"
    case "${project_type}" in
        "${MR_DEFAULT_PROJECT_TYPE}"|debug|"${MR_DEFAULT_PROJECT_TYPE}_debug")
            requested_suffix=_debug
            ;;
        *_*)
            requested_suffix="_${project_type#*_}"
            ;;
        *)
            requested_suffix=""
            ;;
    esac
    export MR_BRANCH_SUFFIX="${requested_suffix}"
    _mr536_update_component_paths
    _mr536_update_config_paths
    _mr536_update_prompt
    echo "${MR_CHIP_NAME} environment switched to ${MR_PROJECT_TYPE}"
    echo "U-Boot project: ${UBOOT_PROJECT}"
    echo "Kernel project: ${KERNEL_PROJECT}"
    if [ "${UBOOT_PROJECT}" = "${DEFAULT_UBOOT_PROJECT}" ] && \
       [ "${requested_suffix}" != "_debug" ]; then
        echo "提示: ${requested_suffix:-<none>} 组件目录尚不存在，快捷目录回退到 debug 版本"
    fi
}

# Assemble RootFS only.
function packroot()
{
    make -C "${TOP_DIR}/smboot" rootfs.img
}

# Build the complete factory firmware for the selected platform board.
function pack()
{
    make -C "${TOP_DIR}/smboot" factory.bin
}

_mr536_update_prompt

echo "${MR_CHIP_NAME} environment ready: BOARD=${MR_BOARD_NAME} PROJECT_TYPE=${MR_PROJECT_TYPE}"
echo "Commands: cfg [type], croot, cboard, cplat, cdevice, cconfig,"
echo "          cubootcfg, ckernelcfg, cuboot, ckernel, cmcu, crootfs,"
echo "          cpack, cout, cfirmware, packroot, pack"
