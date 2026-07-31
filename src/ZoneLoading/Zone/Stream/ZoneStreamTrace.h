#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace zone_trace
{
    namespace op
    {
        inline constexpr const char* ALIGN = "align";
        inline constexpr const char* READ = "read";
        inline constexpr const char* MEMSET = "memset";
        inline constexpr const char* STRING = "str";
        inline constexpr const char* PUSH = "push";
        inline constexpr const char* POP = "pop";
        inline constexpr const char* ALLOC = "alloc";
        inline constexpr const char* ALLOC_OOB = "allocoob";
        inline constexpr const char* POINTER = "ptr";
        inline constexpr const char* INSERT = "insert";
        inline constexpr const char* ASSET = "asset";
    } // namespace op

    class ISink
    {
    public:
        virtual ~ISink() = default;
        ISink() = default;
        ISink(const ISink& other) = default;
        ISink(ISink&& other) noexcept = default;
        ISink& operator=(const ISink& other) = default;
        ISink& operator=(ISink&& other) noexcept = default;

        virtual void Record(std::string_view operation,
                            int block,
                            size_t offsetBefore,
                            size_t offsetAfter,
                            std::uint64_t detail,
                            std::string_view text) = 0;
    };

    extern ISink* g_sink;

    [[nodiscard]] inline bool Enabled()
    {
        return g_sink != nullptr;
    }

    inline void Record(const std::string_view operation,
                       const int block,
                       const size_t offsetBefore,
                       const size_t offsetAfter,
                       const std::uint64_t detail = 0u,
                       const std::string_view text = {})
    {
        if (g_sink)
            g_sink->Record(operation, block, offsetBefore, offsetAfter, detail, text);
    }

    void SetSink(ISink* sink);

    std::unique_ptr<ISink> CreateFileSink(const std::string& path);
} // namespace zone_trace
