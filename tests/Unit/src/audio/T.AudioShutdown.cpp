#include <gtest/gtest.h>

#include <thread>
#include <variant>
#include <vector>

#include "mle/audio/AudioThreadStartup.h"
#include "mle/audio/CommandMailbox.h"
#include "mle/audio/Types.h"

namespace mle {
namespace {
TEST(AudioShutdown, CommandsSentBeforeClosingRunBeforeTheTeardown) {
    audio::CommandMailbox mailbox{8};
    mailbox.open();
    ASSERT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 5}), audio::CommandSubmitResult::ACCEPTED);
    ASSERT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 7}), audio::CommandSubmitResult::ACCEPTED);
    mailbox.close();

    std::vector<u32> stopped;
    bool torn_down = false;
    audio::drainBeforeTeardown(
        mailbox,
        [&](const audio::Cmd& cmd) {
            EXPECT_FALSE(torn_down);
            ASSERT_TRUE(std::holds_alternative<audio::cmd::StopStream>(cmd));
            stopped.push_back(std::get<audio::cmd::StopStream>(cmd).id);
        },
        [&] { torn_down = true; });

    EXPECT_TRUE(torn_down);
    EXPECT_EQ(stopped, (std::vector<u32>{5, 7}));
}

TEST(AudioStartup, MailboxStartsClosedAndOpensExplicitly) {
    audio::CommandMailbox mailbox{2};

    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 1}), audio::CommandSubmitResult::CLOSED);

    mailbox.open();

    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 1}), audio::CommandSubmitResult::ACCEPTED);
}

TEST(AudioStartup, ResetClearsQueueAndClosesAdmission) {
    audio::CommandMailbox mailbox{2};
    mailbox.open();
    ASSERT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 1}), audio::CommandSubmitResult::ACCEPTED);

    mailbox.reset();

    EXPECT_TRUE(mailbox.empty());
    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 2}), audio::CommandSubmitResult::CLOSED);
}

TEST(AudioStartup, WorkerResultIsPublishedToWaitingInitializer) {
    audio::AudioThreadStartup startup;
    std::jthread worker([&] { startup.publish(Result::OAL_ERROR); });

    EXPECT_EQ(startup.wait(), Result::OAL_ERROR);
}

TEST(AudioStartup, SignalCanBeResetForAnotherInitialization) {
    audio::AudioThreadStartup startup;
    startup.publish(Result::OK);
    ASSERT_EQ(startup.wait(), Result::OK);

    startup.reset();
    std::jthread worker([&] { startup.publish(Result::OAL_ERROR); });

    EXPECT_EQ(startup.wait(), Result::OAL_ERROR);
}

TEST(AudioShutdown, RejectsCommandsAfterAdmissionCloses) {
    audio::CommandMailbox mailbox{2};
    mailbox.open();
    mailbox.close();

    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 1}), audio::CommandSubmitResult::CLOSED);
    EXPECT_TRUE(mailbox.empty());
}

TEST(AudioShutdown, ReportsFullQueueWithoutClosingAdmission) {
    audio::CommandMailbox mailbox{2};
    mailbox.open();

    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 1}), audio::CommandSubmitResult::ACCEPTED);
    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 2}), audio::CommandSubmitResult::ACCEPTED);
    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 3}), audio::CommandSubmitResult::FULL);

    audio::Cmd popped;
    ASSERT_TRUE(mailbox.tryPop(popped));
    ASSERT_TRUE(std::holds_alternative<audio::cmd::StopStream>(popped));
    EXPECT_EQ(std::get<audio::cmd::StopStream>(popped).id, 1U);
    EXPECT_EQ(mailbox.tryPush(audio::cmd::StopStream{.id = 3}), audio::CommandSubmitResult::ACCEPTED);
}

TEST(AudioShutdown, EmptyDrainStillRunsTeardown) {
    audio::CommandMailbox mailbox{2};
    bool processed = false;
    bool torn_down = false;
    mailbox.close();

    audio::drainBeforeTeardown(mailbox, [&](const audio::Cmd&) { processed = true; }, [&] { torn_down = true; });

    EXPECT_FALSE(processed);
    EXPECT_TRUE(torn_down);
}
}  // namespace
}  // namespace mle
