// ai_result_subscriber.cpp
// 独立的 DDS 订阅验证程序：订阅 "AiResultTopic"，把收到的每条 AIResult 打印到 stdout。
// 与 video（发布端）一起放在板子上跑，用于端到端验证测距结果是否正确发出。
// Topic: "AiResultTopic"，domain_id = 0，QoS: BEST_EFFORT + history depth 30。
#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>

#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/subscriber/Subscriber.hpp>
#include <fastdds/dds/subscriber/DataReader.hpp>
#include <fastdds/dds/subscriber/qos/DataReaderQos.hpp>
#include <fastdds/dds/subscriber/DataReaderListener.hpp>
#include <fastdds/dds/subscriber/SampleInfo.hpp>
#include <fastdds/dds/topic/Topic.hpp>
#include <fastdds/dds/topic/qos/TopicQos.hpp>
#include <fastdds/dds/core/status/SubscriptionMatchedStatus.hpp>

#include "AIResultPubSubTypes.h"

using namespace eprosima::fastdds::dds;

class SubListener : public DataReaderListener
{
public:
    void on_data_available(DataReader *reader) override
    {
        AIResult msg;
        SampleInfo info;
        while (reader->take_next_sample(&msg, &info) == ReturnCode_t::RETCODE_OK)
        {
            if (!info.valid_data)
            {
                continue;
            }
            std::cout << "[AIResult] ts=" << msg.timestamp()
                      << " count=" << msg.count()
                      << std::endl;
            for (const auto &o : msg.observations())
            {
                std::cout << "    obs: label=" << o.label()
                          << " score=" << std::fixed << std::setprecision(3) << o.score()
                          << " box=[" << o.xmin() << "," << o.ymin()
                          << "," << o.xmax() << "," << o.ymax() << "]"
                          << " flag=" << o.flag()
                          << " dist=" << std::setprecision(1) << o.physical_distance() << "cm"
                          << " left=" << o.left_distance()
                          << " right=" << o.right_distance()
                          << " len=" << o.length()
                          << " bl=(" << o.bl_x() << "," << o.bl_y() << "," << o.bl_z() << ")"
                          << " br=(" << o.br_x() << "," << o.br_y() << "," << o.br_z() << ")"
                          << std::endl;
            }
        }
    }

    void on_subscription_matched(DataReader *, const SubscriptionMatchedStatus &info) override
    {
        if (info.current_count_change == 1)
        {
            std::cout << "[Sub] matched with a publisher." << std::endl;
        }
        else if (info.current_count_change == -1)
        {
            std::cout << "[Sub] unmatched from a publisher." << std::endl;
        }
    }
};

int main()
{
    std::cout << "Starting AiResultSubscriber (topic=AiResultTopic, domain=0)..." << std::endl;

    // 1. DomainParticipant
    DomainParticipantQos pqos = PARTICIPANT_QOS_DEFAULT;
    pqos.name("AiResultSubscriber");
    DomainParticipant *participant =
        DomainParticipantFactory::get_instance()->create_participant(0, pqos);
    if (!participant)
    {
        std::cerr << "Failed to create participant." << std::endl;
        return 1;
    }

    // 2. 注册类型
    TypeSupport type(new AIResultPubSubType());
    if (participant->register_type(type) != eprosima::fastrtps::types::ReturnCode_t::RETCODE_OK)
    {
        std::cerr << "Failed to register type." << std::endl;
        return 1;
    }

    // 3. Subscriber
    SubscriberQos subqos = SUBSCRIBER_QOS_DEFAULT;
    Subscriber *subscriber = participant->create_subscriber(subqos);
    if (!subscriber)
    {
        std::cerr << "Failed to create subscriber." << std::endl;
        return 1;
    }

    // 4. Topic（必须与发布者一致）
    TopicQos tqos = TOPIC_QOS_DEFAULT;
    Topic *topic = participant->create_topic("AiResultTopic", type.get_type_name(), tqos);
    if (!topic)
    {
        std::cerr << "Failed to create topic." << std::endl;
        return 1;
    }

    // 5. DataReader（BEST_EFFORT，深度 30）
    DataReaderQos rqos = DATAREADER_QOS_DEFAULT;
    rqos.reliability().kind = BEST_EFFORT_RELIABILITY_QOS;
    rqos.history().depth = 30;

    SubListener listener;
    DataReader *reader = subscriber->create_datareader(topic, rqos, &listener);
    if (!reader)
    {
        std::cerr << "Failed to create data reader." << std::endl;
        return 1;
    }

    std::cout << "Subscriber running. Waiting for AI results..." << std::endl;
    std::cout << "Press Enter to stop." << std::endl;
    std::cin.ignore();

    // 清理资源
    subscriber->delete_datareader(reader);
    participant->delete_subscriber(subscriber);
    participant->delete_topic(topic);
    DomainParticipantFactory::get_instance()->delete_participant(participant);

    std::cout << "AiResultSubscriber stopped." << std::endl;
    return 0;
}
