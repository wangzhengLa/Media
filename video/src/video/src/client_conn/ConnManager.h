#pragma once
#include <thread>
#include <deque>
#include <atomic>
#include <mutex>
#include "TcpTransport.h"
#include "client_conn.h"

namespace client_conn
{
    class ConnManager
    {
    public:
        static ConnManager &instance();
        ConnManager(const ConnManager &) = delete;
        ConnManager &operator=(const ConnManager &) = delete;
        void run();
        void stop();
        void writeBuf(const char *data, size_t size);
        void writeToClient(const std::string& data);
        void setClient(const std::string &ip, const uint32_t port) {ip_ = ip; port_ = port;}
        void setReadCallback(const readCallback &func) {userReadCallback_ = func;}

    private:
        ConnManager();
        ~ConnManager();
        void connToClient();
        void readClientCb(const std::string data);
        void closeClientCb(int);

    private:
        uint32_t port_;
        std::string ip_;
        std::atomic<bool> isRun_;
        std::atomic<bool> isConn_;
        std::mutex wrmtx_;
        std::shared_ptr<TcpTransport> tcpPtr_;
        readCallback userReadCallback_;
    };

} // namespace client_conn
