#pragma once

#include <span>
#include <string>
#include <vector>

#include "Plan.h"

namespace mle {
/// Walks over a finished plan like a very strict graphics card and finds everything that no barrier covers.
///
/// Nothing else does: software drivers draw the right picture without barriers, and the validation layer does not see what shaders reach
/// through numbers of images and addresses. So it shares no code with GraphPlan, or both would make the same mistake.
class GraphChecker final {
  public:
    /// A line for each of the first mistakes, or nothing.
    [[nodiscard]] std::string check(const GraphDesc& desc, const GraphPlan& plan);

  private:
    /// A set of pairs of a stage and an access, like "compute shaders sample". One bit for each.
    using Pairs = u32;

    /// What a barrier does: everything in the stages `before` is over, and the writes `flushed` have left the caches. Then the stages `after`
    /// go on, and those in `seen_by` see what was written.
    struct Edge {
        Pairs before = 0;
        Pairs flushed = 0;
        Pairs after = 0;
        Pairs seen_by = 0;
    };
    /// Who waits for what has happened to a part
    struct Waiting {
        Pairs seen_by = 0;      // They see the last write.
        Pairs after_write = 0;  // These stages wait for it,
        Pairs after_read = 0;   // and these for everybody who has read since.
    };
    /// One mip of one layer of a real image, or a real buffer
    struct Part {
        vk::ImageLayout layout = vk::ImageLayout::eUndefined;
        u32 content = NO_INDEX;  // The resource it has pixels of
        u32 pass = NO_INDEX;     // The last one that used it
        u32 step = NO_INDEX;     // And when
        bool step_wrote = false;

        Pairs wrote = 0;  // The last write. Nobody when the layout has changed since
        Pairs read = 0;   // Everybody who has read since
        Waiting now{};
        Waiting next{};         // With all barriers of a batch. They happen at once, so none of them sees what another one does.
        u32 batch = 0;          // Of the last barrier for this image
        u32 row = NO_INDEX;     // The last writes are of this row of passes that may overlap,
        Pairs before_them = 0;  // and these did not have to wait for anything before the first one.
    };

    void begin();
    void barriers(std::span<const GraphPlan::Barrier> barriers);
    static void wait(Part& part, const Edge& edge);
    void changeLayout(const GraphPlan::Barrier& barrier, const Edge& edge, u32 index);
    /// Its pixels are gone.
    void lose(Part& part, u32 index);
    void use(u32 pass, const GraphDesc::Use& use, bool stored);
    /// Whoever uses it next has to wait for these pairs too. False when they have not waited for the ones before.
    static bool hasWaited(Part& part, Pairs pairs, u32 row);
    void leaveOut(u32 pass);
    void end();

    [[nodiscard]] std::string passName(u32 pass) const;
    /// "pass 'Blur', 'Bloom mip 2': what is wrong"
    void complain(u32 resource, u32 index, const std::string& what);

  private:
    const GraphDesc* desc_ = nullptr;
    const GraphPlan* plan_ = nullptr;
    std::string mistakes_;
    u32 mistake_count_ = 0;

    u32 step_ = 0;
    u32 batch_ = 0;
    std::vector<Part> parts_;   // Of the slots, in the places of their first resource
    std::vector<u32> missing_;  // For each part of each resource: since this pass, something that was written is not there.
};
}  // namespace mle
