#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../WindowTest.h"
#include "mle/client/Client.h"
#include "mle/input/Input.h"
#include "mle/ui/Box.h"
#include "mle/ui/TestUI.h"
#include "mle/ui/UI.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"
#include "mle/window/Window.h"

namespace {
/// Shows a screen, and changes its file while the game runs.
class ScreenLayer final : public Layer {
  public:
    explicit ScreenLayer(std::vector<std::string>& seen) :
        seen_(seen) {}

    Result start() override {
        std::filesystem::create_directories(file_.parent_path());
        save("");
        return Result::OK;
    }

    void stop() override {
        std::filesystem::remove_all(file_.parent_path());
        Client::i().lua().clearErrors();
    }

    void update(const FrameTime& /*time*/) override {
        // What the last update has shown
        const u32 n = TestUI::find("gold");
        std::string text;
        if (n != ui::NONE) {
            for (const auto& letter : UI::i().tree_[n].spec.letters) {
                text += as<char>(letter.code);
            }
            EXPECT_EQ(UI::i().window_, Window::i().state().size);
            EXPECT_EQ(ui::boxOf(UI::i().tree_, n, UI::i().screen()).end(), UI::i().screen()) << "it was laid out for this window";
        }
        if (!text.empty() && (seen_.empty() || seen_.back() != text)) {
            seen_.push_back(text);
            ++gold_;
        }
        if (seen_.size() == 3 && !is_changed_) {
            is_changed_ = true;
            save(" .. \" gold\"");
        }
        UI::i().set("gold", gold_);
        if (!screen_ && Files::i().has("test/gold.lua")) {
            screen_ = UI::i().open("test/gold");
        }
        if (text.ends_with(" gold") || watch_.elapsedSec() > 20.0F) {
            Client::i().requestStop();
        }
    }

  private:
    void save(std::string_view more) const {
        const auto code = fmt::format(
            "return ui.component(function() return {{ at = \"bottom_right\", name = \"gold\", text = C.version .. \": \" .. live.gold{} }} end)", more);
        EXPECT_EQ(writeFileAtomic(file_, code), Result::OK);
    }

  private:
    std::vector<std::string>& seen_;
    Path file_ = testDir() / "game/test/gold.lua";
    std::optional<ui::ScreenHnd> screen_;
    Stopwatch watch_;
    int gold_ = 5;
    bool is_changed_ = false;
};

/// Somebody presses enter until a page notices.
class PlayedLayer final : public Layer {
  public:
    explicit PlayedLayer(int& clicks) :
        clicks_(clicks) {}

    Result start() override {
        std::filesystem::create_directories(file_.parent_path());
        EXPECT_EQ(writeFileAtomic(file_, "return ui.component(function() return { modal = true, { text = \"Play\", on_click = G.play } } end)"), Result::OK);
        Client::i().getGameLayerTable().set_function("play", [this] { ++clicks_; });
        return Result::OK;
    }

    void stop() override { std::filesystem::remove_all(file_.parent_path()); }

    void update(const FrameTime& /*time*/) override {
        if (!screen_ && Files::i().has("test/play.lua")) {
            screen_ = UI::i().open("test/play");
        }
        const bool down = ++updates_ % 2 == 0;
        Input::i().push({.type = down ? input::EventType::PRESS : input::EventType::RELEASE, .source = input::Source::ENTER});
        if (clicks_ > 0 || watch_.elapsedSec() > 20.0F) {
            Client::i().requestStop();
        }
    }

  private:
    int& clicks_;
    Path file_ = testDir() / "game/test/play.lua";
    std::optional<ui::ScreenHnd> screen_;
    Stopwatch watch_;
    int updates_ = 0;
};

class RunningUI : public WindowTest {};
}  // namespace

TEST_F(RunningUI, APressReachesTheScreen) {
    int clicks = 0;
    Client::i().open(std::make_unique<PlayedLayer>(clicks));
    Client::i().run();
    EXPECT_EQ(clicks, 1);
    closeLayers();
}

TEST_F(RunningUI, ShowsWhatTheGameSetsAndWhatItsFilesSay) {
    std::vector<std::string> seen;
    Client::i().open(std::make_unique<ScreenLayer>(seen));
    Client::i().run();
    ASSERT_GE(seen.size(), 4U);
    EXPECT_EQ(seen[0], "1.4: 5");
    EXPECT_EQ(seen[1], "1.4: 6");
    EXPECT_EQ(seen[2], "1.4: 7");
    EXPECT_TRUE(seen.back().ends_with(" gold")) << seen.back();
    closeLayers();
    EXPECT_EQ(UI::i().tree_.count(), 0U) << "The handle of the layer is gone, and the screen with it";
}
