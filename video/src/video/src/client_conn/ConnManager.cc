#include "ConnManager.h"
#include "log.h"
#include "Poll.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

namespace client_conn
{
    ConnManager::ConnManager() : isRun_(false),
                                 isConn_(false)
    {
    }

    ConnManager::~ConnManager()
    {
        isRun_ = false;
    }

    ConnManager &ConnManager::instance()
    {
        static ConnManager instance;
        return instance;
    }

    void ConnManager::run()
    {
        if (isRun_)
        {
            LOG("already run!");
            return;
        }
        isRun_ = true;
        Poll::instance()->loop(100);
        connToClient();
    }

    void ConnManager::connToClient()
    {
        if (isConn_)
        {
            LOG("socket is connecting!");
            return;
        }

        std::thread
        (
            [&]()
            {
                isConn_ = true;
                LOG("start connect... ip:%s, port:%d", ip_.c_str(), port_);
                int sockfd = -1;
                struct sockaddr_in servaddr;

                sockfd = ::socket(AF_INET, SOCK_STREAM, 0);
                if (sockfd < 0)
                {
                    LOG("socket creat error");
                }
                assert(sockfd > 0);

                ::bzero(&servaddr, sizeof(servaddr));
                servaddr.sin_family = AF_INET;
                servaddr.sin_addr.s_addr = inet_addr(ip_.data());
                servaddr.sin_port = htons(port_);

                while (isRun_ && (::connect(sockfd, (struct sockaddr *)&servaddr, sizeof(servaddr)) < 0))
                {
                    LOG("conncet fail: %s", strerror(errno));
                    sleep(2);
                }

                if (!isRun_)
                {
                    LOG("conncet interrupt");
                    return;
                }

                LOG("conncet to client success");
                tcpPtr_ = std::make_shared<TcpTransport>(sockfd,
                    std::bind(&ConnManager::readClientCb, this, std::placeholders::_1),
                    std::bind(&ConnManager::closeClientCb, this, std::placeholders::_1));

                isConn_ = false;
            }
        ).detach();
    }

    void ConnManager::readClientCb(const std::string data)
    {
        if(userReadCallback_)
        {
            LOG("user callback...");
            userReadCallback_(data);
        }
    }

    void ConnManager::closeClientCb(int)
    {
        LOG("client socket close receive!");
        if (isRun_)
        {
            connToClient();
        }
    }

    void ConnManager::stop()
    {
        LOG("ConnManager stop...");
        isRun_ = false;
        isConn_ = false;
        if (tcpPtr_)
        {
            tcpPtr_.reset();
        }
    }

    void ConnManager::writeBuf(const char* data, size_t size)
    {
        LOG("write to client...");
        if (!tcpPtr_)
        {
            LOG("not connect to client!");
            return;
        }

        if (!tcpPtr_->isActive())
        {
            LOG("tcp not alive!");
            return;
        }

        std::unique_lock<std::mutex> lc(wrmtx_);
        tcpPtr_->writeToBuf(data, size);
    }

    void ConnManager::writeToClient(const std::string& data)
    {
        LOG("write to client...");
        if (!tcpPtr_)
        {
            LOG("not connect to client!");
            return;
        }

        if (!tcpPtr_->isActive())
        {
            LOG("tcp not alive!");
            return;
        }

        std::unique_lock<std::mutex> lc(wrmtx_);
        tcpPtr_->writeDirect(data);
    }

} // namespace client_conn