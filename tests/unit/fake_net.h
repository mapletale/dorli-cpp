// The internet for tests: the answers are written in the test.
#pragma once

#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net.h"

struct FakeNet : dorli::Net {
    struct Log {
        std::mutex mutex;
        std::vector<std::string> asked;
    };
    std::map<std::string, std::string> answers;         // a part of the address -> the page; "hang": there is no answer, "slow": not soon
    std::shared_ptr<Log> log = std::make_shared<Log>();

    std::string get(const std::string& url, const std::atomic<bool>& stop, std::size_t max, const Progress& progress) const override {
        {
            const std::lock_guard lock(log->mutex);
            log->asked.push_back(url);
        }
        for (const auto& [part, answer] : answers) {
            if (url.find(part) == url.npos) continue;
            while (answer == "hang") {
                if (stop) throw dorli::Stopped{};
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if (answer == "slow") {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                throw dorli::NetError("the connection was lost");
            }
            if (answer.size() > max) throw dorli::NetError("the file is too large");
            if (progress) progress(answer.size(), answer.size());
            return answer;
        }
        throw dorli::NotFound();
    }
};
