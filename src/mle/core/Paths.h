#pragma once

#include "Service.h"
#include "mle/utils/File.h"

namespace mle {
/// Where files are. Nothing depends on the folder the game was started from.
class Paths final {
    MLE_SERVICE(Paths)

  public:
    struct CreateInfo {
        std::string org{"MLE"};   ///< First folder below the user's data folder.
        std::string name{"MLE"};  ///< Second one, usually the name of the game.
        Path user_dir{};          ///< Replaces the whole user folder. The environment variable MLE_USER_DIR wins over it.
    };
    using CI = CreateInfo;

    void init(const CI& ci);
    void shutdown() {}

    [[nodiscard]] const Path& exe() const { return exe_; }      ///< Folder of the executable.
    [[nodiscard]] const Path& res() const { return res_; }      ///< Resources of the engine and the game.
    [[nodiscard]] const Path& user() const { return user_; }    ///< Settings and everything the player owns.
    [[nodiscard]] const Path& saves() const { return saves_; }  ///< Save games.
    [[nodiscard]] const Path& logs() const { return logs_; }
    [[nodiscard]] const Path& crashes() const { return crashes_; }

  private:
    Path exe_;
    Path res_;
    Path user_;
    Path saves_;
    Path logs_;
    Path crashes_;
};
}  // namespace mle
