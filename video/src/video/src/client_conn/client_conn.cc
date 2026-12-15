#include "Interface.h"
#include "log.h"
#include <fstream>

namespace client_conn
{
    static Interface interface;

    void init(const std::string &configPath)
    {
        std::ifstream ifs(configPath);
        if (!ifs.is_open())
        {
            LOG("error: cannot open config!");
            exit(1);
        }

        std::string jsonStr((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        ifs.close();

        nlohmann::json cfgJson = nlohmann::json::parse(jsonStr);
        interface.initialize(cfgJson);
    }

    void init(const std::string &ip, const uint32_t port)
    {
        interface.initialize(ip, port);
    }

    void setReadCallback(const readCallback &func)
    {
        interface.setReadCallback(func);
    }

    void sendImage(const cv::Mat &image)
    {
        interface.sendImage(image);
    }

    void sendImageInfo(const ImageInfo &imageInfo)
    {
        interface.sendImageInfo(imageInfo);
    }

    void sendImageData(const cv::Mat &image, const ImageInfo &imageInfo)
    {
        interface.sendImageData(image, imageInfo);
    }

    void stop()
    {
        interface.stop();
    }
}