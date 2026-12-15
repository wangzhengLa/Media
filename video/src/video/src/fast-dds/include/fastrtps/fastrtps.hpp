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

#ifndef GORILLA_DDS_FASTRTPS_FASTRTPS_H_
#define GORILLA_DDS_FASTRTPS_FASTRTPS_H_

#include <utility>
#include <thread>
#include <algorithm>
#include <iostream>
#include <unordered_set>
#include <string>
#include <mutex>
#include <atomic>
#include "fastrtps/fastrtps_all.h"
#include "fastdds/rtps/transport/UDPv4TransportDescriptor.h"
#include "fastdds/rtps/transport/shared_mem/SharedMemTransportDescriptor.h"
#include "fastdds/rtps/transport/TCPv4TransportDescriptor.h"
#include "fastrtps/utils/IPLocator.h"
#include "fastrtps/build_participant.hpp"
#include "fastrtps/safe_queue.hpp"

// #define data_shared 1

namespace gorilla_rtps
{
const int kHistoryQosDepth = 3;
const int kLimitQosMaxSamples = 3;
const int kLimitQosAllocatedSamples = 3;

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
class Publisher
{
public:
  Publisher(const std::string &topic_name, eprosima::fastdds::dds::TopicDataType *topic_data_type)
  {
    if (topic_data_type == nullptr)
      abort();

    participant_ = BuildParticipant::GetInstance().Participant();
    if (!participant_)
      abort();

    // 检查并注册类型，避免重复注册
    ensureTypeRegistered(participant_, topic_data_type);

    eprosima::fastrtps::PublisherAttributes attributes;
    attributes.topic.topicDataType = topic_data_type->getName();
    attributes.topic.topicName = topic_name;
    attributes.topic.historyQos.kind = eprosima::fastrtps::KEEP_LAST_HISTORY_QOS; // KEEP_ALL_HISTORY_QOS
    attributes.topic.historyQos.depth = kHistoryQosDepth;
    attributes.topic.resourceLimitsQos.max_samples = kLimitQosMaxSamples;
    attributes.topic.resourceLimitsQos.allocated_samples = kLimitQosAllocatedSamples;
    attributes.qos.m_reliability.kind = eprosima::fastrtps::RELIABLE_RELIABILITY_QOS;
    attributes.qos.m_publishMode.kind = eprosima::fastrtps::SYNCHRONOUS_PUBLISH_MODE;

#ifdef data_shared
    attributes.qos.m_durability.kind = eprosima::fastrtps::TRANSIENT_LOCAL_DURABILITY_QOS;
    attributes.qos.data_sharing.automatic();
#endif

    publisher_ = eprosima::fastrtps::Domain::createPublisher(participant_, attributes, (eprosima::fastrtps::PublisherListener *)&listener_);
    if (!publisher_)
      abort();
  }

  // [video vendored patch] 析构时先从 participant 注销 writer。否则 Fast-DDS 后台接收
  // 线程仍可能对已释放的 listener_ 触发 onWriterMatched（UAF）——在 video 的
  // StartAI/StopAI 生命周期里必现（perip_ai_node 从不销毁 Publisher 故未暴露）。
  ~Publisher()
  {
    if (publisher_)
    {
      eprosima::fastrtps::Domain::removePublisher(publisher_);
      publisher_ = nullptr;
    }
  }

  void publish(void *data) { publisher_->write(data); }

private:
  eprosima::fastrtps::Participant *participant_ = nullptr;
  eprosima::fastrtps::Publisher *publisher_ = nullptr;

  class PubListener : public eprosima::fastrtps::PublisherListener
  {
  public:
    PubListener() = default;
    ~PubListener() override = default;
    void onPublicationMatched(eprosima::fastrtps::Publisher *, eprosima::fastrtps::rtps::MatchingInfo &info) override
    {
      // if (info.status == eprosima::fastrtps::rtps::MATCHED_MATCHING) {
      //   std::cout << "Publisher matched..." << std::endl;
      // } else {
      //   std::cout << "Publisher unmatched..." << std::endl;
      // }
    }
  } listener_;
};

template <typename T>
class SubListener : public eprosima::fastrtps::SubscriberListener
{
public:
  ThreadSafeQueue<std::pair<T, eprosima::fastrtps::SampleInfo_t>> queue;
  explicit SubListener() {};
  ~SubListener() override = default;

  void onSubscriptionMatched(eprosima::fastrtps::Subscriber *, eprosima::fastrtps::rtps::MatchingInfo &info) override
  {
    // if (info.status == eprosima::fastrtps::rtps::MATCHED_MATCHING)
    // {
    //   std::cout << "Subscriber matched." << std::endl;
    // }
    // else
    // {
    //   std::cout << "Subscriber unmatched." << std::endl;
    // }
  }

  void onNewDataMessage(eprosima::fastrtps::Subscriber *sub) override
  {
    eprosima::fastrtps::SampleInfo_t info;
    if (sub->takeNextData((void *)&data_, &info))
    {
      if (info.sampleKind == eprosima::fastrtps::rtps::ALIVE)
        queue.enqueue({data_, info});
    }
  }

private:
  T data_;
};

template <typename T>
class Subscriber
{
private:
  using CallBack = std::function<void(T &)>;

public:
  Subscriber(const std::string &topic_name, CallBack &&callback, eprosima::fastdds::dds::TopicDataType *topic_data_type)
      : callback_(callback)
  {
    if (topic_data_type == nullptr)
      abort();

    participant_ = BuildParticipant::GetInstance().Participant();
    if (!participant_)
      abort();

    // 检查并注册类型，避免重复注册
    ensureTypeRegistered(participant_, topic_data_type);

    eprosima::fastrtps::SubscriberAttributes attributes;
    attributes.topic.topicDataType = topic_data_type->getName();
    attributes.topic.topicName = topic_name;
    attributes.topic.historyQos.kind = eprosima::fastrtps::KEEP_LAST_HISTORY_QOS; // KEEP_ALL_HISTORY_QOS
    attributes.topic.historyQos.depth = kHistoryQosDepth;
    attributes.topic.resourceLimitsQos.max_samples = kLimitQosMaxSamples;
    attributes.topic.resourceLimitsQos.allocated_samples = kLimitQosAllocatedSamples;
    attributes.qos.m_reliability.kind = eprosima::fastrtps::RELIABLE_RELIABILITY_QOS;
    attributes.qos.m_durability.kind = eprosima::fastrtps::VOLATILE_DURABILITY_QOS;

#ifdef data_shared
    attributes.qos.data_sharing.automatic();
#endif

    worker_thread_ = std::thread{std::bind(&Subscriber::WorkerThread, this)};

    subscriber_ = eprosima::fastrtps::Domain::createSubscriber(participant_, attributes, (eprosima::fastrtps::SubscriberListener *)&listener_);
    if (!subscriber_)
      abort();
  }

  // [video vendored patch] 析构时：(1) 先从 participant 注销 reader，停止 Fast-DDS
  // 后台线程再回调 listener_（onNewDataMessage/onSubscriptionMatched），否则 listener_
  // 释放后仍被访问 → UAF；(2) 再 stop+join 我们自己的 worker 线程。
  ~Subscriber()
  {
    if (subscriber_)
    {
      eprosima::fastrtps::Domain::removeSubscriber(subscriber_);
      subscriber_ = nullptr;
    }
    running_.store(false, std::memory_order_release);
    listener_.queue.shutdown();
    if (worker_thread_.joinable())
      worker_thread_.join();
  }

private:
  eprosima::fastrtps::Participant *participant_ = nullptr;
  eprosima::fastrtps::Subscriber *subscriber_ = nullptr;
  SubListener<T> listener_;
  CallBack callback_;
  std::atomic<bool> running_{true};
  std::thread worker_thread_;

  void WorkerThread()
  {
    while (running_.load(std::memory_order_acquire))
    {
      std::pair<T, eprosima::fastrtps::SampleInfo_t> pair;
      if (listener_.queue.dequeue(pair))
      {
        callback_(pair.first);
      }
      else
      {
        break;  // queue 已 shutdown
      }
    }
  }
};

}  // gorilla_rtps

#endif // GORILLA_DDS_FASTRTPS_FASTRTPS_H_
