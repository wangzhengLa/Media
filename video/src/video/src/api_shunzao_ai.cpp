#include "api_shunzao_ai.h"

#include "shunzao_ai_lib.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "cjson/cJSON.h"
#include "log.h"
#include "osp.h"

namespace ecovacs
{
    ShunzaoAI::ShunzaoAI() = default;

    ShunzaoAI::~ShunzaoAI()
    {
        Deinit();
    }

    bool ShunzaoAI::Init(const std::string &models_json_path)
    {
        if (handle_)
        {
            ump_info("[ShunzaoAI] already initialized");
            return true;
        }

        std::ifstream config_file(models_json_path.c_str());
        if (!config_file)
        {
            ump_error("[ShunzaoAI] open models.json failed: %s", models_json_path.c_str());
            return false;
        }

        std::stringstream buffer;
        buffer << config_file.rdbuf();
        const std::string config_json = buffer.str();

        // 解析 id 和 times，用于生成排班表
        cJSON *root = cJSON_Parse(config_json.c_str());
        if (!root)
        {
            ump_error("[ShunzaoAI] cJSON_Parse models.json failed");
            return false;
        }

        std::vector<std::pair<int, int>> id_times;
        cJSON *models = cJSON_GetObjectItem(root, "models");
        if (models)
        {
            int n = cJSON_GetArraySize(models);
            for (int i = 0; i < n; i++)
            {
                cJSON *m = cJSON_GetArrayItem(models, i);
                cJSON *id = cJSON_GetObjectItem(m, "id");
                cJSON *times = cJSON_GetObjectItem(m, "times");
                if (id && times && id->valueint > 0 && times->valueint > 0)
                {
                    id_times.emplace_back(id->valueint, times->valueint);
                }
            }
        }
        cJSON_Delete(root);

        if (id_times.empty())
        {
            ump_error("[ShunzaoAI] no valid model in models.json");
            return false;
        }

        // 初始化推理引擎
        handle_ = shunzao_ai_init_from_config_interface(config_json.c_str(), nullptr, 0, 0);
        if (!handle_)
        {
            ump_error("[ShunzaoAI] shunzao_ai_init failed, config=%s", models_json_path.c_str());
            return false;
        }

        // 生成排班表
        BuildSchedule(id_times);
        cycle_index_ = 0;

        ump_info("[ShunzaoAI] init ok, models=%zu, schedule_len=%zu, total_fps=%d",
                 id_times.size(), schedule_.size(), total_fps_);
        return true;
    }

    void ShunzaoAI::BuildSchedule(const std::vector<std::pair<int, int>> &id_times)
    {
        schedule_.clear();

        int total_times = 0;
        for (auto &[id, t] : id_times)
        {
            total_times += t;
            ump_info("[ShunzaoAI] model config: id=%d times=%d", id, t);
        }
        total_fps_ = total_times;
        ump_info("[ShunzaoAI] total_times=%d, schedule length will be %d", total_times, total_times);

        if (total_times <= 0)
            return;

        // 最大赤字算法：每次选"当前占比缺口最大"的模型填入，实现交错均匀
        std::vector<int> counts(id_times.size(), 0);
        for (int step = 0; step < total_times; step++)
        {
            int best_idx = 0;
            double best_deficit = -1e18;
            for (size_t i = 0; i < id_times.size(); i++)
            {
                // 目标占比 - 当前占比 = 缺口，缺口最大的优先
                double target_ratio = static_cast<double>(id_times[i].second) / total_times;
                double current_ratio = static_cast<double>(counts[i]) / (step + 1);
                double deficit = target_ratio - current_ratio;
                if (deficit > best_deficit)
                {
                    best_deficit = deficit;
                    best_idx = static_cast<int>(i);
                }
            }
            schedule_.push_back(id_times[best_idx].first);
            counts[best_idx]++;
        }

        // 打印最终排班表
        std::string schedule_str;
        for (size_t i = 0; i < schedule_.size(); i++)
        {
            if (i > 0) schedule_str += ",";
            schedule_str += std::to_string(schedule_[i]);
        }
        ump_info("[ShunzaoAI] schedule=[%s]", schedule_str.c_str());
    }

    std::vector<BBoxFlag> ShunzaoAI::Run(const uint8_t *rgb, int width, int height)
    {
        if (!handle_ || !rgb || width <= 0 || height <= 0 || schedule_.empty())
            return {};

        // 纯轮询排班表：每次取下一个模型执行
        const size_t n = schedule_.size();
        int model_id = schedule_[cycle_index_];
        cycle_index_ = (cycle_index_ + 1) % n;
        last_model_id_ = model_id;

        return shunzao_ai_run_interface(handle_, rgb, width, height, model_id);
    }

    void ShunzaoAI::Deinit()
    {
        if (handle_)
        {
            shunzao_ai_deinit_interface(handle_);
            handle_ = nullptr;
            schedule_.clear();
            cycle_index_ = 0;
            total_fps_ = 0;
            last_model_id_ = 0;
            ump_info("[ShunzaoAI] deinit");
        }
    }

} // namespace ecovacs
