#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>

#include <symfind/utils/Singleton.h>
#include <symfind/utils/StoreDeciderUtils.h>
#include <symfind/utils/Timer.h>

namespace SymFind
{

TEST(TimerTest, FreezesOnStopAndResumesOnRestart)
{
    using namespace std::chrono_literals;
    Timer timer;
    timer.start();
    timer.stop();
    auto frozen = timer.duration();
    std::this_thread::sleep_for(2ms);
    EXPECT_EQ(timer.duration(), frozen);
    timer.start();
    EXPECT_FALSE(timer.duration().starts_with('-'));
    timer.stop();
    EXPECT_FALSE(timer.duration().empty());
}

struct SharedInstance : Singleton<SharedInstance>
{
    explicit SharedInstance(int value) : value(value)
    {
        ++constructed;
    }

    static inline std::atomic<int> constructed{0};
    int value;
};

TEST(SingletonTest, ConcurrentInitializationConstructsOneSharedInstance)
{
    EXPECT_THROW(SharedInstance::getInstancePtr(), std::runtime_error);
    auto first_value = 1;
    {
        std::jthread first([&] { SharedInstance::init(first_value); });
        std::jthread second([] { SharedInstance::init(2); });
    }
    const auto instance = SharedInstance::getInstancePtr();
    ASSERT_TRUE(instance);
    EXPECT_EQ(SharedInstance::constructed.load(), 1);
    EXPECT_EQ(instance.get(), &SharedInstance::getInstance());
    EXPECT_TRUE(instance->value == 1 || instance->value == 2);
}

TEST(StoreDeciderUtilsTest, CombinesDefinitionFilteringWithExactNonOwningNames)
{
    DefaultStringComparator compare("symbol");
    SymbolMetaData metadata{.is_defined = true};
    auto name = std::string_view("symbol_suffix").substr(0, 6);
    EXPECT_TRUE(
        database_reader_entry_should_be_stored({name, &metadata}, SymbolDefinitionToPrint_ONLYDEFINED, compare));
    EXPECT_FALSE(database_reader_entry_should_be_stored({name, nullptr}, SymbolDefinitionToPrint_SHOWFULL, compare));
    EXPECT_FALSE(
        database_reader_entry_should_be_stored({name, &metadata}, SymbolDefinitionToPrint_ONLYRUNTIME, compare));
    metadata.is_defined = false;
    EXPECT_TRUE(
        database_reader_entry_should_be_stored({name, &metadata}, SymbolDefinitionToPrint_ONLYRUNTIME, compare));
    EXPECT_FALSE(database_reader_entry_should_be_stored({"symbol_suffix", &metadata},
                                                        SymbolDefinitionToPrint_SHOWFULL,
                                                        compare));
    EXPECT_TRUE(symfinder_symbol_should_be_stored({"symbol", metadata}, SymbolDefinitionToPrint_SHOWFULL, compare));
}

} // namespace SymFind
