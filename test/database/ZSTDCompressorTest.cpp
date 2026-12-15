#include <gtest/gtest.h>

#include <symfind/core/DictionaryBuilder.h>
#include <symfind/database/ZSTDCompressor.h>

namespace SymFind
{

TEST(ZSTDCompressorTest, RoundTripsBinaryAndEmptyInputs)
{
    ZSTDCompressor codec;
    for (auto input : {std::string{"a\0b", 3}, std::string{}})
    {
        std::string compressed;
        std::string restored;
        ASSERT_TRUE(codec.compress(input.data(), input.size(), compressed, {}));
        ASSERT_TRUE(codec.decompress(compressed.data(), compressed.size(), input.size(), restored, {}));
        EXPECT_EQ(restored, input);
    }
}

TEST(ZSTDCompressorTest, DictionaryRoundTripAndInvalidFrameRecovery)
{
    ZSTDCompressor codec;
    std::string input = "shared namespace prefix and symbol suffix";
    CompressionOptions compression{DictionaryBuilder::create_compression_dictionary(input.data(), input.size())};
    DecompressionOptions decompression{DictionaryBuilder::create_decompression_dictionary(input.data(), input.size())};
    ASSERT_TRUE(compression.cdict);
    ASSERT_TRUE(decompression.ddict);
    std::string compressed;
    ASSERT_TRUE(codec.compress(input.data(), input.size(), compressed, compression));
    std::string restored;
    std::string error;
    EXPECT_FALSE(codec.decompress("x", 1, input.size(), restored, decompression, &error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(codec.decompress(compressed.data(), compressed.size(), 1, restored, decompression));
    ASSERT_TRUE(codec.decompress(compressed.data(), compressed.size(), input.size(), restored, decompression));
    EXPECT_EQ(restored, input);
}

} // namespace SymFind
