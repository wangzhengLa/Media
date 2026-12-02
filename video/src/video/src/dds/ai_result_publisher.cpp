// ai_result_publisher.cpp
// 用原生 Fast-DDS API 把一帧的所有测距结果（DetectionResult）打包成 AIResult 消息发出去。
// Topic: "AiResultTopic"，domain_id = 0，QoS: BEST_EFFORT + history depth 30。
#include "dds/ai_result_publisher.h"

#include <cmath>
#include <utility>

#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/publisher/Publisher.hpp>
#include <fastdds/dds/publisher/DataWriter.hpp>
#include <fastdds/dds/publisher/qos/DataWriterQos.hpp>
#include <fastdds/dds/topic/Topic.hpp>
#include <fastdds/dds/topic/qos/TopicQos.hpp>

#include "AIResultPubSubTypes.h"
#include "log.h"

namespace video {

namespace dds_impl = eprosima::fastdds::dds;

AiResultPublisher::AiResultPublisher()
    : participant_(nullptr)
    , publisher_(nullptr)
    , topic_(nullptr)
    , writer_(nullptr)
    , initialized_(false)
{
}

AiResultPublisher::~AiResultPublisher()
{
    release();
}

bool AiResultPublisher::init()
{
    if (initialized_)
    {
        return true;
    }

    // 1. DomainParticipant（domain 0）
    dds_impl::DomainParticipantQos pqos = dds_impl::PARTICIPANT_QOS_DEFAULT;
    pqos.name("VideoAiResultPublisher");
    participant_ = dds_impl::DomainParticipantFactory::get_instance()->create_participant(0, pqos);
    if (!participant_)
    {
        ump_error("[AiResultPub] create participant failed");
        return false;
    }

    // 2. 注册 AIResult 类型
    type_ = std::make_shared<dds_impl::TypeSupport>(new AIResultPubSubType());
    if (participant_->register_type(*type_) != eprosima::fastrtps::types::ReturnCode_t::RETCODE_OK)
    {
        ump_error("[AiResultPub] register type failed");
        release();
        return false;
    }

    // 3. Publisher
    dds_impl::PublisherQos pubqos = dds_impl::PUBLISHER_QOS_DEFAULT;
    publisher_ = participant_->create_publisher(pubqos);
    if (!publisher_)
    {
        ump_error("[AiResultPub] create publisher failed");
        release();
        return false;
    }

    // 4. Topic
    dds_impl::TopicQos tqos = dds_impl::TOPIC_QOS_DEFAULT;
    topic_ = participant_->create_topic("AiResultTopic", type_->get_type_name(), tqos);
    if (!topic_)
    {
        ump_error("[AiResultPub] create topic failed");
        release();
        return false;
    }

    // 5. DataWriter（BEST_EFFORT，下游用不到时直接丢，不阻塞 AI 主线程）
    dds_impl::DataWriterQos wqos = dds_impl::DATAWRITER_QOS_DEFAULT;
    wqos.reliability().kind = dds_impl::BEST_EFFORT_RELIABILITY_QOS;
    wqos.history().depth = 3;
    writer_ = publisher_->create_datawriter(topic_, wqos);
    if (!writer_)
    {
        ump_error("[AiResultPub] create datawriter failed");
        release();
        return false;
    }

    initialized_ = true;
    ump_info("[AiResultPub] initialized: topic=AiResultTopic domain=0 qos=BEST_EFFORT depth=3");
    return true;
}

void AiResultPublisher::publish(const std::vector<DetectionResult> &results, uint64_t timestamp_us)
{
    if (!initialized_ || !writer_ || results.empty())
    {
        return;
    }

    AIResult msg;
    msg.timestamp(static_cast<int64_t>(timestamp_us));

    std::vector<AiObservation> obs;
    obs.reserve(results.size());
    for (const auto &r : results)
    {
        // 只发送有效测距结果：距离必须有限且 > 0。
        // 注意：nan <= 0 在 C++ 中恒为 false，必须显式用 isfinite 过滤，否则 nan 会泄漏到下游。
        if (!std::isfinite(r.physical_distance) || r.physical_distance <= 0)
        {
            continue;
        }
        AiObservation o;
        o.timestamp(static_cast<int64_t>(timestamp_us));
        o.label(r.bbox_flag.box.label);
        o.score(static_cast<double>(r.bbox_flag.box.score));
        o.xmin(static_cast<double>(r.bbox_flag.box.xmin));
        o.ymin(static_cast<double>(r.bbox_flag.box.ymin));
        o.xmax(static_cast<double>(r.bbox_flag.box.xmax));
        o.ymax(static_cast<double>(r.bbox_flag.box.ymax));
        o.flag(static_cast<double>(r.bbox_flag.flag));
        o.physical_distance(r.physical_distance);
        o.left_distance(r.left_distance);
        o.right_distance(r.right_distance);
        o.length(r.length);
        o.bl_x(r.camera_coords.bottom_left.x);
        o.bl_y(r.camera_coords.bottom_left.y);
        o.bl_z(r.camera_coords.bottom_left.z);
        o.br_x(r.camera_coords.bottom_right.x);
        o.br_y(r.camera_coords.bottom_right.y);
        o.br_z(r.camera_coords.bottom_right.z);
        obs.push_back(std::move(o));
    }

    if (obs.empty())
    {
        return;  // 本帧没有有效测距结果，不发送
    }
    msg.count(static_cast<int32_t>(obs.size()));
    msg.observations(std::move(obs));

    if (!writer_->write(&msg))
    {
        ump_warn("[AiResultPub] write failed (ts=%llu)",
                 static_cast<unsigned long long>(timestamp_us));
    }
}

void AiResultPublisher::release()
{
    if (publisher_ && writer_)
    {
        publisher_->delete_datawriter(writer_);
    }
    writer_ = nullptr;

    if (participant_ && publisher_)
    {
        participant_->delete_publisher(publisher_);
    }
    publisher_ = nullptr;

    if (participant_ && topic_)
    {
        participant_->delete_topic(topic_);
    }
    topic_ = nullptr;

    if (participant_)
    {
        dds_impl::DomainParticipantFactory::get_instance()->delete_participant(participant_);
    }
    participant_ = nullptr;

    type_.reset();
    initialized_ = false;
}

}  // namespace video
