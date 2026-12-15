#pragma once
#include <condition_variable>
#include "Defines.h"
#include "client_conn.h"

namespace client_conn
{
    typedef struct
    {
        cv::Mat image;
        ImageInfo imageInfo;
    } ImageData;

    class Interface
    {
    public:
        Interface();
        ~Interface();
        void initialize(const std::string &ip, const uint32_t port);
        void initialize(const nlohmann::json &cfg);
        void setReadCallback(const readCallback &func);
        void setQueSend();
        void sendImage(const cv::Mat& image);
        void sendImageInfo(const ImageInfo &imageInfo);
        void sendImageData(const cv::Mat &image, const ImageInfo &imageInfo);
        void stop();

    private:
        void threadFunc();

    private:
        int fps_;
        bool run_;
        std::mutex captureMtx_;
        std::deque<ImageData> captureQue_;
        std::thread workThread_;
        std::condition_variable cond_;
    };

} // namespace client_conn