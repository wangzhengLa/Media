// usleep 是 POSIX 过时函数，较新 C++ 标准下 glibc 默认不声明，需 _DEFAULT_SOURCE 才暴露。
// 必须放在所有 include（含间接包含系统头的 Interface.h）之前。
#define _DEFAULT_SOURCE
#include <unistd.h>

#include "Interface.h"
#include "ConnManager.h"
#include "log.h"

namespace client_conn
{

    Interface::Interface() : fps_(0), run_(false)
    {

    }

    Interface::~Interface()
    {
        captureQue_.clear();
    }

    void Interface::initialize(const std::string &ip, const uint32_t port)
    {
        LOG("client_conn init...");
        ConnManager::instance().setClient(ip, port);
        ConnManager::instance().run();
    }

    void Interface::initialize(const nlohmann::json &cfg)
    {
        LOG("client_conn init...");
        if (cfg.contains("ip") && cfg.contains("port"))
        {
            ConnManager::instance().setClient(cfg["ip"], cfg["port"]);
        }
        else
        {
            LOG("cfg error!");
            exit(1);
        }
        if (cfg.contains("fps"))
        {
            fps_ = cfg["fps"];
            LOG("fps:%d", fps_);
        }

        ConnManager::instance().run();
    }

    void Interface::setReadCallback(const readCallback &func)
    {
        ConnManager::instance().setReadCallback(func);
    }

    void Interface::setQueSend()
    {
        if (!run_)
        {
            run_ = true;
            workThread_ = std::thread(&Interface::threadFunc, this);
        }
    }

    void Interface::sendImage(const cv::Mat &image)
    {
        LOG("send image start");
        if (image.empty())
        {
            LOG("image mat empty!");
            return;
        }
        // cv::Mat resizedImage;
        // cv::resize(image, resizedImage, cv::Size(), 0.25, 0.25);

        std::vector<uint8_t> imageBuf;
        cv::imencode(".jpg", image, imageBuf);

        LOG("encode size:%d", imageBuf.size());
        std::string imageData(imageBuf.begin(), imageBuf.end());

        ConnManager::instance().writeToClient("picstart");
        ConnManager::instance().writeToClient(imageData);
        ConnManager::instance().writeToClient("picend");

        // if (fps_ > 0)
        // {
        //     int delay = 1000 / fps_;
        //     usleep(delay * 1000);
        // }

        LOG("send image end");
    }

    void Interface::sendImageInfo(const ImageInfo& imageInfo)
    {
        LOG("send image info start");
        ConnManager::instance().writeToClient("resultstart");
        nlohmann::json infoJson(nlohmann::json::object());
        infoJson["model_id"] = imageInfo.model_id;
        nlohmann::json array(nlohmann::json::array());
        for (const auto &result : imageInfo.results)
        {
            nlohmann::json obj(nlohmann::json::object());
            obj["class"] = result.label;
            obj["score"] = result.score;
            obj["xmin"] = result.xmin;
            obj["ymin"] = result.ymin;
            obj["xmax"] = result.xmax;
            obj["ymax"] = result.ymax;
            obj["physical_distance"] = result.physical_distance;
            obj["left_distance"] = result.left_distance;
            obj["right_distance"] = result.right_distance;
            array.push_back(obj);
        }
        infoJson["ret"] = array;
        ConnManager::instance().writeToClient(infoJson.dump());
        ConnManager::instance().writeToClient("resultsend");
        LOG("send image info end");

    }

    void Interface::sendImageData(const cv::Mat &image, const ImageInfo &imageInfo)
    {
        if (image.empty())
        {
            return;
        }
        if(captureQue_.size() > 3)
        {
            captureQue_.clear();
        }

        ImageData imgData;
        imgData.image = image.clone();
        imgData.imageInfo.model_id = imageInfo.model_id;
        imgData.imageInfo.results = imageInfo.results;
        {
            std::unique_lock<std::mutex> lock(captureMtx_);
            captureQue_.push_back(imgData);
        }
        cond_.notify_one();
    }

    void Interface::stop()
    {
        LOG("client_conn stop...");
        run_ = false;
        cond_.notify_all();
        if (workThread_.joinable())
        {
            workThread_.join();
        }
        ConnManager::instance().stop();
    }

    void Interface::threadFunc()
    {
        while (run_)
        {
            ImageData imgData;
            std::unique_lock<std::mutex> lock(captureMtx_);
            cond_.wait(lock, [&]{ return !captureQue_.empty(); });
            if(captureQue_.size() > 0)
            {
                imgData = std::move(captureQue_.front());
                captureQue_.pop_front();
            }
            lock.unlock();
            if (!imgData.image.empty())
            {
                sendImage(imgData.image);
                sendImageInfo(imgData.imageInfo);
            }
            int delay = 10; // ms
            if (fps_ > 0)
            {
                delay = 1000 / fps_;
            }
            usleep(delay * 1000);
        }
    }
}