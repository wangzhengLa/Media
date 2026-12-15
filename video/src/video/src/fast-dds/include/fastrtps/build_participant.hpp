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

#ifndef GORILLA_DDS_FASTRTPS_BUILD_PARTICIPANT_HPP_
#define GORILLA_DDS_FASTRTPS_BUILD_PARTICIPANT_HPP_

#include <utility>
#include "fastrtps/fastrtps_all.h"
#include "fastdds/rtps/transport/UDPv4TransportDescriptor.h"
#include "fastdds/rtps/transport/shared_mem/SharedMemTransportDescriptor.h"
#include "fastdds/rtps/transport/TCPv4TransportDescriptor.h"
#include "fastrtps/utils/IPLocator.h"

namespace gorilla_rtps {

namespace
{
  constexpr char kDefaultParticipantName[] = "global_participant";
  constexpr char kWANAddress[] = "127.0.0.1";
}

class BuildParticipant
{
public:
  static BuildParticipant &GetInstance()
  {
    static BuildParticipant instance;
    return instance;
  }

  eprosima::fastrtps::Participant *Participant()
  {
    return participant_;
  }

private:
  BuildParticipant()
  {
    eprosima::fastrtps::ParticipantAttributes attr;

    // Participant 基本信息
    attr.rtps.setName(kDefaultParticipantName);

    // Discovery（最小配置）
    attr.rtps.builtin.discovery_config.discoveryProtocol = eprosima::fastrtps::rtps::DiscoveryProtocol_t::SIMPLE;
    attr.rtps.builtin.metatrafficMulticastLocatorList.clear();
    attr.rtps.builtin.discovery_config.use_SIMPLE_EndpointDiscoveryProtocol = true;
    attr.rtps.builtin.discovery_config.m_simpleEDP.use_PublicationReaderANDSubscriptionWriter = true;
    attr.rtps.builtin.discovery_config.m_simpleEDP.use_PublicationWriterANDSubscriptionReader = true;
    attr.rtps.builtin.discovery_config.leaseDuration = eprosima::fastrtps::c_TimeInfinite;

    // 禁用所有 builtin transports（关键）
    attr.rtps.useBuiltinTransports = false;

    // 只启用 UDPv4 transport
    auto udp = std::make_shared<eprosima::fastdds::rtps::UDPv4TransportDescriptor>();

    // 只监听本地（可选）
    udp->interfaceWhiteList.emplace_back(kWANAddress);

    // 推荐的 buffer 设置（可选）
    // udp->sendBufferSize = 64 * 1024;
    // udp->receiveBufferSize = 64 * 1024;
    // udp->non_blocking_send = true;

    attr.rtps.userTransports.clear();
    attr.rtps.userTransports.push_back(udp);

    // 创建 Participant（单例）
    participant_ = eprosima::fastrtps::Domain::createParticipant(attr);
    if (!participant_)
    {
      abort();
    }
  }

  ~BuildParticipant()
  {
    if (participant_)
    {
      eprosima::fastrtps::Domain::removeParticipant(participant_);
    }
  }

  BuildParticipant(const BuildParticipant &) = delete;
  BuildParticipant &operator=(const BuildParticipant &) = delete;

private:
  eprosima::fastrtps::Participant *participant_{nullptr};
};

} // namespace gorilla_rtps

#endif // GORILLA_DDS_FASTRTPS_BUILD_PARTICIPANT_HPP_
