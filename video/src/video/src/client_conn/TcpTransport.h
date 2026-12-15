#pragma once
#include "Poll.h"
#include "Buffer.h"
#include <atomic>

namespace client_conn
{

    class TcpTransport
    {
    public:
        TcpTransport(int fd, const readCallBackFunc &func1, const socketEventFunc &func2);
        ~TcpTransport();

        bool isActive() const { return isActive_; }
        void writeToBuf(const char *data, size_t len);
        size_t writeDirect(const std::string &data);

    private:
        int sockfd_;
        std::atomic<bool> isActive_;
        Poll *pollInst_;
        Buffer buffer_;
        readCallBackFunc readcb_;
        socketEventFunc closecb_;

    private:
        void initClientSocket();
        void socketUpdate(int events);
        void setSocketNonBlock();
        void setSocketKeepAlive(bool use);
        void setSocketNoDelay();
        ssize_t read();
        ssize_t write();
        bool needOperLater();
        void closeClient();
    };

} // namespace client_conn;
