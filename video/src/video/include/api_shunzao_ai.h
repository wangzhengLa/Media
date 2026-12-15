#ifndef API_SHUNZAO_AI_H_
#define API_SHUNZAO_AI_H_

#include <cstdint>
#include <string>
#include <vector>

#include "data_type.h"

namespace ecovacs
{
    // AI 推理封装。
    // 从 models.json 解析每个模型的 id 和 times，按 times 权重生成交错排班表。
    // 调度策略：纯轮询排班表。
    //   - 排班表 schedule_ 按 times 权重交错展开（最大赤字算法）
    //   - 每次 Run 取 schedule_[cycle_index_] 执行，cycle_index_ 前进
    //   - 帧率由外层 frame_rate_ctl_(sum of times) + 排班表比例共同保证
    class ShunzaoAI
    {
    public:
        ShunzaoAI();
        ~ShunzaoAI();

        ShunzaoAI(const ShunzaoAI &) = delete;
        ShunzaoAI &operator=(const ShunzaoAI &) = delete;

        // 读取 models.json 全文并初始化推理引擎，同时解析 id/times 生成排班表。
        bool Init(const std::string &models_json_path);

        // 对一帧 RGB888（连续，width*height*3 字节）推理，返回检测框。
        // 内部按排班表轮询选一个模型运行。
        std::vector<BBoxFlag> Run(const uint8_t *rgb, int width, int height);

        void Deinit();

        bool Ready() const { return handle_ != nullptr; }

        // 所有模型 times 之和 = 期望的总推理帧率
        int GetTotalFps() const { return total_fps_; }

        // 最近一次 Run() 实际执行的模型 id（用于 DDS 发布 aiModeType，对齐 perip_ai_node）
        int LastModelId() const { return last_model_id_; }

    private:
        // 用最大赤字算法把模型按 times 权重交错展开成排班表
        void BuildSchedule(const std::vector<std::pair<int, int>> &id_times);

        void *handle_ = nullptr;
        std::vector<int> schedule_;   // 排班表：model_id 的交错序列
        int cycle_index_ = 0;         // 排班表轮询指针
        int total_fps_ = 0;           // 所有模型 times 之和
        int last_model_id_ = 0;       // 最近一次 Run() 执行的模型 id
    };

} // namespace ecovacs

#endif // API_SHUNZAO_AI_H_
