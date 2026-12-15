#include "TcpTransport.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cassert>
#include <netinet/tcp.h>
#include "log.h"

namespace client_conn
{

    TcpTransport::TcpTransport(int fd, const readCallBackFunc &func1, const socketEventFunc &func2)
        : sockfd_(fd), isActive_(true), pollInst_(Poll::instance()), readcb_(func1), closecb_(func2)
    {
        assert(pollInst_ && readcb_ && closecb_);
        initClientSocket();
        pollInst_->addSocket(sockfd_, std::bind(&TcpTransport::socketUpdate, this, std::placeholders::_1));
    }

    TcpTransport::~TcpTransport()
    {
        LOG("tcp [%d] deconstruct", sockfd_);
        closeClient();
    }

    ssize_t TcpTransport::read()
    {
        char data[2048] = {0};
        ssize_t read_num = ::recv(sockfd_, data, sizeof(data), 0);
        if (read_num < 0)
        {
            if (needOperLater())
            {
                LOG("read operate later [%d] : [%d]", sockfd_, errno);
                return 0;
            }
            else
            {
                LOG("read error [%d]: %d, close socket", sockfd_, errno);
                closeClient();
            }
        }
        else if (read_num == 0)
        {
            LOG("close socket [%d]\n", sockfd_);
            closeClient();
        }
        else
        {
            LOG("socket [%d] read size:%ld, data:%s\n", sockfd_, read_num, data);
            // buffer_.read(data, read_num);
            // if (buffer_.isPossibleReadDone())
            {
                // LOG("socket [%d] possible read complete\n", sockfd_);
                // std::string rdata = std::move(buffer_.readData());
                std::string rdata = data;
                if (readcb_)
                {
                    readcb_(rdata);
                }
                // buffer_.clearReadBuf();
            }
        }

        return read_num;
    }

    ssize_t TcpTransport::write()
    {
        const uint8_t *wBegin = buffer_.writeBegin();
        size_t wLen = buffer_.writeIndex();
        if (*wBegin == 0 || wLen == 0)
        {
            return 0;
        }

        LOG("ready write %ld bytes to socket [%d]\n", wLen, sockfd_);
        ssize_t write_num = ::send(sockfd_, reinterpret_cast<const char *>(wBegin), wLen, 0);
        if (write_num < 0)
        {
            if (needOperLater())
            {
                LOG("write operate later [%d]\n", sockfd_);
                return 0;
            }
            else
            {
                LOG("write error [%d]: %d, close socket\n", sockfd_, errno);
                closeClient();
            }
        }
        else if (write_num == 0)
        {
            LOG("close socket [%d]", sockfd_);
            closeClient();
        }
        else
        {
            if (write_num == wLen)
            {
                LOG("socket write %ld bytes complete!", write_num);
                Poll::instance()->disableWritable(sockfd_);
            }
            else if (write_num < wLen)
            {
                LOG("socket write %ld bytes, less than total %ld!", write_num, wLen);
            }
            buffer_.shrinkWriteBuf(write_num);
        }

        return write_num;
    }

    void TcpTransport::writeToBuf(const char *data, size_t len)
    {
        buffer_.write(data, len);
        if (len > 0)
        {
            Poll::instance()->enableWritable(sockfd_);
        }
    }

    void TcpTransport::setSocketNonBlock()
    {
        int flags = ::fcntl(sockfd_, F_GETFL, 0);
        if (flags < 0)
        {
            LOG("fcntl F_GETFL failed");
            return;
        }

        flags |= O_NONBLOCK;
        if (::fcntl(sockfd_, F_SETFL, flags) < 0)
        {
            LOG("fcntl F_SETFL failed");
        }
    }

    void TcpTransport::initClientSocket()
    {
        setSocketNonBlock();
        setSocketKeepAlive(true);
        setSocketNoDelay();
    }

    void TcpTransport::closeClient()
    {
        if (isActive_)
        {
            LOG("delete socket [%d]", sockfd_);
            isActive_ = false;
            pollInst_->deleteSocket(sockfd_);

            if (closecb_)
            {
                closecb_(0);
            }
        }
    }

    void TcpTransport::setSocketKeepAlive(bool use)
    {
        int val = -1;
        if (use)
        {
            val = 1;
            ::setsockopt(sockfd_, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char *>(&val), sizeof(val));
        }
        else
        {
            val = 0;
            ::setsockopt(sockfd_, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char *>(&val), sizeof(val));
        }
    }

    void TcpTransport::setSocketNoDelay()
    {
        int flag = 1;
        setsockopt(sockfd_, IPPROTO_TCP, TCP_NODELAY, (char *)&flag, sizeof(flag));
    }

    bool TcpTransport::needOperLater()
    {
        if ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINPROGRESS))
        {
            return true;
        }
        else
        {
            return false;
        }
    }

    void TcpTransport::socketUpdate(int events)
    {
        LOG("sock update:%d, events:%d", sockfd_, events);
        if (events & EPOLLIN)
        {
            ssize_t len = this->read();
            if (len > 0)
            {
                LOG("read %ld bytes to client [%d]", len, sockfd_);
            }
        }
        else if (events & EPOLLOUT)
        {
            LOG("trigger writable");
            ssize_t len = this->write();
            // LOG("write %ld bytes to client complete [%d]\n", len, sockfd_);
        }
        else if ((events & EPOLLHUP) || (EPOLLRDHUP))
        {
            LOG("client socket [%d] hup!", sockfd_);
            closeClient();
        }
    }

    size_t TcpTransport::writeDirect(const std::string &data)
    {
        return ::send(sockfd_, data.data(), data.size(), 0);
    }

} // namespace client_conn
