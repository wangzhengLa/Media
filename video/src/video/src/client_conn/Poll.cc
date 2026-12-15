#include "Poll.h"
#include "log.h"
#include "unistd.h"

namespace client_conn
{

    Poll *Poll::instance_ = nullptr;

    Poll *Poll::instance()
    {
        if (instance_ == nullptr)
        {
            instance_ = new Poll();
        }
        return instance_;
    }

    Poll::Poll() : isRun_(false),
                   epollfd_(epoll_create(5)),
                   timeout_(0)
    {
    }

    Poll::~Poll()
    {
        shutdown();
        ::close(epollfd_);
        delete instance_;
    }

    void Poll::shutdown()
    {
        isRun_ = false;
        if (loopthread_.joinable())
        {
            loopthread_.join();
        }
    }

    void Poll::loop(int timeout)
    {
        if (isRun_)
        {
            return;
        }
        isRun_ = true;
        timeout_ = timeout;
        loopthread_ = std::thread(&Poll::loopThreadFunc, this);
    }

    void Poll::loopThreadFunc()
    {
        LOG("epoll loop...");
        while (isRun_)
        {
            update(timeout_);
        }
    }

    void Poll::update(int timeout)
    {
        socketEventFunc func;
        int cnt = epoll_wait(epollfd_, events_, 5, timeout);
        if (cnt == -1)
        {
            LOG("epoll error");
            return;
        }

        for (int i = 0; i < cnt; i++)
        {
            std::lock_guard<std::recursive_mutex> lock(r_mtx_);
            auto it = std::find_if(sockVec_.begin(), sockVec_.end(), [&](const std::shared_ptr<socketInfo> &item)
                                   { return events_[i].data.fd == item->_fd; });

            if (it != sockVec_.end())
            {
                func = (*it)->_cbfunc;
                if (func)
                {
                    func(events_[i].events);
                }
            }
        }
    }

    bool Poll::addSocket(int fd, const socketEventFunc &updatecb)
    {
        epoll_event event;
        event.data.fd = fd;
        event.events = EPOLLIN | EPOLLHUP | EPOLLRDHUP;

        std::lock_guard<std::recursive_mutex> lock(r_mtx_);
        auto it = std::find_if(sockVec_.begin(), sockVec_.end(), 
                                [&](const std::shared_ptr<socketInfo> &item){ return fd == item->_fd; });

        if (it != sockVec_.end())
        {
            LOG("socket exist: %d", fd);
            return false;
        }

        if (epoll_ctl(epollfd_, EPOLL_CTL_ADD, fd, &event) != 0)
        {
            LOG("epoll add [%d] fail", fd);
            return false;
        }

        sockVec_.emplace_back(std::make_shared<socketInfo>(fd, event.events, updatecb));
        LOG("epoll add: %d", fd);

        return true;
    }

    bool Poll::deleteSocket(int fd)
    {
        std::lock_guard<std::recursive_mutex> lock(r_mtx_);
        auto it = std::find_if(sockVec_.begin(), sockVec_.end(), [&](const std::shared_ptr<socketInfo> &item)
                               { return fd == item->_fd; });

        if (it == sockVec_.end())
        {
            LOG("socket delete: [%d] not exist", fd);
            return false;
        }

        int ret = epoll_ctl(epollfd_, EPOLL_CTL_DEL, (*it)->_fd, NULL);

        ::close(fd);

        if (ret != 0)
        {
            LOG("socket delete: [%d], ret: %d, err:%d\n", (*it)->_fd, ret, errno);
            return false;
        }
        else
        {
            LOG("socket delete: [%d] success\n", (*it)->_fd);
        }

        sockVec_.erase(it);

        return true;
    }

    bool Poll::enableWritable(int fd)
    {
        LOG("socket: [%d] enable write", fd);
        std::lock_guard<std::recursive_mutex> lock(r_mtx_);
        auto it = std::find_if(sockVec_.begin(), sockVec_.end(), [&](const std::shared_ptr<socketInfo> &item)
                               { return fd == item->_fd; });

        if (it == sockVec_.end())
        {
            LOG("socket: [%d] not exist", fd);
            return false;
        }

        epoll_event event;
        event.events = ((*it)->_events |= EPOLLOUT);
        event.data.fd = fd;

        epoll_ctl(epollfd_, EPOLL_CTL_MOD, (*it)->_fd, &event);

        return true;
    }

    bool Poll::disableWritable(int fd)
    {
        LOG("socket: [%d] disable write", fd);
        std::lock_guard<std::recursive_mutex> lock(r_mtx_);
        auto it = std::find_if(sockVec_.begin(), sockVec_.end(), [&](const std::shared_ptr<socketInfo> &item)
                               { return fd == item->_fd; });

        if (it == sockVec_.end())
        {
            LOG("socket: [%d] not exist", fd);
            return false;
        }

        epoll_event event;
        event.events = ((*it)->_events &= ~EPOLLOUT);
        event.data.fd = fd;

        epoll_ctl(epollfd_, EPOLL_CTL_MOD, (*it)->_fd, &event);

        return true;
    }

} // namespace client_conn
