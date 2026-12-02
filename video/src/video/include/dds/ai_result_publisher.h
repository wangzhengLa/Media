#pragma once

#include <cstdint>
#include <vector>
#include <memory>

#include "data_type.h"  // DetectionResult

namespace eprosima {
namespace fastdds {
namespace dds {
class DomainParticipant;
class Publisher;
class Topic;
class DataWriter;
class TypeSupport;
}  // namespace dds
}  // namespace fastdds
}  // namespace eprosima

namespace video {

// AI 测距结果的 DDS 发布器封装。
// 内部用原生 Fast-DDS API 建好 Participant/Publisher/Topic/DataWriter，
// 对外只暴露 publish()，把一帧的所有 DetectionResult 打包成一条 AIResult 消息发出去。
// Topic: "AiResultTopic"，domain_id = 0，QoS: BEST_EFFORT + history depth 30。
class AiResultPublisher
{
public:
    AiResultPublisher();
    ~AiResultPublisher();

    // 初始化 DDS 发布链路（Participant/Publisher/Topic/DataWriter）。
    // 成功返回 true；失败打日志并返回 false（此时 publish 为空操作）。
    bool init();

    // 发布一帧的测距结果。timestamp_us 为帧时间戳（微秒），无则传当前时间。
    // results 为空时不发送。
    void publish(const std::vector<DetectionResult> &results, uint64_t timestamp_us);

    // 释放 DDS 资源。析构时也会调用，可显式提前调用。
    void release();

private:
    eprosima::fastdds::dds::DomainParticipant *participant_;
    eprosima::fastdds::dds::Publisher *publisher_;
    eprosima::fastdds::dds::Topic *topic_;
    eprosima::fastdds::dds::DataWriter *writer_;
    std::shared_ptr<eprosima::fastdds::dds::TypeSupport> type_;
    bool initialized_;
};

}  // namespace video
