#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <functional>
#include "opencv2/opencv.hpp"
#include "opencv2/core/core.hpp"

namespace client_conn
{
    typedef struct
    {
        int label;
        float score;
        float xmin;
        float ymin;
        float xmax;
        float ymax;
        float physical_distance;
        float left_distance;
        float right_distance;
    } ImageResult;

    typedef struct 
    {
        int model_id;
        std::vector<ImageResult> results;
    }ImageInfo;

    typedef std::function<void(const std::string)> readCallback;

    void init(const std::string &configPath);

    void init(const std::string &ip, const uint32_t port);

    void setReadCallback(const readCallback& func);

    void sendImage(const cv::Mat &image);

    void sendImageInfo(const ImageInfo &imageInfo);

    void sendImageData(const cv::Mat &image, const ImageInfo &imageInfo);

    // 停止 TCP 连接与重连线程（stop_ai 时调用）。再次 init 可恢复连接。
    void stop();
}