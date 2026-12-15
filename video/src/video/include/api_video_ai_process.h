#ifndef API_VIDEO_AI_PROCESS_H_
#define API_VIDEO_AI_PROCESS_H_

#include <thread>
#include <memory>
#include <vector>
#include <queue>
#include <mutex>
#include <cstring>
#include <atomic>
#include "log.h"
#include "osp.h"
#include "libyuv.h"
#include "frame_publisher.h"
#include "queue.h"
#include "video_common_defines.h"
#if defined(AM311X_PLATFORM) || defined(AW_PLATFORM)
#include "api_shunzao_ai.h"
#include "distance_detection/detection_processor.h"
// Fast-DDS：AI 推理+测距结果发布（对齐 perip_ai_node 的 /AiObsParamMsg_topic 与 /PictureInfoMsg_topic）
#include "fastrtps/fastrtps.hpp"
#include "perip_mcu/OdomMsg/OdomMsgPubSubTypes.h"
#include "perip_ai/PictureInfo/PictureInfoPubSubTypes.h"
#include "perip_ai/AiObsParamMsg/AiObsParamMsgPubSubTypes.h"
#include <deque>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#endif

#ifdef ENABLE_WEBSOCKETS
#include <turbojpeg.h>
#include <libwebsockets.h>
#include "api_soft_jpeg_encoder.h"
#include "api_websocket_server.h"
#endif

#ifdef ENABLE_ICEORYX
#include "topic_data.hpp"
#include "iceoryx_posh/popo/publisher.hpp"
#endif

#define MAX_AI_FRAME_QUEUE_SIZE (30)

namespace ecovacs
{
        class VideoAI : public video_common::VideoSinkInterface
        {
        public:
                VideoAI();
                ~VideoAI() override;

                static std::unique_ptr<VideoAI> Create(const std::string &models_json_path);

                int32_t Init(const std::string &models_json_path);
                int32_t UnInit();
                int32_t StartAI();
                int32_t StopAI();
                bool AIStarted();

                void OnFrame(video_common::VideoFrameBuffer *frame_buffer) override;
                void AIMemcpy(uint8_t *dst, const uint8_t *src, size_t n);

#ifdef ENABLE_WEBSOCKETS
                void SetJpegParams(int quality = 85, bool enable = true)
                {
                        jpeg_quality_ = quality;
                        enable_jpeg_ = enable;
                }
                void StartWebSocketServer()
                {
                        if (ws_server_)
                                ws_server_->Start();
                }
#endif

        private:
                bool VideoAIProcess();

#if defined(ENABLE_ROS2)
                void publishToROS2(video_common::VideoFrameBuffer *frame);
#endif
#ifdef ENABLE_WEBSOCKETS
                void publishToWebSocket(video_common::VideoFrameBuffer *frame);
#endif
#ifdef ENABLE_ICEORYX
                void publishToIceoryx(video_common::VideoFrameBuffer *frame);
#endif
                void processFrame(video_common::VideoFrameBuffer *frame);
#if defined(AM311X_PLATFORM) || defined(AW_PLATFORM)
                // 初始化测距处理器和去畸变映射表，失败不致命（降级为仅推理）
                bool InitDistanceMeasurement(const std::string &models_json_path);
                // Fast-DDS 收发（移植 perip_ai_node 的 ImageTransfer 模式）：失败不致命，降级为不发布
                bool initDDS();
                void deinitDDS();
                void odomMsgCallback(const dds::OdomMsg &msg);
                bool matchNearestOdom(uint64_t frame_ts_ms, dds::OdomMsg &out);
                void publishPictureInfo(int w, int h, uint64_t frame_ts_ms);
                void publishAiObs(const std::vector<DetectionResult> &results,
                                  uint64_t frame_ts_ms, int model_id);
#endif

                struct FrameBuffer
                {
                        video_common::VideoFrameBuffer *frame;
                };

#if defined(AM311X_PLATFORM) || defined(AW_PLATFORM)
                //  AI 推理引擎（对 RGB24 帧做目标检测）
                std::unique_ptr<ShunzaoAI> shunzao_ai_;
                // 测距处理器：像素坐标 → 物理距离（am311x 与 mr536 共用）
                std::unique_ptr<DetectionProcessor> distance_processor_;
                // Fast-DDS 发布：AI 推理+测距结果 → /AiObsParamMsg_topic，帧元数据 → /PictureInfoMsg_topic
                std::shared_ptr<gorilla_rtps::Publisher> ai_obs_pub_;
                std::shared_ptr<gorilla_rtps::Publisher> pic_info_pub_;
                // 订阅 /OdomMsg_topic，缓存最近里程计用于与图像帧时间戳就近匹配
                std::shared_ptr<gorilla_rtps::Subscriber<dds::OdomMsg>> mcu_odom_sub_;
                std::deque<dds::OdomMsg> odom_deque_;
                std::mutex odom_mutex_;
                bool dds_enabled_ = false;
#endif

                video_common::FramerateController frame_rate_ctl_;
                TIntelliBufHndl frame_buf_hndl_;
                FrameBuffer frame_buf_[MAX_AI_FRAME_QUEUE_SIZE];
                std::mutex api_lock_;
                std::thread ai_thread_;
                std::atomic<bool> ai_started_{false};
                std::atomic<bool> quit_{false};

#if defined(ENABLE_ROS2)
                std::shared_ptr<FramePublisher> frame_pub_node_;
#endif

#ifdef ENABLE_WEBSOCKETS
                std::unique_ptr<JpegEncoder> jpeg_encoder_;
                std::unique_ptr<WebSocketServer> ws_server_;
                int jpeg_quality_;
                bool enable_jpeg_;
                bool jpeg_inited_;
#endif

#ifdef ENABLE_ICEORYX
                std::unique_ptr<iox::popo::Publisher<NV12Frame>> iceoryx_publisher_;
#endif
        };
}

#endif // API_VIDEO_AI_PROCESS_H_