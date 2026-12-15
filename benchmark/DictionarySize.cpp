#include <array>
#include <chrono>
#include <cstdlib>
#include <format>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#include <symfind/core/DictionaryBuilder.h>
#include <symfind/database/ZSTDCompressor.h>

namespace
{

std::string make_sample(std::mt19937 &random)
{
    constexpr std::array modules{"database",
                                 "filesystem",
                                 "network",
                                 "messaging",
                                 "configuration",
                                 "customer",
                                 "task",
                                 "container",
                                 "inventory",
                                 "reporting"};
    constexpr std::array types{"iterator", "provider", "entry", "builder", "cursor", "channel", "manager"};
    constexpr std::array verbs{"next", "advance", "find", "store", "load", "reset", "merge"};
    auto module = modules[random() % modules.size()];
    auto type = types[random() % types.size()];
    auto variant = random() % 600;
    auto inner_module = modules[random() % modules.size()];
    auto inner_type = types[random() % types.size()];
    auto identifier = random();
    auto verb = verbs[random() % verbs.size()];
    auto parameter = types[random() % types.size()];
    return std::format("org::{}::{}_{}<org::{}::{}_{:08x}>::{}(unsigned long, {} const&)",
                       module,
                       type,
                       variant,
                       inner_module,
                       inner_type,
                       identifier,
                       verb,
                       parameter);
}

} // namespace

int main()
{
    using namespace SymFind;
    constexpr std::size_t sample_count = 45'000;
    std::mt19937 random(17);
    std::vector<std::string> samples;
    samples.reserve(sample_count);
    for (std::size_t i = 0; i < sample_count; ++i)
    {
        samples.push_back(make_sample(random));
    }

    std::string held_out;
    for (std::size_t i = 0; i < 10'000; ++i)
    {
        held_out += make_sample(random);
    }
    std::cout << std::format("Training samples: {}. Held-out bytes: {}.\n", samples.size(), held_out.size());
    ZSTDCompressor codec;
    for (auto kib : {128U, 256U})
    {
        DictionaryBuilder builder(kib * 1024);
        builder.reserve(sample_count);
        for (const auto &sample : samples)
        {
            builder.add_sample(sample);
        }
        std::string bytes;
        std::string error;
        const auto start = std::chrono::steady_clock::now();
        if (!builder.train(bytes, &error))
        {
            std::cerr << error << '\n';
            return EXIT_FAILURE;
        }
        const auto training_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        CompressionOptions compression{DictionaryBuilder::create_compression_dictionary(bytes.data(), bytes.size())};
        DecompressionOptions decompression{
            DictionaryBuilder::create_decompression_dictionary(bytes.data(), bytes.size())};
        std::string compressed;
        std::string restored;
        if (!compression.cdict || !decompression.ddict ||
            !codec.compress(held_out.data(), held_out.size(), compressed, compression, &error) ||
            !codec.decompress(compressed.data(), compressed.size(), held_out.size(), restored, decompression, &error) ||
            restored != held_out)
        {
            std::cerr << "Dictionary round trip failed " << error << '\n';
            return EXIT_FAILURE;
        }
        std::cout << std::format("{} KiB limit | {:6} dictionary | {:6} compressed | {:6} total | {:.1f} ms train\n",
                                 kib,
                                 bytes.size(),
                                 compressed.size(),
                                 bytes.size() + compressed.size(),
                                 training_ms);
    }
}
