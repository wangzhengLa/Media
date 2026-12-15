cmake_minimum_required(VERSION 3.0.2)

project(video)

# ============================================================================
# 编译选项
# ============================================================================
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -rdynamic -fPIC -g -O0")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -rdynamic -fPIC -g -O0 -std=c++17")
else()
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -rdynamic -fPIC -O2")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -rdynamic -fPIC -O2 -std=c++17")
endif()

# Make video_common::SetThreadName() available to every C++ translation unit
# without repeating the include in 20+ files (thread naming is cross-cutting).
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -include ${CMAKE_CURRENT_SOURCE_DIR}/include/thread_util.h")

# 屏蔽 ISP 相关的重复定义警告
add_definitions(-Wno-builtin-macro-redefined)
add_definitions(-Wno-redundant-decls)
# 添加编译选项，抑制 libubox 的警告
add_compile_options(-Wno-attributes)

# ============================================================================
# 平台和功能选项
# ============================================================================
option(USE_AW_PLATFORM "use aw platform flag" OFF)
option(USE_RK_PLATFORM "use rk platform flag" OFF)
option(USE_AM311X_PLATFORM "use am311x platform flag" OFF)
option(ENABLE_ROS2 "enable ros2_humble flag" OFF)
option(ENABLE_WEBSOCKETS "enable websockets flag" OFF)
option(ENABLE_ICEORYX "enable iceoryx flag" OFF)
option(ENABLE_ISP "enable ISP management" OFF)
# live555 与 rtspserver(xop) 是两套互相独立的第三方依赖与实现：各有自己的
# 源码、头文件、库文件和板型 DEP_PROJS 项，因此用两个独立开关分别控制，默认都关。
# 注意：二者在 MediaEngine::StartRtspPush 中共用同一个推流槽位，故不可同时启用。
option(ENABLE_LIVE555 "enable live555 RTSP push (src/rtsp wrapper + live555 .a)" OFF)
option(ENABLE_RTSP_SERVER "enable xop RTSP server push (librtsp_server.so)" OFF)
option(ENABLE_MP4_RECORD "enable mp4 video recording" OFF)
option(ENABLE_WEBRTC "enable official transport-only trimmed WebRTC push" OFF)
# 调试开关：把每帧 AI 图像和检测测距结果通过 TCP（client_conn）发给上位机。
# 默认关闭，仅 am311x/aw（有 AI 推理）平台可用。开启时需在 /etc/conf/ 放 client_conn.json。
option(ENABLE_TCP_AI_IMAGE_TEST "enable TCP image+AI-result send via client_conn (debug only)" OFF)

if(ENABLE_LIVE555 AND ENABLE_RTSP_SERVER)
    message(FATAL_ERROR "ENABLE_LIVE555 and ENABLE_RTSP_SERVER are mutually exclusive: "
                        "MediaEngine has only one RTSP push slot")
endif()

# 两个开关都关闭时，业务层 Start/StopRtspPush 降级为返回 -1 的空实现，
# ubus 的 start_rtsp_push / stop_rtsp_push 接口保持不变。
if(ENABLE_LIVE555)
    add_definitions(-DENABLE_LIVE555 -DNO_OPENSSL)
endif()
if(ENABLE_RTSP_SERVER)
    add_definitions(-DENABLE_RTSP_SERVER)
endif()


# ============================================================================
# 平台特定定义
# ============================================================================
if(USE_RK_PLATFORM)
    add_definitions(-DRK_PLATFORM)
    set(PLATFORM_NAME "RK")
elseif(USE_AW_PLATFORM)
    add_definitions(-DAW_PLATFORM)
    set(PLATFORM_NAME "AW")
elseif(USE_AM311X_PLATFORM)
    add_definitions(-DAM311X_PLATFORM)
    set(PLATFORM_NAME "AM311X")
endif()

# ========== ISP 功能启用检查 ==========
# ISP 只在 RK 平台下才可能启用
if(ENABLE_ISP AND NOT USE_RK_PLATFORM)
    message(WARNING "ISP support is only available on RK platform! Disabling ISP.")
    set(ENABLE_ISP OFF)
endif()

# ISP 功能启用
if(ENABLE_ISP)
    add_definitions(-DENABLE_ISP)
    message(STATUS "ISP support enabled (RK Platform)")
else()
    message(STATUS "ISP support disabled")
endif()
# ======================================

# ============================================================================
# 第三方库路径配置
# ============================================================================
set(THIRD_PARTY_BASE ${CMAKE_CURRENT_SOURCE_DIR}/../../../)

set(THIRD_PARTY_LIBS
    # 基础库
    libbacktrace
    zlog
    cJSON
    libubox
    json-c
    ubus
    ump
    alsa-lib
    speexdsp
    webrtc-audio-processing
    # 媒体处理库
    libyuv
    libjpeg-turbo
    # 网络库
    libwebsockets
    # 可选库
    boost
    iceoryx
)

# rtspserver 的 xop/*.h 与 librtsp_server.so 只属于 xop 这一套依赖，与 live555 无关；
# 只有 ENABLE_RTSP_SERVER=ON 时才暴露它的 include / -L 路径。
if(ENABLE_RTSP_SERVER)
    list(APPEND THIRD_PARTY_LIBS rtspserver)
endif()


# MP4 录像：开启时才引入 mp4v2
if(ENABLE_MP4_RECORD)
    list(APPEND THIRD_PARTY_LIBS mp4v2)
endif()
# 官方裁剪栈 WebRTC 默认不启用（静态库自带 include 布局，单独配置）
if(ENABLE_WEBRTC)
    set(WEBRTC_INSTALL ${THIRD_PARTY_BASE}/webrtc/install/root/usr)
    include_directories(${WEBRTC_INSTALL}/include/webrtc)
    file(GLOB WEBRTC_RLIBS ${WEBRTC_INSTALL}/lib/webrtc_rlib/*.rlib)
endif()

if(USE_RK_PLATFORM)
    list(APPEND THIRD_PARTY_LIBS mpp rockit librga)
    # 只有启用 ISP 时才添加 camera_engine_rkaiq
    if(ENABLE_ISP)
        list(APPEND THIRD_PARTY_LIBS camera_engine_rkaiq)
    endif()
elseif(USE_AW_PLATFORM)
    # AW 平台特有库
    list(APPEND THIRD_PARTY_LIBS libcedarc libAWIspApi)
elseif(USE_AM311X_PLATFORM)
    # libvideo_codec.so → libmhal.so → libvpu.so，需直接链接
    list(APPEND THIRD_PARTY_LIBS mhal vpulib)
endif()

# ============================================================================
# 函数：配置第三方库
# ============================================================================
function(configure_third_party_library lib_name)
    set(include_dir ${THIRD_PARTY_BASE}/${lib_name}/install/root/usr/include)
    set(lib_dir ${THIRD_PARTY_BASE}/${lib_name}/install/root/usr/lib)
    if(EXISTS ${include_dir})
        include_directories(${include_dir})
        message(DEBUG "Added include for ${lib_name}: ${include_dir}")
    else()
        message(WARNING "Include dir for ${lib_name} not found: ${include_dir}")
    endif()
    
    if(EXISTS ${lib_dir})
        link_directories(${lib_dir})
        message(DEBUG "Added library dir for ${lib_name}: ${lib_dir}")
    else()
        message(WARNING "Library dir for ${lib_name} not found: ${lib_dir}")
    endif()
endfunction()

foreach(lib ${THIRD_PARTY_LIBS})
    configure_third_party_library(${lib})
endforeach()

# ============================================================================
# Fast-DDS 依赖（仅 AI 平台：am311x / mr536-AW）
#   video 把 AI 测距结果发布到 "AiResultTopic"，下游订阅者消费。
# ============================================================================
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    set(fastrtps_DIR         ${THIRD_PARTY_BASE}/Fast-DDS/install/root/usr/share/fastrtps/cmake)
    set(fastcdr_DIR          ${THIRD_PARTY_BASE}/Fast-CDR/install/root/usr/lib/cmake/fastcdr)
    set(foonathan_memory_DIR ${THIRD_PARTY_BASE}/foonathan_memory_vendor/install/root/usr/lib/foonathan_memory/cmake)
    set(tinyxml2_DIR         ${THIRD_PARTY_BASE}/tinyxml2/install/root/usr/lib/cmake/tinyxml2)
    find_package(tinyxml2 REQUIRED)
    find_package(fastcdr 2 REQUIRED)
    find_package(foonathan_memory REQUIRED)
    find_package(fastrtps REQUIRED)
    message(STATUS "Fast-DDS: enabled (fastrtps + fastcdr)")
else()
    message(STATUS "Fast-DDS: disabled (not am311x/aw platform)")
endif()

# ============================================================================
#  AI 推理库（am311x 和 mr536/AW 各有自己的三方库，C++ 接口一致）
#   am311x -> third_party/am3113_ai/ (libshunzao_ai.so)
#   mr536  -> third_party/mr536_ai/  (libshunzao_ai_lib.so + libNBGlinker.so + libVIPhal.so)
# ============================================================================
if(USE_AM311X_PLATFORM)
    set(SHUNZAO_AI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/am3113_ai)
elseif(USE_AW_PLATFORM)
    set(SHUNZAO_AI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mr536_ai)
endif()
if(SHUNZAO_AI_DIR)
    include_directories(${SHUNZAO_AI_DIR}/include)
    link_directories(${SHUNZAO_AI_DIR}/lib)
endif()

# OpenCV / zlib 通用路径（从各自项目 install 目录取，两个平台共用）。
# 用完整路径直接链接，避免 link_directories 引入 rootfs 的 libpthread.so。
set(OPENCV_LIB_DIR ${THIRD_PARTY_BASE}/opencv/install/root/usr/lib)
set(OPENCV_CORE_SO ${OPENCV_LIB_DIR}/libopencv_core.so.3.4)
set(OPENCV_IMGPROC_SO ${OPENCV_LIB_DIR}/libopencv_imgproc.so.3.4)
set(OPENCV_IMGCODECS_SO ${OPENCV_LIB_DIR}/libopencv_imgcodecs.so.3.4)
set(OPENCV_HIGHGUI_SO ${OPENCV_LIB_DIR}/libopencv_highgui.so.3.4)
set(ZLIB_SO ${THIRD_PARTY_BASE}/zlib/install/root/usr/lib/libz.so.1)
set(LIBPNG_SO ${THIRD_PARTY_BASE}/libpng/install/root/usr/lib/libpng16.so.16)
if(EXISTS ${OPENCV_CORE_SO} AND EXISTS ${OPENCV_IMGPROC_SO})
    message(STATUS "OpenCV .so found at ${OPENCV_LIB_DIR}")
else()
    message(WARNING "OpenCV .so not found at ${OPENCV_LIB_DIR}")
endif()
# OpenCV 头文件路径（api_video_ai_process.h 直接 include opencv2 用于去畸变）
set(OPENCV_INCLUDE_DIR ${THIRD_PARTY_BASE}/opencv/install/root/usr/include)
if(EXISTS ${OPENCV_INCLUDE_DIR})
    include_directories(${OPENCV_INCLUDE_DIR})
endif()


# AW 平台特殊处理
if(USE_AW_PLATFORM)
    include_directories(${THIRD_PARTY_BASE}/libcedarc/install/root/usr/include/include)
    include_directories(${THIRD_PARTY_BASE}/libcedarc/install/root/usr/include/vencoder-base)
endif()


# ============================================================================
# 项目包含路径
# ============================================================================
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include/ros2)
# Fast-DDS：gorilla_rtps 封装头在 src/fast-dds/include，生成消息头在 src/fast-dds/msg2s
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src/fast-dds/include)
    include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src/fast-dds/msg2s)
endif()

# RK AIQ 头文件（仅当 ISP 启用且 RK 平台时）
if(ENABLE_ISP AND USE_RK_PLATFORM)
    set(RKAIQ_INCLUDE_DIRS
        rkaiq
        rkaiq/algos
        rkaiq/uAPI2
        rkaiq/common
        rkaiq/iq_parser
        rkaiq/iq_parser_v2
        rkaiq/smartir
        rkaiq/xcore
    )
    foreach(dir ${RKAIQ_INCLUDE_DIRS})
        include_directories(${THIRD_PARTY_BASE}/camera_engine_rkaiq/install/root/usr/include/${dir})
    endforeach()
endif()

# ============================================================================
# ROS2 配置
# ============================================================================
if(ENABLE_ROS2)
    add_definitions(-DENABLE_ROS2)
    
    set(ROS2_INCLUDE_DIRS
        attr/include
        acl/include
        ros2-humble/include
        ros2-humble/include/builtin_interfaces
        ros2-humble/include/libstatistics_collector
        ros2-humble/include/rclcpp
        ros2-humble/include/rcl
        ros2-humble/include/rcutils
        ros2-humble/include/rmw
        ros2-humble/include/rcl_interfaces
        ros2-humble/include/rcl_yaml_param_parser
        ros2-humble/include/rosidl_runtime_c
        ros2-humble/include/rosidl_runtime_cpp
        ros2-humble/include/rosidl_typesupport_interface
        ros2-humble/include/rcpputils
        ros2-humble/include/statistics_msgs
        ros2-humble/include/tracetools
        ros2-humble/include/example_interfaces
        ros2-humble/include/sensor_msgs
        ros2-humble/include/std_msgs
    )
    
    foreach(dir ${ROS2_INCLUDE_DIRS})
        include_directories(${THIRD_PARTY_BASE}/${dir})
    endforeach()
    
    link_directories(${THIRD_PARTY_BASE}/attr/lib)
    link_directories(${THIRD_PARTY_BASE}/acl/lib)
    link_directories(${THIRD_PARTY_BASE}/ros2-humble/lib)
    
    set(ROS2_LIBS
        # 核心库
        rclcpp rcl rcutils rcpputils rmw yaml
        # 消息支持
        rosidl_runtime_c rosidl_typesupport_c rosidl_typesupport_cpp
        rosidl_typesupport_introspection_c rosidl_typesupport_introspection_cpp
        # 接口支持
        action_msgs__rosidl_generator_c action_msgs__rosidl_typesupport_c
        action_msgs__rosidl_typesupport_cpp action_msgs__rosidl_typesupport_introspection_c
        action_msgs__rosidl_typesupport_introspection_cpp
        rcl_interfaces__rosidl_generator_c rcl_interfaces__rosidl_typesupport_c
        rcl_interfaces__rosidl_typesupport_cpp rcl_interfaces__rosidl_typesupport_introspection_c
        rcl_interfaces__rosidl_typesupport_introspection_cpp
        # 日志系统
        rcl_logging_spdlog rcl_logging_interface spdlog
        # DDS相关
        ddsc rmw_cyclonedds_cpp rmw_dds_common
        rmw_dds_common__rosidl_typesupport_cpp rmw_dds_common__rosidl_typesupport_introspection_cpp
        # 统计与跟踪
        libstatistics_collector tracetools
        # 其他
        ament_index_cpp rcl_yaml_param_parser
        iceoryx_binding_c iceoryx_hoofs iceoryx_posh iceoryx_platform
        # 消息类型
        builtin_interfaces__rosidl_generator_c builtin_interfaces__rosidl_typesupport_c
        builtin_interfaces__rosidl_typesupport_cpp builtin_interfaces__rosidl_typesupport_introspection_c
        builtin_interfaces__rosidl_typesupport_introspection_cpp
        example_interfaces__rosidl_generator_c example_interfaces__rosidl_typesupport_c
        example_interfaces__rosidl_typesupport_cpp example_interfaces__rosidl_typesupport_introspection_c
        example_interfaces__rosidl_typesupport_introspection_cpp
        rosgraph_msgs__rosidl_generator_c rosgraph_msgs__rosidl_typesupport_c
        rosgraph_msgs__rosidl_typesupport_cpp rosgraph_msgs__rosidl_typesupport_introspection_c
        rosgraph_msgs__rosidl_typesupport_introspection_cpp
        statistics_msgs__rosidl_typesupport_c statistics_msgs__rosidl_typesupport_cpp
        statistics_msgs__rosidl_typesupport_introspection_c statistics_msgs__rosidl_generator_c
        statistics_msgs__rosidl_typesupport_introspection_cpp
        unique_identifier_msgs__rosidl_generator_c unique_identifier_msgs__rosidl_typesupport_c
        unique_identifier_msgs__rosidl_typesupport_cpp unique_identifier_msgs__rosidl_typesupport_introspection_c
        unique_identifier_msgs__rosidl_typesupport_introspection_cpp
        std_msgs__rosidl_generator_c std_msgs__rosidl_typesupport_c std_msgs__rosidl_typesupport_cpp
        std_msgs__rosidl_typesupport_introspection_c std_msgs__rosidl_typesupport_introspection_cpp
        geometry_msgs__rosidl_generator_c geometry_msgs__rosidl_typesupport_c geometry_msgs__rosidl_typesupport_cpp
        geometry_msgs__rosidl_typesupport_introspection_c geometry_msgs__rosidl_typesupport_introspection_cpp
        sensor_msgs__rosidl_generator_c sensor_msgs__rosidl_typesupport_c sensor_msgs__rosidl_typesupport_cpp
        sensor_msgs__rosidl_typesupport_introspection_c sensor_msgs__rosidl_typesupport_introspection_cpp
        acl attr
    )
endif()

# ============================================================================
# 可选功能配置
# ============================================================================
# WebSocket 支持
if(ENABLE_WEBSOCKETS)
    add_definitions(-DENABLE_WEBSOCKETS)
    set(WEBSOCKET_SOURCES 
        src/api_soft_jpeg_encoder.cpp
        src/api_websocket_server.cpp
    )
    set(WEBSOCKET_LIBS libwebsockets.so libturbojpeg.so)
    message(STATUS "WebSocket support: ON")
else()
    set(WEBSOCKET_SOURCES)
    set(WEBSOCKET_LIBS)
    message(STATUS "WebSocket support: OFF")
endif()

# Iceoryx 支持
if(ENABLE_ICEORYX)
    add_definitions(-DENABLE_ICEORYX)
    set(ICEORYX_LIBS libiceoryx_posh.so libiceoryx_hoofs.so libiceoryx_platform.so)
    message(STATUS "Iceoryx support: ON")
else()
    set(ICEORYX_LIBS)
    message(STATUS "Iceoryx support: OFF")
endif()


# MP4 录像支持：默认开启，关闭时不编译录像模块、不链接 video_recording/mp4v2
if(ENABLE_MP4_RECORD)
    add_definitions(-DENABLE_MP4_RECORD)
    set(MP4_RECORD_SOURCES
        src/api_video_record.cpp
    )
    set(MP4_RECORD_LIBS libvideo_recording.so)
    message(STATUS "MP4 recording support: ON")
else()
    set(MP4_RECORD_SOURCES)
    set(MP4_RECORD_LIBS)
    message(STATUS "MP4 recording support: OFF")
endif()
# WebRTC push now backed by ump's webrtc_transport component (which links
# libwebrtc.a internally). video only needs the thin wrapper + ump lib.
if(ENABLE_WEBRTC)
    add_definitions(-DENABLE_WEBRTC)
    set(WEBRTC_SOURCES
        src/api_video_webrtc_push.cpp
    )
    set(WEBRTC_LIBS webrtc_transport)
    message(STATUS "Official WebRTC (via ump webrtc_transport): ON")
else()
    set(WEBRTC_SOURCES)
    set(WEBRTC_LIBS)
    message(STATUS "Official WebRTC (via ump webrtc_transport): OFF")
endif()

# ============================================================================
# 源文件列表
# ============================================================================
set(VIDEO_SOURCES
    # 核心模块
    src/api_video_capture.cpp
    src/api_video_capture_broadcaster.cpp
    src/api_video_encode.cpp
    src/api_video_encode_broadcaster.cpp
    src/api_video_push.cpp
    src/api_video_ai_process.cpp
    src/api_media_engine.cpp
    src/api_message_dispatcher.cpp
    src/api_allwinner_isp.cpp
    # 辅助模块
    src/api_jpeg_upload.cpp
    src/api_raw_video_save.cpp
    src/api_jpeg_publish.cpp
    # 主程序
    src/main.cpp
)

# ============================================================================
# 两套独立的 RTSP 推流实现，各自按需参与编译（源码文件始终保留在仓库中）
#   ENABLE_LIVE555      -> src/rtsp/* + api_video_live555_push.cpp + live555 静态库
#   ENABLE_RTSP_SERVER  -> api_video_rtsp_push.cpp + librtsp_server.so
# ============================================================================
if(ENABLE_LIVE555)
    set(LIVE555_INSTALL ${THIRD_PARTY_BASE}/live555/install/root/usr)

    # 头文件路径：install 后所有 .hh 合并到 liveMedia/ 子目录
    include_directories(
        ${LIVE555_INSTALL}/include/liveMedia    # #include "BasicUsageEnvironment.hh" 形式
    )
    # 自有 RTSP 封装头文件在 include/rtsp（include/ 已在上方全局 include_directories 中，
    # 代码内以 #include "rtsp/api_xxx.h" 引用）
    link_directories(${LIVE555_INSTALL}/lib)

    list(APPEND VIDEO_SOURCES
        src/rtsp/api_framed_source.cpp
        src/rtsp/api_live_server_media_session.cpp
        src/rtsp/api_rtsp_server.cpp
        src/api_video_live555_push.cpp
    )
    message(STATUS "live555 RTSP push: ON (prebuilt from ${LIVE555_INSTALL})")
else()
    message(STATUS "live555 RTSP push: OFF")
endif()

if(ENABLE_RTSP_SERVER)
    list(APPEND VIDEO_SOURCES src/api_video_rtsp_push.cpp)
    message(STATUS "xop RTSP server push: ON (librtsp_server.so)")
else()
    message(STATUS "xop RTSP server push: OFF")
endif()

# 可选模块
if(ENABLE_ISP)
    list(APPEND VIDEO_SOURCES src/api_rk_isp_manager.cpp)
    message(STATUS "ISP module: included")
endif()

# AI 推理（am311x 和 mr536/AW 共用 api_shunzao_ai.cpp，接口一致）
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    list(APPEND VIDEO_SOURCES
        src/api_shunzao_ai.cpp
        # Fast-DDS 生成代码（Common + AiObsParamMsg + PictureInfo + OdomMsg），
        # 相对 include 层级已保留（msg2s/* ↔ Common），发布逻辑在 api_video_ai_process.cpp。
        src/fast-dds/Common/Common.cxx
        src/fast-dds/Common/CommonPubSubTypes.cxx
        src/fast-dds/msg2s/perip_ai/AiObsParamMsg/AiObsParamMsg.cxx
        src/fast-dds/msg2s/perip_ai/AiObsParamMsg/AiObsParamMsgPubSubTypes.cxx
        src/fast-dds/msg2s/perip_ai/PictureInfo/PictureInfo.cxx
        src/fast-dds/msg2s/perip_ai/PictureInfo/PictureInfoPubSubTypes.cxx
        src/fast-dds/msg2s/perip_mcu/OdomMsg/OdomMsg.cxx
        src/fast-dds/msg2s/perip_mcu/OdomMsg/OdomMsgPubSubTypes.cxx
    )
    message(STATUS "shunzao AI: ON (${PLATFORM_NAME})")

    # TCP 图像+检测结果透传（调试用）：client_conn 模块自带头/源，放在 src/client_conn/。
    # 仅依赖 OpenCV / nlohmann(json，header-only) / pthread，ubuild 均已具备；
    # 其自带 log.h 已去除对 file_operation(fop::LogBase) 的依赖，改自包含轻量日志。
    if(ENABLE_TCP_AI_IMAGE_TEST)
        add_definitions(-DTCP_AI_IMAGE_TEST)
        # 放在第三方 include 之后追加，避免 client_conn/log.h 遮蔽工程自身的 log.h
        include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src/client_conn)
        list(APPEND VIDEO_SOURCES
            src/client_conn/Buffer.cc
            src/client_conn/ConnManager.cc
            src/client_conn/Interface.cc
            src/client_conn/Poll.cc
            src/client_conn/TcpTransport.cc
            src/client_conn/client_conn.cc
            src/client_conn/log.cc
        )
        message(STATUS "TCP AI image test: ON (client_conn)")
    else()
        message(STATUS "TCP AI image test: OFF")
    endif()
else()
    message(STATUS "shunzao AI: OFF (not am311x/aw platform)")
endif()

if(ENABLE_WEBSOCKETS)
    list(APPEND VIDEO_SOURCES ${WEBSOCKET_SOURCES})
endif()

if(ENABLE_MP4_RECORD)
    list(APPEND VIDEO_SOURCES ${MP4_RECORD_SOURCES})
endif()
if(ENABLE_WEBRTC)
    list(APPEND VIDEO_SOURCES ${WEBRTC_SOURCES})
endif()

# ============================================================================
# 链接库列表
# ============================================================================
set(BASE_LIBS
    libbus.so
    libqueue.so
    libcjson.so
    libosp.so
    liblog.so
    libvideo_common.so
    libvideo_codec.so
    libvideo_capture.so
    libjson-c.so
    libubox.so
    libblobmsg_json.so
    libubus.so
    libzlog.so
    libyuv.so
    libm.so
    libdl.so
    libpthread.so
    libturbojpeg.so
    libjpeg.so
    libbacktrace.so
    sysdbg_boost.so
    libasound.so
    libspeexdsp.so
    libaudio_capture.so
    libaudio_coding.so
    libaudio_resample.so
    libaudio_processor.so
    libwebrtc-audio-processing-2.so
    libringbuffer.so
)

# mongoose 仅 WebRTC 推流使用
if(ENABLE_WEBRTC)
    list(APPEND THIRD_PARTY_LIBS mongoose)
    set(BASE_LIBS ${BASE_LIBS} libmongoose.so)
    # mongoose 在 THIRD_PARTY_LIBS 遍历之后才加入，需显式配置 include/link 路径
    set(mongoose_inc ${THIRD_PARTY_BASE}/mongoose/install/root/usr/include)
    set(mongoose_lib ${THIRD_PARTY_BASE}/mongoose/install/root/usr/lib)
    if(EXISTS ${mongoose_inc})
        include_directories(${mongoose_inc})
    else()
        message(WARNING "mongoose include dir not found: ${mongoose_inc}")
    endif()
    if(EXISTS ${mongoose_lib})
        link_directories(${mongoose_lib})
    else()
        message(WARNING "mongoose lib dir not found: ${mongoose_lib}")
    endif()
endif()

if(USE_AW_PLATFORM)
   set(AW_ISP_LIBS libAWIspApi.so libiniparser.so libisp_af.so libisp_awb.so libisp_gtm.so libisp_iso.so libisp_math.so libisp_pltm.so libisp.so
		   libisp_ae.so libisp_afs.so libisp_base.so libisp_dev.so libisp_ini.so libisp_md.so libisp_rolloff.so)	
   list(APPEND BASE_LIBS libMemAdapter.so libvencoder.so libVE.so libcdc_base.so libvenc_codec.so libvenc_base.so ${AW_ISP_LIBS})
 endif()

# 可选库
set(OPTIONAL_LIBS
    ${WEBSOCKET_LIBS}
    ${ICEORYX_LIBS}
)
# 平台特定库
if(USE_RK_PLATFORM)
    set(RK_LIBS librockchip_mpp.so librockit.so librga.so)
    if(ENABLE_ISP)
        list(APPEND RK_LIBS librkaiq.so)
    endif()
elseif(USE_AM311X_PLATFORM)
    # libvideo_codec.so 动态依赖 libmhal.so → libvpu.so，需直接链接
    set(AM311X_LIBS libmhal.so libvpu.so)
endif()

# ROS2 库
if(ENABLE_ROS2)
    set(ROS2_LIBS_FINAL ${ROS2_LIBS})
endif()

# ============================================================================
# 两套实现各自的链接依赖，互不相关（默认都为空）
# ============================================================================
set(RTSP_BACKEND_LIBS)
if(ENABLE_LIVE555)
    # live555 预编译静态库（4 个 .a 有循环依赖，用 start-group 包裹）
    list(APPEND RTSP_BACKEND_LIBS
        -Wl,--start-group
        liveMedia.a
        BasicUsageEnvironment.a
        UsageEnvironment.a
        groupsock.a
        -Wl,--end-group
        rt              # live555 BasicTaskScheduler 定时器
        resolv          # live555 DNS 解析
    )
endif()
if(ENABLE_RTSP_SERVER)
    list(APPEND RTSP_BACKEND_LIBS librtsp_server.so)
endif()

# 合并所有库
set(ALL_LIBS
    ${BASE_LIBS}
    ${OPTIONAL_LIBS}
    ${RK_LIBS}
    ${AM311X_LIBS}
    ${ROS2_LIBS_FINAL}
    ${RTSP_BACKEND_LIBS}
    ${MP4_RECORD_LIBS}
    ${WEBRTC_LIBS}
)

# ============================================================================
# AI 推理库链接（am311x 与 mr536/AW 库名不同，按平台选择）
#   am311x: libshunzao_ai.so 已静态链入 api(AMNN驱动) + api_rgb(stb_image) + api_ddr(DDR)，
#           运行时仅依赖 OpenCV / zlib（板端已带 .so）
#   mr536 : shunzao_ai_lib -> NBGlinker(NPU驱动) + VIPhal(VIP硬件抽象层)
# ============================================================================
# 公共依赖：OpenCV + zlib + libpng（两个平台的 AI 库都依赖）
list(APPEND ALL_LIBS
    ${OPENCV_CORE_SO}
    ${OPENCV_IMGPROC_SO}
    ${OPENCV_IMGCODECS_SO}
    ${OPENCV_HIGHGUI_SO}
    ${ZLIB_SO}
    ${LIBPNG_SO}
)

# 平台差异：AI 推理引擎库 + 测距库（两个平台的库文件及依赖可能不同，各自维护）
#   am311x: shunzao_ai + distance_detection（测距库后续替换为 am311x 版本）
#   mr536 : shunzao_ai_lib + NBGlinker + VIPhal + distance_detection
if(USE_AM311X_PLATFORM)
    list(APPEND ALL_LIBS
        shunzao_ai
        distance_detection
    )
elseif(USE_AW_PLATFORM)
    list(APPEND ALL_LIBS
        shunzao_ai_lib
        NBGlinker
        VIPhal
        distance_detection
    )
endif()

# Fast-DDS 运行时依赖（video 发布 AI 测距结果；imported target 自动携带头文件路径）
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    list(APPEND ALL_LIBS fastrtps fastcdr)
endif()

# ============================================================================
# 构建目标
# ============================================================================
add_executable(video ${VIDEO_SOURCES})

foreach(lib ${ALL_LIBS})
    target_link_libraries(video ${lib})
endforeach()

# ----------------------------------------------------------------------------
# ai_result_receiver：独立的 DDS 接收端探针进程（板端验证用）。
#   只订阅 video 发布的 /AiObsParamMsg_topic 与 /PictureInfoMsg_topic，
#   不订阅 /OdomMsg_topic；与发布侧解耦，可在设备上独立运行抓包验证。
#   复用全局 include（src/fast-dds/include、src/fast-dds/msg2s）和已找到的
#   fastrtps/fastcdr imported target（接口宏 FASTRTPS_DYN_LINK 等自动传播）。
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    set(AI_RESULT_RECEIVER_SOURCES
        src/ai_result_receiver.cpp
        # 接收端只用到 AiObsParamMsg + PictureInfo（二者共用 Common），不需要 OdomMsg
        src/fast-dds/Common/Common.cxx
        src/fast-dds/Common/CommonPubSubTypes.cxx
        src/fast-dds/msg2s/perip_ai/AiObsParamMsg/AiObsParamMsg.cxx
        src/fast-dds/msg2s/perip_ai/AiObsParamMsg/AiObsParamMsgPubSubTypes.cxx
        src/fast-dds/msg2s/perip_ai/PictureInfo/PictureInfo.cxx
        src/fast-dds/msg2s/perip_ai/PictureInfo/PictureInfoPubSubTypes.cxx
    )
    add_executable(ai_result_receiver ${AI_RESULT_RECEIVER_SOURCES})
    target_link_libraries(ai_result_receiver fastrtps fastcdr pthread)
    install(TARGETS ai_result_receiver
        RUNTIME DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/bin
    )
    message(STATUS "ai_result_receiver: ON (DDS subscriber probe, installed to usr/bin)")
endif()

# ============================================================================
# 安装配置
# ============================================================================
# 配置文件：根据平台选择对应的 video.json（安装到 etc/conf/ 下，与 video.sh 读取路径一致）
if(USE_AM311X_PLATFORM)
    install(FILES ${CMAKE_SOURCE_DIR}/conf/video_311x.json
        DESTINATION ${CMAKE_INSTALL_PREFIX}/etc/conf
        RENAME video.json
    )
else()
    install(FILES ${CMAKE_SOURCE_DIR}/conf/video.json
        DESTINATION ${CMAKE_INSTALL_PREFIX}/etc/conf
    )
endif()
# 其他配置文件（toml 等）
install(DIRECTORY ${CMAKE_SOURCE_DIR}/conf
    DESTINATION ${CMAKE_INSTALL_PREFIX}/etc
    FILES_MATCHING
    PATTERN "*.toml"
)
# AI 模型配置安装到 /etc/conf/models.json（按平台选择对应的配置文件）。
# 模型文件（*.bin/*.config）打包进 rootfs /etc/conf/model/；各平台把对应模型放入 conf/model/ 即可。
if(USE_AM311X_PLATFORM)
    install(FILES ${CMAKE_SOURCE_DIR}/conf/models_am311x.json
        DESTINATION ${CMAKE_INSTALL_PREFIX}/etc/conf
        RENAME models.json
    )
elseif(USE_AW_PLATFORM)
    install(FILES ${CMAKE_SOURCE_DIR}/conf/models_mr536.json
        DESTINATION ${CMAKE_INSTALL_PREFIX}/etc/conf
        RENAME models.json
    )
endif()
# AI 模型文件目录安装到 /etc/conf/model/（am311x/mr536 共用路径，按平台放入对应模型文件）
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/conf/model
        DESTINATION ${CMAKE_INSTALL_PREFIX}/etc/conf
    )
endif()
# 测距配置文件（am311x 与 mr536 共用）：distance_config.json 及标定数据
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    install(FILES
        ${CMAKE_SOURCE_DIR}/conf/distance_config.json
        ${CMAKE_SOURCE_DIR}/conf/size_ranges.json
        ${CMAKE_SOURCE_DIR}/conf/calib_intrix_new.json
        DESTINATION ${CMAKE_INSTALL_PREFIX}/etc/conf
    )
endif()

# client_conn 配置文件（仅 TCP_AI_IMAGE_TEST 调试用）：存在才安装，避免缺失导致构建失败。
# 运行时由 VideoAI::Init 从 models.json 同目录读取，默认 /etc/conf/client_conn.json。
if(ENABLE_TCP_AI_IMAGE_TEST AND EXISTS ${CMAKE_SOURCE_DIR}/conf/client_conn.json)
    install(FILES ${CMAKE_SOURCE_DIR}/conf/client_conn.json
        DESTINATION ${CMAKE_INSTALL_PREFIX}/etc/conf
    )
endif()

# 脚本文件
set(INSTALL_SCRIPTS
    video.sh
    video_hook.sh
)
foreach(script ${INSTALL_SCRIPTS})
    install(FILES scripts/${script}
        DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/bin
        PERMISSIONS 
            OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE
            WORLD_READ WORLD_EXECUTE
        RENAME ${script}
    )
endforeach()

# ROS2 库安装
if(ENABLE_ROS2)
    install(DIRECTORY ${THIRD_PARTY_BASE}/ros2-humble/lib/
        DESTINATION ${CMAKE_INSTALL_LIBDIR}
        FILES_MATCHING 
        PATTERN "*.so*"
        PATTERN "action_tutorials_cpp" EXCLUDE
        PATTERN "console_bridge" EXCLUDE
        PATTERN "cmake" EXCLUDE
        PATTERN "demo_nodes_cpp" EXCLUDE
        PATTERN "pkgconfig" EXCLUDE
        PATTERN "python3.10" EXCLUDE
        PATTERN "rclcpp_components" EXCLUDE
        PATTERN "rosidl_*" EXCLUDE
        PATTERN "tracetools" EXCLUDE
    )
endif()

# 可执行文件
install(TARGETS video
    LIBRARY DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib
    ARCHIVE DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib
    RUNTIME DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/bin
)

# AI 推理库安装到 rootfs（video 运行时 DT_NEEDED 依赖）
install(DIRECTORY ${SHUNZAO_AI_DIR}/lib/
    DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib
    FILES_MATCHING PATTERN "*.so*")

# OpenCV / zlib / libpng 安装到 rootfs
install(FILES
    ${OPENCV_CORE_SO}
    ${OPENCV_IMGPROC_SO}
    ${OPENCV_IMGCODECS_SO}
    ${OPENCV_HIGHGUI_SO}
    ${ZLIB_SO}
    ${LIBPNG_SO}
    DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib
)

# Fast-DDS 运行时库安装到 rootfs（video 运行时 DT_NEEDED 依赖）
if(USE_AM311X_PLATFORM OR USE_AW_PLATFORM)
    install(DIRECTORY ${THIRD_PARTY_BASE}/Fast-DDS/install/root/usr/lib/
        DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib FILES_MATCHING PATTERN "*.so*")
    install(DIRECTORY ${THIRD_PARTY_BASE}/Fast-CDR/install/root/usr/lib/
        DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib FILES_MATCHING PATTERN "*.so*")
    install(DIRECTORY ${THIRD_PARTY_BASE}/tinyxml2/install/root/usr/lib/
        DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib FILES_MATCHING PATTERN "*.so*")
    install(DIRECTORY ${THIRD_PARTY_BASE}/foonathan_memory_vendor/install/root/usr/lib/
        DESTINATION ${CMAKE_INSTALL_PREFIX}/usr/lib FILES_MATCHING PATTERN "*.so*")
endif()

# ============================================================================
# 配置总结
# ============================================================================
message(STATUS "")
message(STATUS "==================== Video Project Configuration ====================")
message(STATUS "  Version:        ${PROJECT_VERSION}")
message(STATUS "  Install prefix: ${CMAKE_INSTALL_PREFIX}")
message(STATUS "  Build type:     ${CMAKE_BUILD_TYPE}")
message(STATUS "  Platform:       ${PLATFORM_NAME}")
message(STATUS "  C compiler:     ${CMAKE_C_COMPILER}")
message(STATUS "  C++ compiler:   ${CMAKE_CXX_COMPILER}")
message(STATUS "")
message(STATUS "  Features:")
message(STATUS "    ISP:          ${ENABLE_ISP}")
message(STATUS "    WebSocket:    ${ENABLE_WEBSOCKETS}")
message(STATUS "    live555:      ${ENABLE_LIVE555}")
message(STATUS "    RTSP server:  ${ENABLE_RTSP_SERVER}")
message(STATUS "    Iceoryx:      ${ENABLE_ICEORYX}")
message(STATUS "    MP4 Record:   ${ENABLE_MP4_RECORD}")
message(STATUS "    WebRTC:       ${ENABLE_WEBRTC}")
message(STATUS "    ROS2:         ${ENABLE_ROS2}")
message(STATUS "")
message(STATUS "  Source files:   ${VIDEO_SOURCES}")
message(STATUS "  Link libraries: ${ALL_LIBS}")
message(STATUS "====================================================================")
message(STATUS "")
