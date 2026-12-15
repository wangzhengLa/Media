// ai_result_receiver.cpp
//
// 独立的 DDS 接收端探针：只订阅 video 发布的 AI 推理 + 测距结果，
// 不订阅 MCU 的 /OdomMsg_topic。收到消息后把每个字段打印出来，用于
// 验证 video 端发布的 /AiObsParamMsg_topic 与 /PictureInfoMsg_topic
// 字段是否正确、协议是否与 perip_ai_node 对齐。
//
// 用法：
//   ./ai_result_receiver            # 一直运行，打印收到的每条消息
//   ./ai_result_receiver --stats 5  # 每 5 秒打一次计数统计（默认 1 秒）
//
// 退出：Ctrl-C

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>

#include "fastrtps/fastrtps.hpp"
#include "perip_ai/AiObsParamMsg/AiObsParamMsgPubSubTypes.h"
#include "perip_ai/PictureInfo/PictureInfoPubSubTypes.h"

namespace {

constexpr char kAiObsTopic[] = "/AiObsParamMsg_topic";
constexpr char kPicInfoTopic[] = "/PictureInfoMsg_topic";

std::mutex g_print_mtx;

// 串行化打印，避免两个订阅线程的输出交错
void locked_print(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    std::lock_guard<std::mutex> lk(g_print_mtx);
    vprintf(fmt, ap);
    fflush(stdout);
    va_end(ap);
}

} // namespace

class AiResultReceiver
{
public:
    AiResultReceiver() = default;
    ~AiResultReceiver() = default;
    AiResultReceiver(const AiResultReceiver &) = delete;
    AiResultReceiver &operator=(const AiResultReceiver &) = delete;

    bool init()
    {
        namespace ph = std::placeholders;

        try
        {
            auto ai_cb = std::bind(&AiResultReceiver::onAiObs, this, ph::_1);
            ai_obs_sub_ = std::make_shared<gorilla_rtps::Subscriber<dds::AiObsParamMsg>>(
                kAiObsTopic, ai_cb, new dds::AiObsParamMsgPubSubType());

            auto pic_cb = std::bind(&AiResultReceiver::onPictureInfo, this, ph::_1);
            pic_info_sub_ = std::make_shared<gorilla_rtps::Subscriber<dds::PictureInfoMsg>>(
                kPicInfoTopic, pic_cb, new dds::PictureInfoMsgPubSubType());
        }
        catch (const std::exception &e)
        {
            locked_print("[receiver] init exception: %s\n", e.what());
            return false;
        }

        locked_print("[receiver] DDS subscribers ready:\n");
        locked_print("  - subscribed: %s\n", kAiObsTopic);
        locked_print("  - subscribed: %s\n", kPicInfoTopic);
        locked_print("  - (NOT subscribing to /OdomMsg_topic)\n");
        locked_print("[receiver] waiting for messages... (Ctrl-C to quit)\n");
        return true;
    }

    // 周期性打印统计，确认进程存活
    void runStatsLoop(int interval_sec)
    {
        uint64_t last_ai = 0, last_pic = 0;
        while (running_)
        {
            std::this_thread::sleep_for(std::chrono::seconds(interval_sec));
            uint64_t ai = ai_count_.load();
            uint64_t pic = pic_count_.load();
            locked_print("[receiver] stats: AiObs=%llu (+%llu/s)  PictureInfo=%llu (+%llu/s)\n",
                         (unsigned long long)ai, (unsigned long long)(ai - last_ai),
                         (unsigned long long)pic, (unsigned long long)(pic - last_pic));
            last_ai = ai;
            last_pic = pic;
        }
    }

    void stop() { running_ = false; }

private:
    void onAiObs(const dds::AiObsParamMsg &msg)
    {
        uint64_t seq = ++ai_count_;
        const auto &obs = msg.aiObsInfo();
        locked_print(
            "\n===== [AiObs #%llu] timestamp=%llu  pose(x=%.4f y=%.4f theta=%.4f)  obs_count=%zu =====\n",
            (unsigned long long)seq,
            (unsigned long long)msg.timestamp(),
            msg.pose().x(), msg.pose().y(), msg.pose().theta(),
            obs.size());

        for (size_t i = 0; i < obs.size(); ++i)
        {
            const auto &o = obs[i];
            const auto &contour = o.contour();
            if (!contour.empty())
            {
                // model_id == 2 (线/线缆)：走 contour，只有 bottom_left 等点
                locked_print("  obs[%zu] aiModeType=%u obsType=%u score=%.4f contour_points=%zu\n",
                             i, (unsigned)o.aiModeType(), (unsigned)o.obsType(),
                             o.score(), contour.size());
                for (size_t j = 0; j < contour.size(); ++j)
                {
                    locked_print("    pt[%zu] = (x=%.4f, y=%.4f, z=%.4f)\n",
                                 j, contour[j].x(), contour[j].y(), contour[j].z());
                }
            }
            else
            {
                // 普通障碍：leftCoor / rightCoor（米）
                locked_print(
                    "  obs[%zu] aiModeType=%u obsType=%u score=%.4f "
                    "left=(x=%.4f y=%.4f z=%.4f) right=(x=%.4f y=%.4f z=%.4f)\n",
                    i, (unsigned)o.aiModeType(), (unsigned)o.obsType(), o.score(),
                    o.leftCoor().x(), o.leftCoor().y(), o.leftCoor().z(),
                    o.rightCoor().x(), o.rightCoor().y(), o.rightCoor().z());
            }
        }
    }

    void onPictureInfo(const dds::PictureInfoMsg &msg)
    {
        uint64_t seq = ++pic_count_;
        locked_print(
            "\n##### [PictureInfo #%llu] time=%llu  %hux%hu  "
            "odom(x=%.4f y=%.4f theta=%.4f)  pitch=%.4f roll=%.4f #####\n",
            (unsigned long long)seq,
            (unsigned long long)msg.time(),
            msg.height(), msg.width(),
            msg.odom().x(), msg.odom().y(), msg.odom().theta(),
            msg.pitch(), msg.roll());
    }

    std::shared_ptr<gorilla_rtps::Subscriber<dds::AiObsParamMsg>> ai_obs_sub_;
    std::shared_ptr<gorilla_rtps::Subscriber<dds::PictureInfoMsg>> pic_info_sub_;
    std::atomic<uint64_t> ai_count_{0};
    std::atomic<uint64_t> pic_count_{0};
    std::atomic<bool> running_{true};
};

int main(int argc, char *argv[])
{
    int stats_interval = 1;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--stats") == 0 && i + 1 < argc)
            stats_interval = std::atoi(argv[++i]);
    }
    if (stats_interval < 1)
        stats_interval = 1;

    AiResultReceiver receiver;
    if (!receiver.init())
    {
        fprintf(stderr, "[receiver] init failed\n");
        return 1;
    }

    receiver.runStatsLoop(stats_interval);
    return 0;
}
