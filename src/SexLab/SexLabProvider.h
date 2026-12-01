#pragma once

#include "SexLab/ThreadSceneProvider.h"

namespace slsg
{
    // Original SexLab (Ashal, 1.6x). No SSL_CLEAR event, no futa rank, and it leaves IsNPC alone.
    class SexLabProvider final : public ThreadSceneProvider
    {
    public:
        [[nodiscard]] std::string_view Name() const override { return "SexLab"sv; }
        [[nodiscard]] bool ManagesIsNPC() const override { return false; }

    protected:
        [[nodiscard]] std::optional<ParticipantKind> KindFromGenderRank(std::int32_t a_rank) const override;
    };
}
