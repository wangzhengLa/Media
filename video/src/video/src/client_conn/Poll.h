#pragma once

#include "Defines.h"
#include <vector>
#include <sys/epoll.h>
#include <thread>
#include <mutex>
#include <memory>

namespace client_conn
{

    class Poll
    {
    public:
        static Poll *instance();
        void loop(int timeout);
        void shutdown();
        bool addSocket(int fd, const socketEventFunc &updatecb);
        bool deleteSocket(int fd);
        bool enableWritable(int fd);
        bool disableWritable(int fd);

    private:
        typedef struct socketInfo
        {
            int _fd;
            uint32_t _events;
            socketEventFunc _cbfunc;
            socketInfo(int fd, uint32_t events, const socketEventFunc &fn) : _fd(fd), _events(events), _cbfunc(fn)
            {
            }
        } socketInfo;

        static Poll *instance_;
        std::recursive_mutex r_mtx_;
        bool isRun_;
        int epollfd_;
        int timeout_;
        epoll_event events_[5];
        std::thread loopthread_;
        std::vector<std::shared_ptr<socketInfo>> sockVec_;

    private:
        Poll();
        ~Poll();
        void loopThreadFunc();
        void update(int timeout);
    };

} // namespace client_conn