/*
 * Copyright (c) 2020-2024, T.Kro
 *
 * Permission to use, copy, modify, and/or distribute this software
 * for any purpose with or without fee is hereby granted, provided
 * that the above copyright notice and this permission notice appear
 * in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL
 * WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE
 * AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT, INDIRECT, OR
 * CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
 * LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT,
 * NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN
 * CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 *  Author: T.Kro <t.kro@outlook.com>
 */

#ifndef GORILLA_DDS_FASTRTPS_FASTRTPS_SERVICE_HPP_
#define GORILLA_DDS_FASTRTPS_FASTRTPS_SERVICE_HPP_
  
#include <utility>
#include <thread>
#include <unordered_set>
#include <string>
#include <mutex>
#include "fastrtps/fastrtps_all.h"
#include "fastrtps/build_participant.hpp"
#include "fastrtps/safe_queue.hpp"

namespace gorilla_srv_rtps
{
const int kHistoryQosDepth = 3;
const int kLimitQosMaxSamples = 3;
const int kLimitQosAllocatedSamples = 3;
const uint8_t kWaitForUnreadSamplesTimeout = 30; // seconds

// 类型注册跟踪表（使用静态集合避免重复注册）
inline std::unordered_set<std::string>& getRegisteredTypesTable()
{
  static std::unordered_set<std::string> registered_types;
  return registered_types;
}

// 获取类型注册表的互斥锁
inline std::mutex& getTypeRegistryMutex()
{
  static std::mutex mutex;
  return mutex;
}

// 检查并注册类型的辅助函数
inline bool ensureTypeRegistered(eprosima::fastrtps::Participant* participant,
                                eprosima::fastdds::dds::TopicDataType* topic_data_type)
{
  if (!topic_data_type || !participant)
    return false;

  std::string type_name = topic_data_type->getName();

  // 添加锁，避免多线程竞争
  std::unique_lock<std::mutex> lock(getTypeRegistryMutex());

  // 检查是否已经注册过
  auto& registered_table = getRegisteredTypesTable();
  if (registered_table.find(type_name) != registered_table.end())
  {
    return true;  // 已经注册，直接返回成功
  }

  // 尝试注册类型
  eprosima::fastrtps::Domain::registerType(participant, topic_data_type);
  registered_table.insert(type_name);
  return true;
}

class PubListener : public eprosima::fastrtps::PublisherListener
{
public:
  PubListener() = default;
  ~PubListener() override = default;
  bool isReady() const { return matched_; }

private:
  void onPublicationMatched(eprosima::fastrtps::Publisher *, eprosima::fastrtps::rtps::MatchingInfo &info) override
  {
    matched_ = info.status == eprosima::fastrtps::rtps::MATCHED_MATCHING;
  }

  bool matched_ = false;
};

template <typename Request, typename Response>
class SubListener : public eprosima::fastrtps::SubscriberListener
{
private:
  using CallBack = std::function<void(Request &, Response &)>;

public:
  explicit SubListener(CallBack callback) : callback_(callback), pub_listener_(nullptr), publisher_(nullptr) {};

  ~SubListener() override = default;

  void Set(PubListener *pub_listener, eprosima::fastrtps::Publisher *publisher)
  {
    pub_listener_ = pub_listener;
    publisher_ = publisher;
  }

  ThreadSafeQueue<std::pair<Request, eprosima::fastrtps::SampleInfo_t>> queue;

  void onNewDataMessage(eprosima::fastrtps::Subscriber *sub) override
  {
    eprosima::fastrtps::SampleInfo_t info;
    if (sub->takeNextData((void *)&data_, &info))
    {
      if (info.sampleKind == eprosima::fastrtps::rtps::ALIVE)
      {
        queue.enqueue({data_, info});
      }
    }
  }

  CallBack callback_;

private:
  PubListener *pub_listener_;
  eprosima::fastrtps::Publisher *publisher_;
  Request data_;
};

template <typename Request, typename Response>
class Server
{
private:
  using CallBack = std::function<void(Request &, Response &)>;

public:
  Server(const std::string &topic_name, CallBack &&callback, eprosima::fastdds::dds::TopicDataType *request_topic_data_type,
         eprosima::fastdds::dds::TopicDataType *response_topic_data_type)
      : sub_listener_(std::forward<CallBack>(callback))
  {
    participant_ = gorilla_rtps::BuildParticipant::GetInstance().Participant();
    if (!participant_)
      abort();

    // 检查并注册类型，避免重复注册
    ensureTypeRegistered(participant_, response_topic_data_type);
    ensureTypeRegistered(participant_, request_topic_data_type);

    eprosima::fastrtps::PublisherAttributes publisher_attributes;
    publisher_attributes.topic.topicKind = eprosima::fastrtps::rtps::NO_KEY;
    publisher_attributes.topic.topicDataType = response_topic_data_type->getName();
    publisher_attributes.topic.topicName = topic_name + "_response";
    publisher_attributes.topic.historyQos.kind = eprosima::fastrtps::KEEP_LAST_HISTORY_QOS;
    publisher_attributes.topic.historyQos.depth = kHistoryQosDepth;
    publisher_attributes.topic.resourceLimitsQos.max_samples = kLimitQosMaxSamples;
    publisher_attributes.topic.resourceLimitsQos.allocated_samples = kLimitQosAllocatedSamples;
    publisher_attributes.qos.m_reliability.kind = eprosima::fastrtps::RELIABLE_RELIABILITY_QOS;

    publisher_ = eprosima::fastrtps::Domain::createPublisher(participant_, publisher_attributes, (eprosima::fastrtps::PublisherListener *)&pub_listener_);
    if (!publisher_)
      abort();

    eprosima::fastrtps::SubscriberAttributes subscriber_attributes;
    subscriber_attributes.topic.topicKind = eprosima::fastrtps::rtps::NO_KEY;
    subscriber_attributes.topic.topicDataType = request_topic_data_type->getName();
    subscriber_attributes.topic.topicName = topic_name + "_request";
    subscriber_attributes.topic.historyQos.kind = eprosima::fastrtps::KEEP_LAST_HISTORY_QOS;
    subscriber_attributes.topic.historyQos.depth = kHistoryQosDepth;
    subscriber_attributes.topic.resourceLimitsQos.max_samples = kLimitQosMaxSamples;
    subscriber_attributes.topic.resourceLimitsQos.allocated_samples = kLimitQosAllocatedSamples;
    subscriber_attributes.qos.m_reliability.kind = eprosima::fastrtps::RELIABLE_RELIABILITY_QOS;
    subscriber_attributes.qos.m_durability.kind = eprosima::fastrtps::VOLATILE_DURABILITY_QOS;

    std::thread{std::bind(&Server::WorkerThread, this)}.detach();
    subscriber_ = eprosima::fastrtps::Domain::createSubscriber(participant_, subscriber_attributes, (eprosima::fastrtps::SubscriberListener *)&sub_listener_);
    if (!subscriber_)
      abort();

    sub_listener_.Set(&pub_listener_, publisher_);
  }

private:
  eprosima::fastrtps::Participant *participant_ = nullptr;
  eprosima::fastrtps::Publisher *publisher_ = nullptr;
  eprosima::fastrtps::Subscriber *subscriber_ = nullptr;
  SubListener<Request, Response> sub_listener_;
  PubListener pub_listener_;

  void WorkerThread()
  {
    while (true)
    {
      std::pair<Request, eprosima::fastrtps::SampleInfo_t> pair;
      if (sub_listener_.queue.dequeue(pair))
      {
        Response response;
        sub_listener_.callback_(pair.first, response);
        if (pub_listener_.isReady())
        {
          publisher_->write(&response);
        }
      }
    }
  }
};

template <typename Request, typename Response>
class Client
{
public:
  Client(const std::string &topic_name, eprosima::fastdds::dds::TopicDataType *request_topic_data_type,
         eprosima::fastdds::dds::TopicDataType *response_topic_data_type)
  {
    participant_ = gorilla_rtps::BuildParticipant::GetInstance().Participant();
    if (!participant_)
      abort();

    // 检查并注册类型，避免重复注册
    ensureTypeRegistered(participant_, request_topic_data_type);

    eprosima::fastrtps::PublisherAttributes publisher_attributes;
    publisher_attributes.topic.topicKind = eprosima::fastrtps::rtps::NO_KEY;
    publisher_attributes.topic.topicDataType = request_topic_data_type->getName();
    publisher_attributes.topic.topicName = topic_name + "_request";
    publisher_attributes.topic.historyQos.kind = eprosima::fastrtps::KEEP_LAST_HISTORY_QOS;
    publisher_attributes.topic.historyQos.depth = kHistoryQosDepth;
    publisher_attributes.topic.resourceLimitsQos.max_samples = kLimitQosMaxSamples;
    publisher_attributes.topic.resourceLimitsQos.allocated_samples = kLimitQosAllocatedSamples;
    publisher_attributes.qos.m_reliability.kind = eprosima::fastrtps::RELIABLE_RELIABILITY_QOS;

    publisher_ = eprosima::fastrtps::Domain::createPublisher(participant_, publisher_attributes, (eprosima::fastrtps::PublisherListener *)&pub_listener_);
    if (!publisher_)
      abort();

    // 检查并注册类型，避免重复注册
    ensureTypeRegistered(participant_, response_topic_data_type);

    eprosima::fastrtps::SubscriberAttributes subscriber_attributes;
    subscriber_attributes.topic.topicKind = eprosima::fastrtps::rtps::NO_KEY;
    subscriber_attributes.topic.topicDataType = response_topic_data_type->getName();
    subscriber_attributes.topic.topicName = topic_name + "_response";
    subscriber_attributes.topic.historyQos.kind = eprosima::fastrtps::KEEP_LAST_HISTORY_QOS;
    subscriber_attributes.topic.historyQos.depth = kHistoryQosDepth;
    subscriber_attributes.topic.resourceLimitsQos.max_samples = kLimitQosMaxSamples;
    subscriber_attributes.topic.resourceLimitsQos.allocated_samples = kLimitQosAllocatedSamples;
    subscriber_attributes.qos.m_reliability.kind = eprosima::fastrtps::RELIABLE_RELIABILITY_QOS;
    subscriber_attributes.qos.m_durability.kind = eprosima::fastrtps::VOLATILE_DURABILITY_QOS;

    subscriber_ = eprosima::fastrtps::Domain::createSubscriber(participant_, subscriber_attributes, (eprosima::fastrtps::SubscriberListener *)&sub_listener_);
    if (!subscriber_)
      abort();
  }

  bool Call(const Request &request, Response *response)
  {
    bool blocks_result = false;

    if (!IsReady())
      return blocks_result;

    while (subscriber_->get_unread_count() > 0)
    {
      subscriber_->takeNextData((void *)response, &info_);
    }
    publisher_->write((void *)&request);

    do
    {
      blocks_result = subscriber_->wait_for_unread_samples({kWaitForUnreadSamplesTimeout, 0});
      subscriber_->takeNextData((void *)response, &info_);
    } while (info_.sampleKind != eprosima::fastrtps::rtps::ALIVE);

    return blocks_result;
  }

private:
  eprosima::fastrtps::Participant *participant_ = nullptr;
  eprosima::fastrtps::Publisher *publisher_ = nullptr;
  eprosima::fastrtps::Subscriber *subscriber_ = nullptr;
  eprosima::fastrtps::SampleInfo_t info_;

  bool IsReady() const { return sub_listener_.IsReady() && pub_listener_.IsReady(); }

  class PubListener : public eprosima::fastrtps::PublisherListener
  {
  public:
    PubListener() = default;
    ~PubListener() override = default;
    bool IsReady() const { return matched_; }
    void onPublicationMatched(eprosima::fastrtps::Publisher *, eprosima::fastrtps::rtps::MatchingInfo &info) override
    {
      matched_ = info.status == eprosima::fastrtps::rtps::MATCHED_MATCHING;
    }

  private:
    bool matched_ = false;
  } pub_listener_;

  class SubListener : public eprosima::fastrtps::SubscriberListener
  {
  public:
    explicit SubListener() = default;
    ~SubListener() override = default;
    bool IsReady() const { return matched_; }

    void onSubscriptionMatched(eprosima::fastrtps::Subscriber *, eprosima::fastrtps::rtps::MatchingInfo &info) override
    {
      matched_ = info.status == eprosima::fastrtps::rtps::MATCHED_MATCHING;
    }

  private:
    bool matched_ = false;
  } sub_listener_;
};

}  // gorilla_rtps

#endif // GORILLA_DDS_FASTRTPS_FASTRTPS_SERVICE_H_
